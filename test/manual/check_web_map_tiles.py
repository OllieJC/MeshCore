"""Check the companion map with Playwright, Chromium and internet access.

By default use the source console and test custom map settings. Pass --node
http://NODE to exercise the embedded HTML and both public basemaps. The test
supplies synthetic contacts in the browser and does not write to the device.
"""
import argparse
import json
import re
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Thread

from playwright.sync_api import expect, sync_playwright

ROOT = Path(__file__).resolve().parents[2] / "lib/MeshWeb"
CDN = "https://unpkg.com/maplibre-gl@^6.20.0/dist/"
STYLES = "https://tiles.openfreemap.org/styles/"


class Handler(SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.path == "/mirror/maplibre-gl.mjs":
            # Observe the real map only when the test CDN has been selected.
            module = f"""export * from '{CDN}maplibre-gl.mjs';
                import {{Map as Original}} from '{CDN}maplibre-gl.mjs';
                export class Map extends Original {{
                  constructor(options) {{ super(options); window.testMap = this; }}
                }}"""
            data, mime = module.encode(), "text/javascript"
        elif self.path == "/mirror/maplibre-gl.css":
            self.send_response(302)
            self.send_header("Access-Control-Allow-Origin", "*")
            self.send_header("Location", CDN + "maplibre-gl.css")
            self.end_headers()
            return
        elif self.path in ("/light", "/dark"):
            layer = {"id": self.path[1:], "type": "background", "paint": {
                "background-color": "#fff" if self.path == "/light" else "#000"}}
            data = json.dumps({"version": 8, "sources": {}, "layers": [layer]}).encode()
            mime = "application/json"
        else:
            return super().do_GET()
        self.send_response(200)
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Content-Type", mime)
        self.end_headers()
        self.wfile.write(data)


def install_fixtures(page):
    page.add_init_script("""if (window === top) {
      const nativeFetch=window.fetch.bind(window);
      const contacts=[{name:'<London>',type:2,lon:-0.09,lat:51.505,id:'a'.repeat(64)},
        {name:'Relay East',favourite:true,type:1,lon:-0.085,lat:51.505,id:'b'.repeat(64)},
        {name:'NØRTH relay',favourite:true,type:2,id:'c'.repeat(64)}, {name:'Meridian',favourite:true,type:4,lat:51.505,lon:0,id:'d'.repeat(64)},
        {name:'MÉSH Room',type:3,lat:51.507,lon:-0.07,id:'e'.repeat(64)},
        {name:'Unclassified',type:0,lat:51.503,lon:-0.061,id:'f'.repeat(64)}];
      window.fetch=async(url,options)=>{
        let data;
        if (url==='/api/state') data={role:'companion',name:'Map test',tx:1};
        else if (url==='/api/advert') data={mode:JSON.parse(options.body).mode};
        else if (url==='/api/contact') {
          const {id,action,favourite}=JSON.parse(options.body);
          const contact=contacts.find(p=>p.id===id);
          if (action==='favourite') contact.favourite=favourite;
          data={contact};
        } else if (url==='/api/contacts') {
          const {offset,gps,type,favourite}=JSON.parse(options.body);
          if (!gps) window.listReads=(window.listReads || 0)+1;
          let points=contacts.filter(p=>(!gps || p.lat!==undefined) && (!type || p.type===type) && (!favourite || p.favourite));
          if (gps) {
            window.gpsReads=(window.gpsReads || 0)+1;
            if (window.singleMap) points=points.slice(0,1);
            if (window.emptyMap) points=[];
            if (window.holdGps && offset===0) await new Promise(r=>{window.releaseGps=r;});
          }
          data={total:contacts.length,contacts:points.slice(offset,offset+1),next:offset+1<points.length?offset+1:-1};
        } else return nativeFetch(url,options);
        return Promise.resolve(Response.json(data));
      };
    }""")


def map_frame(page):
    return page.locator("#mapFrame").element_handle().content_frame()


def check_radio_layout(page):
    page.get_by_role("button", name="Overview", exact=True).click()
    # Content blockers apply EasyList's .adverts rule even on a local console.
    page.add_style_tag(content=".adverts { display: none !important }")
    radio = page.locator("#overview article").filter(has=page.get_by_role("heading",name="Radio",exact=True))
    group = radio.get_by_role("group", name="Advertise node to mesh")
    group.wait_for()
    notice = page.locator("#notice")
    dismiss = page.get_by_role("button", name="Dismiss notification")
    for width in (390, 820):
        page.set_viewport_size({"width": width, "height": 800})
        for mode in ("zerohop", "flood"):
            group.get_by_role("button",name="Advert "+mode).click()
            expect(notice).to_have_text(mode.capitalize()+" advert queued.")
        box = notice.bounding_box()
        assert 0 < 800 - box["y"] - box["height"] <= 32
        if width == 390:
            assert abs(box["x"] + box["width"]/2 - width/2) <= 1
        else:
            assert 0 < width - box["x"] - box["width"] <= 32
        dismiss.click()
        expect(notice).to_be_empty()
        expect(dismiss).to_be_hidden()
        tx = page.locator("#tx").bounding_box()
        apply = page.get_by_role("button", name="Apply", exact=True).bounding_box()
        zero = group.get_by_role("button", name="Advert zerohop").bounding_box()
        flood = group.get_by_role("button", name="Advert flood").bounding_box()
        assert abs(tx["y"] + tx["height"] - apply["y"] - apply["height"]) <= 1
        gap = apply["x"] - tx["x"] - tx["width"]
        assert gap > 0 and abs(gap - (flood["x"] - zero["x"] - zero["width"])) <= 1
        assert group.locator("legend").bounding_box()["y"] < zero["y"]


def check_contact_list(page):
    page.get_by_role("button", name="Contacts", exact=True).click()
    heading = page.get_by_role("heading", name="Users and devices")
    kind, name = page.locator("#contactFilters select"), page.get_by_role("searchbox", name="Contact name")
    title, dropdown = heading.bounding_box(), kind.bounding_box()
    assert abs((title["y"] + title["height"] / 2) - (dropdown["y"] + dropdown["height"] / 2)) <= 1
    page.set_viewport_size({"width": 390, "height": 800})
    assert abs(kind.bounding_box()["y"] - name.bounding_box()["y"]) <= 1
    assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
    page.set_viewport_size({"width": 820, "height": 800})
    rows = page.locator("#people .record")
    expect(rows.first).to_contain_text("<London>")
    assert rows.first.locator("small").all_text_contents()[:2] == ["Repeater", "a" * 64]
    expect(rows.first.locator("small").last).to_contain_text("51.505000, -0.090000")
    name.fill("  øRTH R  ")
    name.press("Enter")
    expect(rows).to_have_count(1)
    expect(rows.first).to_contain_text("NØRTH relay")
    expect(rows.first.get_by_role("link")).to_have_count(0)
    reads = page.evaluate("window.listReads")
    name.fill("LONDON")
    name.press("Enter")
    expect(rows.first).to_contain_text("<London>")
    assert page.evaluate("window.listReads") == reads
    kind.select_option("1")
    expect(page.locator("#people")).to_have_text("No matching contacts.")
    name.fill("ReLaY")
    page.get_by_role("button", name="Search", exact=True).click()
    expect(rows).to_have_count(1)
    expect(rows.first).to_contain_text("Relay East")
    page.get_by_role("button", name="Reset", exact=True).click()
    expect(kind).to_have_value("")
    expect(name).to_have_value("")
    expect(rows.first).to_contain_text("<London>")
    page.get_by_role("button", name="Load more").click()
    expect(rows).to_have_count(2)
    kind.select_option("fav")
    expect(rows.first).to_contain_text("Relay East")
    name.fill("meridian")
    name.press("Enter")
    expect(rows.first).to_contain_text("51.505000, 0.000000")
    page.get_by_role("button", name="Reset", exact=True).click()


def open_pin(page, frame, name, position=None):
    canvas = frame.locator("canvas")
    # Wait for the circle to be hit-testable before making one click.
    for _ in range(80):
        canvas.hover(position=position)
        if canvas.evaluate("e=>e.style.cursor") == "pointer":
            break
        page.wait_for_timeout(150)
    expect(canvas).to_have_css("cursor", "pointer")
    canvas.click(position=position)
    card = page.get_by_role("dialog")
    expect(card.get_by_role("heading",name=name,exact=True)).to_be_visible()
    expect(frame.locator(".maplibregl-popup")).to_have_count(0)
    return card


def check_focused_map(page, instrumented):
    page.get_by_role("button", name="Contacts", exact=True).click()
    page.get_by_role("searchbox", name="Contact name").fill("relay east")
    page.get_by_role("button", name="Search", exact=True).click()
    row = page.locator("#people .record").filter(has_text="Relay East")
    page.evaluate("window.holdGps=true")
    row.get_by_role("link", name="Open in map").click()
    page.wait_for_function("typeof window.releaseGps === 'function'")
    frame = map_frame(page)
    card = open_pin(page,frame,"Relay East")
    expect(card.get_by_text("User",exact=True)).to_be_visible()
    expect(card.get_by_role("button",name="Open in chat")).to_be_visible()
    expect(page.locator("#mapStatus")).to_have_text("Loading contacts…")
    card.get_by_role("button",name="Close contact card").click()
    if instrumented:
        assert frame.evaluate("testMap.getCenter().toArray()") == [-0.085, 51.505]
        read = "async()=> (await testMap.getSource('meshcore-contacts').getData()).features.map(f=>f.properties.name)"
        assert frame.evaluate(read) == ["Relay East"]
        frame.evaluate("testMap.jumpTo({center:[-0.08,51.501],zoom:14})")
    page.evaluate("window.holdGps=false; window.releaseGps()")
    expect(page.locator("#mapStatus")).to_have_text("Showing 5 nodes out of 6 stored")
    if instrumented:
        frame.wait_for_function("async()=> (await testMap.getSource('meshcore-contacts').getData()).features.length===5")
        assert frame.evaluate(read) == ["<London>", "Relay East", "Meridian", "MÉSH Room", "Unclassified"]
        assert frame.evaluate("[testMap.getCenter().toArray(),testMap.getZoom()]") == [[-0.08, 51.501], 14]
    print("Verified direct pin-to-card navigation, device type, and background replacement of contacts.")


def check_loading_theme(page):
    page.emulate_media(color_scheme="dark")
    page.evaluate("window.holdGps=true")
    page.get_by_role("button", name="Map", exact=True).click()
    page.wait_for_function("typeof window.releaseGps === 'function'")
    frame = map_frame(page)
    status = page.locator("#mapStatus")
    filters = page.locator("#mapFilters")
    for mode in ("dark", "light", "dark"):
        frame.wait_for_function("scheme=>document.documentElement.dataset.theme===scheme", arg=mode)
        bg = "rgb(20, 20, 20)" if mode == "dark" else "rgb(255, 255, 255)"
        for selector in ("html", "body", "#canvas", "#status"):
            expect(frame.locator(selector)).to_have_css("background-color", bg)
        expect(frame.locator("#status")).to_have_text("Loading map…")
        page.locator("#theme").click()
    title, control = status.bounding_box(), filters.get_by_role("combobox").bounding_box()
    assert abs(title["y"] + title["height"]/2 - control["y"] - control["height"]/2) <= 1
    page.set_viewport_size({"width": 390, "height": 800})
    assert abs(status.bounding_box()["x"] - filters.bounding_box()["x"]) <= 1
    assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
    page.set_viewport_size({"width": 820, "height": 800})
    for width in (820, 390):
        page.set_viewport_size({"width": width, "height": 800})
        article = page.locator("#map > article")
        assert article.locator("#mapFilters, #mapStatus, #mapFrame, #mapKey").count() == 4
        styles = page.evaluate("""() => ['#contacts article','#map article'].map(selector => {
          const css=getComputedStyle(document.querySelector(selector)); return [css.paddingLeft,css.borderLeftWidth];
        })""")
        assert styles[0] == styles[1]
        assert abs(article.bounding_box()["x"] + int(styles[1][0][:-2]) + int(styles[1][1][:-2])
                   - page.locator("#mapFrame").bounding_box()["x"]) <= 1
    page.set_viewport_size({"width": 820, "height": 800})
    filters.get_by_role("combobox").select_option("2")
    page.evaluate("window.holdGps=false; window.releaseGps()")
    expect(status).to_have_text("Showing 1 node out of 6 stored")
    filters.get_by_role("button", name="Reset").click()
    page.emulate_media(color_scheme="light")
    print("Verified dark loading surfaces, explicit and automatic themes, and filters during loading.")


def check_map_filters(page, instrumented):
    frame = map_frame(page)
    filters = page.locator("#mapFilters")
    kind, name = filters.get_by_role("combobox"), filters.get_by_role("searchbox")
    status = page.locator("#mapStatus")
    reads = page.evaluate("window.gpsReads")
    camera = "JSON.stringify([testMap.getCenter(),testMap.getZoom()])"
    source = "testMap.getSource('meshcore-contacts')"
    if instrumented:
        before = frame.evaluate(camera)
        assert frame.evaluate("testMap.getPaintProperty('meshcore-contacts','circle-color')") == ["get","color"]
        palette = page.locator("#mapKey span").evaluate_all(
            "items=>Object.fromEntries(items.map(e=>[e.textContent,e.firstChild.style.getPropertyValue('--pin')]))")
        paint = frame.evaluate("async()=> (await "+source+".getData()).features.map(f=>f.properties)")
        assert len({point["color"] for point in paint}) == 5
        assert all(palette[point["type"]] == point["color"] for point in paint)
    kind.select_option("fav")
    expect(status).to_have_text("Showing 2 nodes out of 6 stored")
    for value, expected in (("2", "<London>"), ("1", "Relay East"), ("4", "Meridian"), ("3", "MÉSH Room")):
        kind.select_option(value)
        expect(status).to_have_text("Showing 1 node out of 6 stored")
        if instrumented:
            frame.wait_for_function("async name=>{const {features}=await "+source+".getData();"
                                    "return features.length===1 && features[0].properties.name===name}", arg=expected)
    name.fill("  éSH r  ")
    name.press("Enter")
    expect(status).to_have_text("Showing 1 node out of 6 stored")
    name.fill("relay")
    filters.get_by_role("button", name="Search").click()
    expect(status).to_have_text("Showing 0 nodes out of 6 stored")
    if instrumented:
        frame.wait_for_function("async()=>!(await "+source+".getData()).features.length")
    filters.get_by_role("button", name="Reset").click()
    expect(status).to_have_text("Showing 5 nodes out of 6 stored")
    if instrumented:
        frame.wait_for_function("async()=>(await "+source+".getData()).features.length===5")
        assert frame.evaluate(camera) == before
    assert page.evaluate("window.gpsReads") == reads
    print("Verified map type and name filters, stored totals and reset without refetching contacts.")


def check_settings(page, origin):
    page.evaluate("localStorage.setItem('contactMap',JSON.stringify({enabled:false,cdn:'https://old.invalid/leaflet/'}))")
    page.reload()
    page.set_viewport_size({"width": 600, "height": 800})
    page.get_by_role("button", name="Settings", exact=True).click()
    nav = page.get_by_role("navigation", name="Console views")
    menu = nav.get_by_role("combobox", name="Console view")
    expect(menu).to_be_hidden()
    page.set_viewport_size({"width": 599, "height": 800})
    expect(menu).to_have_value("settings")
    assert menu.bounding_box()["width"] == nav.bounding_box()["width"]
    expect(nav.get_by_role("button")).to_have_count(0)
    expect(menu.locator("option[value=map]")).to_have_count(0)
    map_tab = page.get_by_role("button", name="Map", exact=True)
    expect(map_tab).to_be_hidden()
    expect(page.locator("#mapSources")).to_be_hidden()
    menu.select_option("contacts")
    expect(page.locator("#people .record").first).to_contain_text("51.505000, -0.090000")
    expect(page.locator("#people a")).to_have_count(0)
    page.locator("#people").get_by_role("button",name="<London>",exact=True).click()
    card = page.get_by_role("dialog")
    expect(card.get_by_role("button",name="Favourite",exact=True)).to_be_enabled()
    expect(card.get_by_role("button",name="Open in map")).to_have_count(0)
    card.get_by_role("button",name="Close contact card").click()
    menu.select_option("settings")
    page.locator("#mapEnabled").check()
    fields = {"maplibreCdn": (CDN, origin + "/mirror/"),
              "lightStyle": (STYLES + "bright", origin + "/light"),
              "darkStyle": (STYLES + "dark", origin + "/dark")}
    for key, (default, custom) in fields.items():
        field = page.locator("#" + key)
        expect(field).to_have_value(default)
        field.fill(custom.rstrip("/"))
    page.get_by_role("button", name="Save map settings").click()
    expect(menu.locator("option[value=map]")).to_have_count(1)
    expect(menu).to_have_value("settings")
    page.set_viewport_size({"width": 820, "height": 800})
    expect(nav.get_by_role("button", name="Settings")).to_have_attribute("aria-current", "page")
    page.reload()
    page.get_by_role("button", name="Settings", exact=True).click()
    for key, (_, custom) in fields.items():
        expect(page.locator("#" + key)).to_have_value(custom)
    check_focused_map(page, True)
    map_tab.click()
    expect(page.locator("#mapStatus")).to_have_text("Showing 5 nodes out of 6 stored")
    frame = map_frame(page)
    ready = """mode=>window.testMap?.loaded() && testMap.getLayer(mode) &&
        testMap.queryRenderedFeatures(undefined,{layers:['meshcore-contacts']}).length > 0"""
    frame.wait_for_function(ready, arg="light")
    assert frame.evaluate("testMap.queryRenderedFeatures(undefined,{layers:['meshcore-contacts']}).length") == 5
    check_map_filters(page, True)
    point = frame.evaluate("() => { const {x,y}=testMap.project([-0.09,51.505]); return {x,y}; }")
    card = open_pin(page,frame,"<London>",point)
    expect(card.get_by_text("Repeater",exact=True)).to_be_visible()
    expect(card.get_by_role("button",name="Delete contact")).to_be_enabled()
    expect(card.get_by_role("button",name="Open in chat")).to_have_count(0)
    saved_reads = page.evaluate("window.gpsReads")
    card.get_by_role("button",name="Favourite",exact=True).click()
    expect(card.get_by_role("button",name="Unfavourite")).to_be_enabled()
    card.get_by_role("button",name="Open in map").click()
    expect(card).to_be_hidden()
    frame.wait_for_function("Math.abs(testMap.getCenter().lat-51.505)<0.000001")
    assert page.evaluate("window.gpsReads") == saved_reads
    # Remove the current feature from the layer and check that navigation rebuilds the map.
    card = open_pin(page,frame,"<London>")
    expect(card.get_by_role("button",name="Unfavourite")).to_be_enabled()
    frame.evaluate("testMap.removeLayer('meshcore-contacts')")
    card.get_by_role("button",name="Open in map").click()
    page.wait_for_function("n=>window.gpsReads>n",arg=saved_reads)
    frame = map_frame(page)
    frame.wait_for_function("window.testMap?.loaded() && testMap.getLayer('meshcore-contacts')")
    assert abs(frame.evaluate("testMap.getCenter().lat")-51.505)<0.000001
    camera = "JSON.stringify([testMap.getCenter(),testMap.getZoom()])"
    frame.evaluate("testMap.jumpTo({center:[-0.087,51.505],zoom:14})")
    original = frame.evaluate(camera)
    page.emulate_media(color_scheme="dark")
    frame.wait_for_function(ready, arg="dark")
    page.locator("#theme").click()  # Auto to Light, while the OS stays dark.
    frame.wait_for_function(ready, arg="light")
    assert frame.evaluate(camera) == original
    page.locator("#theme").click()
    frame.wait_for_function(ready, arg="dark")
    # Reproduce the interval after counting contacts and before the dark style returns.
    dark_style = origin + "/dark"
    held = []
    page.route(dark_style, lambda route: held.append(route))
    with page.expect_request(lambda request: request.url == dark_style):
        map_tab.click()
    frame = map_frame(page)
    expect(page.locator("#mapStatus")).to_have_text("Showing 5 nodes out of 6 stored")
    expect(frame.locator("canvas")).to_be_visible()
    expect(frame.locator("#status")).to_have_text("Loading map…")
    expect(frame.locator("#canvas")).to_have_css("background-color", "rgb(20, 20, 20)")
    assert held
    for route in held:
        route.continue_()
    page.unroute(dark_style)
    expect(frame.locator("#status")).to_be_empty()
    page.get_by_role("button", name="Overview", exact=True).click()
    page.evaluate("window.emptyMap=true")
    map_tab.click()
    expect(page.locator("#mapStatus")).to_have_text("Showing 0 nodes out of 6 stored")
    frame = map_frame(page)
    frame.wait_for_function("window.testMap?.loaded() && testMap.getLayer('dark')")
    assert frame.evaluate("[testMap.getCenter().toArray(),testMap.getZoom()]") == [[0, 0], 1]
    print("Verified custom CDN and styles, migrated toggle, pagination, contact card, empty map and camera retention.")


def check_public_maps(page):
    page.evaluate("window.singleMap=true")
    tab = page.get_by_role("button", name="Map", exact=True)
    for style in ("bright", "dark"):
        with page.expect_response(lambda r: r.url == STYLES + style and r.status == 200):
            if style == "bright":
                tab.click()
            else:
                page.emulate_media(color_scheme="dark")
        frame = map_frame(page)
        expect(frame.locator("#status")).to_be_empty(timeout=30000)
        expect(frame.locator(".maplibregl-ctrl-attrib-inner")).to_contain_text("OpenFreeMap")
        card = open_pin(page,frame,"<London>")
        card.get_by_role("button",name="Close contact card").click()
        expect(frame.locator("#status")).to_be_empty()
    print("Rendered both public OpenFreeMap styles and selected the contact in each.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--node")
    parser.add_argument("--chromium")
    args = parser.parse_args()
    server = ThreadingHTTPServer(("127.0.0.1", 0), partial(Handler, directory=str(ROOT)))
    Thread(target=server.serve_forever, daemon=True).start()
    origin = args.node or f"http://127.0.0.1:{server.server_port}"
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=args.chromium, headless=not args.node,
                                     args=["--no-proxy-server", "--enable-unsafe-swiftshader"])
        page = browser.new_page(viewport={"width": 820, "height": 800}, color_scheme="light")
        install_fixtures(page)
        resources = []
        page.on("request", lambda r: resources.append(r.url))
        page.goto(origin)
        page.get_by_role("button", name="Settings", exact=True).click()
        assert not any("unpkg.com" in u or "openfreemap.org" in u for u in resources)
        assert page.locator("#map h2").count() == 0
        check_radio_layout(page)
        check_contact_list(page)
        check_loading_theme(page)
        if args.node:
            tiles = []
            page.on("response", lambda r: tiles.append(r.url) if r.ok and re.search(
                r"^https://tiles\.openfreemap\.org/.*/\d+/\d+/\d+\.pbf(?:$|\?)", r.url) else None)
            check_focused_map(page, False)
            check_map_filters(page, False)
            check_public_maps(page)
            assert tiles, "No vector tiles loaded from OpenFreeMap"
        else:
            check_settings(page, origin)
        assert not any("tile.openstreetmap.org/" in u for u in resources)
        browser.close()
    server.shutdown()
