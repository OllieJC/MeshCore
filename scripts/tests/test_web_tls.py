"""Set MESH_WEB_TLS_TEST_URL and, for a private CA, SSL_CERT_FILE to test a running console."""
import gzip
import http.client
import os
import ssl
import socket
import subprocess
import tempfile
from pathlib import Path
import unittest
from urllib.parse import urlsplit


@unittest.skipUnless(os.getenv("MESH_WEB_TLS_TEST_URL"), "requires an HTTPS console")
class HttpsConsole(unittest.TestCase):
    def setUp(self):
        url = urlsplit(os.environ["MESH_WEB_TLS_TEST_URL"])
        self.assertEqual(url.scheme, "https")
        self.ctx = ssl.create_default_context(cafile=os.getenv("SSL_CERT_FILE"))
        self.ctx.minimum_version = self.ctx.maximum_version = ssl.TLSVersion.TLSv1_2
        self.host, self.port = url.hostname, url.port
        self.http_port = int(os.getenv("MESH_WEB_HTTP_TEST_PORT", "80"))

    def request(self, path, body=None, headers=None):
        conn = http.client.HTTPSConnection(self.host, self.port, context=self.ctx, timeout=35)
        try:
            conn.request("GET" if body is None else "POST", path, body, headers or {})
            response = conn.getresponse()
            return response.status, response.headers, response.read()
        finally:
            conn.close()

    def test_http_redirect(self):
        for method, path, host in [("GET", "/", self.host),
                                   ("HEAD", "/console?tab=map&name=A%20B", "node.local:80"),
                                   ("POST", "/api/login", self.host)]:
            with self.subTest(method=method):
                conn = http.client.HTTPConnection(self.host, self.http_port, timeout=5)
                try:
                    conn.request(method, path, b"test" if method == "POST" else None, {"Host": host})
                    response = conn.getresponse()
                    self.assertEqual(response.status, 307)
                    self.assertEqual(response.getheader("Location"), "https://" + host.split(":")[0] + path)
                    self.assertEqual(response.getheader("Cache-Control"), "no-store")
                    self.assertIsNone(response.getheader("Set-Cookie"))
                    self.assertEqual(response.read(), b"")
                finally:
                    conn.close()

    def test_http_requires_a_single_valid_host(self):
        for headers in [b"", b"Host: one.local\r\nHost: two.local\r\n", b"Host: name@another.local\r\n"]:
            with self.subTest(headers=headers), socket.create_connection((self.host, self.http_port), 5) as conn:
                conn.sendall(b"GET / HTTP/1.1\r\n" + headers + b"\r\n")
                with http.client.HTTPResponse(conn) as response:
                    response.begin()
                    self.assertEqual(response.status, 400)
                    self.assertIsNone(response.getheader("Location"))

    def test_partial_http_request_leaves_https_available(self):
        with socket.create_connection((self.host, self.http_port), 5) as conn:
            conn.sendall(b"GET / HTTP/1.1\r\nHost: node")
            self.assertEqual(self.request("/")[0], 200)
            conn.sendall(b".local\r\n\r\n")
            with http.client.HTTPResponse(conn) as response:
                response.begin()
                self.assertEqual(response.getheader("Location"), "https://node.local/")

    def test_tls12_console_and_authenticated_import(self):
        status, _, page = self.request("/")
        self.assertEqual(status, 200)
        html = gzip.decompress(page)
        self.assertIn(b'id="tlsPrefs"', html)
        self.assertIn(b"<details><summary>Certification information</summary>", html)
        binary = {"Content-Type": "application/octet-stream"}
        status, _, _ = self.request("/api/tls/certificate", b"invalid PEM", binary)
        self.assertEqual(status, 401)

    @unittest.skipUnless(os.getenv("MESH_WEB_TLS_TEST_PASSWORD"), "requires a test credential")
    def test_secure_cookie_and_rejected_replacement_keep_console_available(self):
        password = os.environ["MESH_WEB_TLS_TEST_PASSWORD"] + "\n"
        hashed = subprocess.check_output(["openssl", "passwd", "-6", "-stdin"], input=password, text=True).strip()
        status, headers, _ = self.request("/api/login", b"", {"X-Password-Hash": hashed})
        self.assertEqual(status, 200)
        cookie = headers["Set-Cookie"]
        self.assertIn("; Secure;", cookie)
        headers = {"Content-Type": "application/octet-stream", "Cookie": cookie.split(";")[0]}
        self.assertEqual(self.request("/api/tls/certificate", b"invalid PEM", headers)[0], 400)
        with tempfile.TemporaryDirectory() as tmp:
            cert, key = Path(tmp) / "leaf.pem", Path(tmp) / "key.pem"
            subprocess.run(["openssl", "req", "-new", "-x509", "-newkey", "ec", "-pkeyopt",
                            "ec_paramgen_curve:P-256", "-nodes", "-subj", "/CN=client",
                            "-addext", "extendedKeyUsage=clientAuth", "-keyout", str(key), "-out", str(cert)],
                           check=True, capture_output=True)
            self.assertEqual(self.request("/api/tls/certificate", cert.read_bytes() + key.read_bytes(), headers)[0], 400)
        self.assertEqual(self.request("/")[0], 200)


if __name__ == "__main__":
    unittest.main()
