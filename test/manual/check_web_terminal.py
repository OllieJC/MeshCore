"""Check password and ordinary commands through the console's browser Terminal."""
import argparse
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Thread

from playwright.sync_api import expect, sync_playwright

ROOT = Path(__file__).resolve().parents[2] / "lib/MeshWeb"


def exercise(page, origin):
    page.route("**/api/state", lambda r: r.fulfill(json={"role":"companion","name":"Test","tx":1}))
    page.goto(origin)
    page.get_by_role("button", name="Terminal", exact=True).click()
    cmd, history = page.locator("#cmd"), page.locator("#history")
    for line, reply, expected in [
        ("password", "Usage: password <value> (1 to 15 bytes)", "Usage: password <value>"),
        ("password fixture-key", "OK", "$ password [hidden]\nOK"),
        ("ab|password fixture-key", "ab|password now: fixture-key", "$ password [hidden]\nOK"),
        ("password fixture-key", "Error: could not save password", "Error: could not save password"),
        ("get name", "> Test", "$ get name\n> Test"),
    ]:
        def command(route):
            assert route.request.post_data_json == {"commands":[line]}
            route.fulfill(json={"replies":[reply]})
        page.route("**/api", command)
        cmd.fill(line)
        with page.expect_response(lambda response: response.url.endswith("/api")):
            cmd.press("Enter")
        expect(cmd).to_have_value("")
        expect(history).to_contain_text(expected)
        expect(history).not_to_contain_text("fixture-key")
        page.unroute("**/api", command)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--chromium")
    parser.add_argument("--node")
    args = parser.parse_args()
    server = ThreadingHTTPServer(("127.0.0.1",0), partial(SimpleHTTPRequestHandler,directory=ROOT))
    Thread(target=server.serve_forever,daemon=True).start()
    try:
        with sync_playwright() as playwright:
            browser = playwright.chromium.launch(executable_path=args.chromium)
            exercise(browser.new_page(),args.node or f"http://127.0.0.1:{server.server_port}")
            browser.close()
            print("Passed terminal command dispatch, usage, errors and password redaction.")
    finally:
        server.shutdown()
