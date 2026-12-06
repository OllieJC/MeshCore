"""Exercise the web packet log browser using the generated P4 console pages."""
import argparse
import gzip
import re
from pathlib import Path
from playwright.sync_api import expect, sync_playwright


def check(page, header):
    pages = [gzip.decompress(bytes(map(int, row.split(",")))).decode()
             for row in re.findall(r"unsigned char consolePage\[\] = \{(.*?)\};",header.read_text())]
    assert len(pages) == 4
    for index, html in enumerate(pages):
        assert 'id="storageBox"' in html
        assert ('data-tab="logging"' in html) == (index % 2 == 0)
        assert ('id="logLevel"' in html) == (index % 2 == 0)
    record = "12:00:00 RX packet received, len=22\n"
    packets = "".join(str(i)+" "+record for i in range(350))
    # Put a full-length frame across the first page boundary.
    packets = "x" * 3980 + "\n" + ("raw=" + "AB" * 255 + "\n") + packets
    old = "Earlier capture\n"
    state = {"role":"repeater","name":"Test P4","tx":5,"storage":{"used":3072,"free":8192}}
    page.route("http://p4.test/", lambda r:r.fulfill(content_type="text/html",body=pages[0]))
    page.route("**/api/state", lambda r:r.fulfill(json=state))
    level = ["info"]
    def logs(route):
        req = route.request.post_data_json
        if "level" in req:
            if level[0] == "debug":
                route.fulfill(status=400,json={"error":"Could not save log level"})
            else:
                level[0] = req["level"]
                route.fulfill(json={"level":level[0]})
        elif "id" not in req:
            route.fulfill(json={"files":[{"id":17,"size":len(packets)},{"id":0,"size":len(old)}],
                                "mode":"always","active":True,"level":level[0]})
        else:
            content = packets if req["id"] == 17 else old
            chunk = content[req["offset"]:req["offset"]+768]
            route.fulfill(json={"count":len(chunk),"text":chunk,"size":len(content)})
    page.route("**/api/logs", logs)
    page.goto("http://p4.test/")
    expect(page.locator("#storage")).to_contain_text("8,192 bytes")
    page.get_by_role("button",name="Logging",exact=True).click()
    expect(page.locator("#logText")).to_contain_text("349 12:")
    control = page.get_by_role("combobox",name="Log level",exact=True)
    apply = page.get_by_role("button",name="Apply level")
    expect(control).to_have_value("info")
    control.select_option("debug")
    apply.click()
    expect(control).to_be_enabled()
    expect(control).to_have_value("debug")
    expect(apply).to_be_disabled()
    page.locator("#logRefresh").click()
    expect(control).to_be_enabled()
    expect(control).to_have_value("debug")
    control.select_option("info")
    apply.click()
    expect(control).to_have_value("debug")
    expect(page.get_by_text("Could not save log level",exact=True)).to_be_visible()
    expect(page.locator("#logDownload")).to_be_enabled()
    parts = []
    while True:
        parts.insert(0,page.locator("#logText").text_content())
        if page.locator("#logOlder").is_disabled(): break
        page.locator("#logOlder").click()
        expect(page.locator("#logDownload")).to_be_enabled()
    assert "".join(parts) == packets
    with page.expect_download() as event:
        page.locator("#logDownload").click()
    assert event.value.path().read_text() == packets
    page.locator("#logFile").select_option("0")
    expect(page.locator("#logText")).to_have_text(old)
    page.locator("#logRefresh").click()
    expect(page.locator("#logFile")).to_have_value("0")
    # Navigation while a refresh is in flight must not strand the level control.
    pending = []
    page.route("**/api/logs", lambda r: pending.append(r) if r.request.post_data_json == {} else r.fallback())
    with page.expect_request(lambda r: r.url.endswith("/api/logs") and r.post_data_json == {}):
        page.locator("#logRefresh").click()
    page.locator("#logFile").select_option("17")
    assert pending
    pending.pop().fulfill(json={"files":[{"id":17,"size":len(packets)}],
                                "mode":"always","active":True,"level":"debug"})
    expect(control).to_be_enabled()
    expect(control).to_have_value("debug")

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("header",type=Path)
    parser.add_argument("--chromium")
    args = parser.parse_args()
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=args.chromium)
        check(browser.new_page(locale="en-US"), args.header)
        browser.close()
