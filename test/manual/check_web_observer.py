"""Check the embedded observer form using an anonymous MeshRank TOML preset."""
import argparse
import gzip
import re
from pathlib import Path
from playwright.sync_api import expect, sync_playwright


def console_page(header, observer):
    pages = [gzip.decompress(bytes(map(int, row.split(",")))).decode()
             for row in re.findall(r"unsigned char consolePage\[\] = \{(.*?)\};", header.read_text())]
    assert pages
    assert all(('id="mqttSettings"' in page) == observer for page in pages)
    return pages[0]


def check(page, header, plain_header, preset):
    console_page(plain_header, False)
    html = console_page(header, True)
    values = {"mqtt1.enabled": "off", "mqtt1.port": "1883", "mqtt.interval": "5", "mqtt.raw": "on", "mqtt.own": "off",
              "mqtt.status": "mqtt wifi:up", "mqtt1.status": "mqtt1 off", "mqtt1.diag": "err:none"}
    saves = []
    page.route("http://mesh.test/", lambda r: r.fulfill(content_type="text/html", body=html))

    def request(route):
        path = route.request.url.split("/api")[1]
        commands = route.request.post_data_json.get("commands", [])
        if path == "/state":
            result = {"role": "repeater", "name": "Test observer"}
        elif path == "/observer":
            if commands:
                saves.append(commands)
                for command in commands:
                    _, key, value = command.split(" ", 2)
                    values[key.replace(".server", ".uri")] = value
            result = {"slots": 2}
        elif not path:
            assert all(c.startswith("get ") and not c.endswith((".password", ".token")) for c in commands)
            result = {"replies": [values.get(c[4:], "not configured") for c in commands]}
        else:
            result = {}
        route.fulfill(json=result)

    page.route("**/api**", request)
    page.goto("http://mesh.test/")
    page.get_by_role("button", name="Settings", exact=True).click()
    expect(page.locator("#mqttFields")).to_be_enabled()
    expect(page.locator("#mqttStatus")).to_contain_text("err:none")
    upload = page.locator("#mqttImport")
    expect(upload).to_be_enabled()
    upload.set_input_files({"name": "bad.toml", "mimeType": "text/plain",
                            "buffer": preset.read_bytes().replace(b"verify = true", b"verify = false")})
    expect(page.get_by_text("Expected a verified TLS, anonymous, QoS 0 TCP preset")).to_be_visible()
    assert not saves
    upload.set_input_files(preset)
    expect(page.get_by_label("Broker address")).to_have_value("mqtts://meshrank.net")
    page.get_by_label("IATA code").fill("LCY")
    own = page.get_by_label("Post own messages")
    expect(own).to_have_value("off")
    own.select_option("on")
    assert not saves
    save = page.get_by_role("button", name="Save observer settings")
    save.click()
    expect(save).to_be_enabled()
    expect(page.get_by_label("IATA code")).to_have_value("LCY")
    assert len(saves) == 1
    assert {"set mqtt.own on", "set mqtt.iata LCY", "set mqtt1.enabled on", "set mqtt1.port 8883",
            "set mqtt1.qos 0", "set mqtt.raw off", "set mqtt1.password ", "set mqtt1.token ",
            "set mqtt1.topic meshcore/{iata}/{device}/{type}"} <= set(saves[0])
    registered = preset.read_bytes().replace(b"meshcore/{IATA}/", b"meshrank/uplink/example-token/")
    upload.set_input_files({"name": "99-user.toml", "mimeType": "text/plain", "buffer": registered})
    registered_topic = "meshrank/uplink/example-token/{device}/{type}"
    expect(page.get_by_label("Topic template")).to_have_value(registered_topic)
    save.click()
    expect(save).to_be_enabled()
    assert "set mqtt1.topic " + registered_topic in saves[-1]
    expect(page.get_by_label("IATA code")).to_have_value("LCY")
    page.get_by_label("Broker slot").select_option("2")
    expect(page.get_by_label("Broker address")).to_have_value("")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("header", "plain_header", "preset"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--chromium")
    args = parser.parse_args()
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=args.chromium)
        check(browser.new_page(), args.header, args.plain_header, args.preset)
        browser.close()
