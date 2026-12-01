"""Check command submission, redaction and keyboard history in the browser Terminal."""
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

    submitted = []
    def record(route):
        submitted.extend(route.request.post_data_json["commands"])
        route.fulfill(json={"replies":["OK"]})
    page.route("**/api", record)
    lines = ["ver", "stats-core", "get tx", "get freq", "board", "get tx",
             "ab|password fixture-key", "set guest.password fixture-key", "   "]
    for line in lines:
        cmd.fill(line)
        with page.expect_response(lambda response: response.url.endswith("/api")):
            cmd.press("Enter")
        expect(page.locator("#term button")).to_be_enabled()
        expect(cmd).to_have_value("")
    draft = "unfinished command"
    cmd.fill(draft)
    newest_first = ["get tx", "board", "get freq", "stats-core", "ver"]
    for expected in [*newest_first, "ver"]:
        cmd.press("ArrowUp")
        expect(cmd).to_have_value(expected)
    for expected in [*reversed(newest_first[:-1]), draft, draft]:
        cmd.press("ArrowDown")
        expect(cmd).to_have_value(expected)
    assert submitted == lines

    page.route("**/api/logout", lambda r: r.fulfill(json={}))
    page.get_by_role("button", name="Sign out").click()
    expect(cmd).to_be_hidden()
    # Simulate returning to an authenticated session in the same page.
    page.route("**/api/login", lambda r: r.fulfill(json={"role":"companion","name":"Test","tx":1}))
    page.locator("#credential").fill("test")
    page.locator("#login button").click()
    page.get_by_role("button", name="Terminal", exact=True).click()
    cmd.press("ArrowUp")
    expect(cmd).to_have_value("")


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
            print("Passed terminal dispatch, password redaction and five-command keyboard history.")
    finally:
        server.shutdown()
