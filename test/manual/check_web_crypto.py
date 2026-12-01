"""Check both embedded console pages with Playwright, Chromium and OpenSSL 1.1.1+."""
import argparse
import gzip
import hashlib
import re
import subprocess
from pathlib import Path

from playwright.sync_api import sync_playwright


def openssl_hash(password, salt):
    return subprocess.check_output(
        ["openssl", "passwd", "-6", "-salt", salt, "-stdin"], input=password + "\n", text=True
    ).strip()


def check(browser, url, html):
    page = browser.new_page()
    page.route("**/*", lambda route: route.fulfill(status=401, json={}))
    page.route(url, lambda route: route.fulfill(content_type="text/html", body=html))
    page.goto(url)
    secure = url.startswith("https:")
    assert page.evaluate("Boolean(crypto.subtle)") == secure
    assert page.evaluate("typeof meshSha2 === 'undefined'") == secure

    for password, salt in [("a", "z"), ("é" * 7 + "!", "./01ABcd89xyzXYZ")]:
        assert page.evaluate("([p,s]) => passwordHash(p,s)", [password, salt]) == openssl_hash(password, salt)
    for password in ("", "é" * 8):
        assert page.evaluate("p => passwordHash(p).then(() => false, () => true)", password)

    page.locator("#credential").fill("test-pin")
    with page.expect_request("**/api/login") as login:
        page.get_by_role("button", name="Sign in").click()
    header = login.value.headers["x-password-hash"]
    salt = re.fullmatch(r"\$6\$([./A-Za-z0-9]{16})\$[./A-Za-z0-9]{86}", header)[1]
    assert header == openssl_hash("test-pin", salt)

    length = 1024 * 1024 + 1
    actual = page.evaluate("""n => firmwareHash(new Blob([
        Uint8Array.from({length:n}, (_,i) => i % 256)
    ]))""", length)
    assert actual == hashlib.sha256(bytes(range(256)) * (length // 256) + b"\0").hexdigest()
    page.close()
    print(f"Passed sign-in and firmware hashing on {url}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("header", type=Path, help="generated mesh-web/ConsolePage.h from a firmware build")
    parser.add_argument("--chromium")
    args = parser.parse_args()
    pages = re.findall(r"consolePage\[\] = \{([\d,]+)\}", args.header.read_text())
    assert len(pages) == 2
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=args.chromium)
        for scheme, packed in zip(("https", "http"), pages):
            html = gzip.decompress(bytes(map(int, packed.split(","))))
            check(browser, f"{scheme}://mesh.test/", html)
        browser.close()
