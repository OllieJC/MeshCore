"""Set MESH_WEB_TLS_TEST_URL and, for a private CA, SSL_CERT_FILE to test a running console."""
import gzip
import http.client
import os
import ssl
import subprocess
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

    def request(self, path, body=None, headers=None):
        conn = http.client.HTTPSConnection(self.host, self.port, context=self.ctx, timeout=35)
        try:
            conn.request("GET" if body is None else "POST", path, body, headers or {})
            response = conn.getresponse()
            return response.status, response.headers, response.read()
        finally:
            conn.close()

    def test_tls12_console_and_authenticated_import(self):
        status, _, page = self.request("/")
        self.assertEqual(status, 200)
        self.assertIn(b'id="tlsPrefs"', gzip.decompress(page))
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
        self.assertEqual(self.request("/")[0], 200)


if __name__ == "__main__":
    unittest.main()
