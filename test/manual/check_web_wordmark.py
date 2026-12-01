"""Run against a node with the web console enabled: python3 check_web_wordmark.py HOST"""
import gzip
import hashlib
import http.client
import re
import sys
from pathlib import Path


def get(host, path):
    conn = http.client.HTTPConnection(host, timeout=15)
    try:
        conn.request("GET", path, headers={"Accept-Encoding": "gzip"})
        response = conn.getresponse()
        return response.status, response.headers, response.read()
    finally:
        conn.close()


def check(host):
    source = Path(__file__).resolve().parents[2] / "lib/MeshWeb/wordmark.svg"
    logo = source.read_bytes()
    status, headers, body = get(host, "/")
    assert status == 200 and headers["Cache-Control"] == "no-store"
    html = gzip.decompress(body).decode()
    path = "/meshcore-" + hashlib.sha256(logo).hexdigest()[:12] + ".svg"
    assert re.search(r'<img\b[^>]*\bsrc="' + re.escape(path) + '"', html)

    status, headers, body = get(host, path)
    assert status == 200 and headers.get_content_type() == "image/svg+xml"
    assert headers["Content-Encoding"] == "gzip"
    assert set(map(str.strip, headers["Cache-Control"].split(","))) == {
        "public", "max-age=31536000", "immutable"}
    assert len(body) == int(headers["Content-Length"]) < len(logo)
    assert gzip.decompress(body) == logo
    print(f"{path} serves {len(body)} compressed bytes with a one-year cache")


if __name__ == "__main__":
    check(sys.argv[1])
