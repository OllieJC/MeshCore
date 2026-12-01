"""Exercise the real upload form and a simulated restarting node on localhost.

Run with Python, Playwright and Chromium. No requests are sent to a device.
"""
import argparse
import hashlib
import json
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Event, Thread

from playwright.sync_api import expect, sync_playwright

ROOT = Path(__file__).resolve().parents[2] / "lib/MeshWeb"
IMAGE = b"fixture" * 200


class Node(SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def reply(self, status, mime, body):
        self.send_response(status)
        self.send_header("Content-Type", mime)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path == "/":
            html = (ROOT / "index.html").read_bytes().replace(
                b"<body>", f'<body data-boot="{self.server.boot}">'.encode())
            return self.reply(200, "text/html", html)
        super().do_GET()

    def do_POST(self):
        node = self.server
        body = self.rfile.read(int(self.headers["Content-Length"]))
        status = 200
        if self.path == "/api/state":
            data = {"name": "Test node", "role": "repeater" if node.mode == "rollback" else "companion", "tx": 1}
        elif self.path == "/api/firmware":
            if node.uploads and node.mode != "reject":
                node.probes += 1
                if node.probes >= 2:
                    node.boot = 2
            data = {"version": "same-version", "built": "same-date", "target": "Test",
                    "board": "M5", "capacity": 2000000, "bootId": node.boot}
            if node.mode != "silent":
                data["bluetoothPinLogin"] = node.mode in ("accepted", "lost")
            if node.mode == "rollback":
                data.update(bootCheckPending=False, lastUpdate="radio check failed")
        elif self.path == "/api" and node.mode == "rollback":
            data = {"replies": ["sha=1111111111111111"]}
        elif self.path == "/api/firmware/upload":
            assert body == IMAGE and self.headers["X-Firmware-SHA256"] == hashlib.sha256(IMAGE).hexdigest()
            node.uploads += 1
            if node.mode == "silent":
                node.done.wait(25)
                return
            if node.mode == "lost":
                return
            if node.mode == "reject":
                status, data = 422, {"error": "Image verification failed"}
            else:
                data = {"rebooting": True}
        else:
            return self.send_error(404)
        self.reply(status, "application/json", json.dumps(data).encode())


def check(browser, mode):
    node = ThreadingHTTPServer(("127.0.0.1", 0), partial(Node, directory=str(ROOT)))
    node.mode, node.boot, node.uploads, node.probes, node.done = mode, 1, 0, 0, Event()
    Thread(target=node.serve_forever, daemon=True).start()
    page = browser.new_page()
    try:
        page.on("dialog", lambda dialog: dialog.accept())
        page.goto(f"http://127.0.0.1:{node.server_port}/")
        page.locator("[data-tab=firmware]").click()
        instructions = page.locator("#firmwareApi")
        instructions.locator("summary").click()
        credential = "admin password or active Bluetooth PIN" if mode in ("accepted", "lost") else "admin password"
        expect(instructions.locator("p")).to_have_text(
            f"This Bash example uploads firmware.bin and prompts for the {credential}. Adapt it as needed.",
            use_inner_text=True)
        commands = instructions.locator("pre code")
        expect(commands).to_have_count(1)
        expect(commands).to_contain_text(f"node='http://127.0.0.1:{node.server_port}'")
        expect(commands).to_contain_text("openssl passwd -6 -noverify")
        expect(commands).to_contain_text("curl --fail-with-body")
        expect(commands).not_to_contain_text("--cookie")
        page.locator("#image").set_input_files({"name": "application.bin", "mimeType": "application/octet-stream",
                                              "buffer": IMAGE})
        page.locator("#upload button").click()
        if mode == "reject":
            expect(page.locator("#notice")).to_have_text("Image verification failed", timeout=10000)
            expect(page.locator("body")).to_have_attribute("data-boot", "1")
            expect(page.locator("#uploadStatus")).to_be_empty()
        elif mode == "rollback":
            expect(page.locator("#uploadStatus")).to_contain_text("radio check failed", timeout=20000)
            expect(page.locator("body")).to_have_attribute("data-boot", "1")
        else:
            expect(page.locator("body")).to_have_attribute("data-boot", "2", timeout=25000)
            expect(page.locator("#uploadStatus")).to_contain_text("reports version same-version")
            expect(page.locator("[data-tab=firmware]")).to_have_attribute("aria-current", "page")
            assert node.probes >= 2
            page.reload()
            expect(page.locator("[data-tab=overview]")).to_have_attribute("aria-current", "page")
        assert node.uploads == 1
        print(f"Passed OTA response case: {mode}", flush=True)
    finally:
        node.done.set()
        page.close()
        node.shutdown()
        node.server_close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--chromium")
    args = parser.parse_args()
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=args.chromium)
        for outcome in ("accepted", "lost", "silent", "reject", "rollback"):
            check(browser, outcome)
        browser.close()
