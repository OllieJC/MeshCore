"""Exercise the companion web chat with synthetic radio traffic in Chromium."""
import argparse
import re
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Thread

from playwright.sync_api import expect, sync_playwright

ROOT = Path(__file__).resolve().parents[2] / "lib/MeshWeb"
CHANNEL, EMPTY, PEER, NEW_PEER = "c"+"a"*16, "c"+"b"*16, "d"+"d"*64, "d"+"e"*64


class Radio:
    def __init__(self):
        self.node = "a"*64
        self.boot = 123
        self.channels = [{"thread": CHANNEL, "name": "#local", "id": 1},
                         {"thread": EMPTY, "name": "Public", "id": 0}]
        self.messages = []
        self.heard = []
        self.readings = [{"channel":1,"name":"voltage","value":4.12},{"channel":2,"name":"temperature","value":0}]
        self.packet = "06404EFEA5D5" + "12"*16
        self.undecoded = None
        self.calls = []
        self.logged_in = True
        self.people = [{"name":"Robin", "type":1, "id":NEW_PEER[1:], "favourite":False},
                       {"name":"Ada", "type":1, "id":"a"*64, "lat":51, "lon":0, "hops":1, "path":"7A",
                        "seen":1796076000,"updated":1796073000, "favourite":True}]

    def add(self, thread, text, sent=False, source="#local"):
        self.messages.append(dict(thread=thread, time=1796076000, source=source, text=text, sent=sent))

    def handle(self, route):
        path = route.request.url.split("/api/")[-1]
        data = route.request.post_data_json
        self.calls.append((path, data))
        if path == "logout":
            self.logged_in = False
            return route.fulfill(json={})
        if path == "login":
            self.logged_in = True
        if not self.logged_in:
            return route.fulfill(status=401, json={"error": "Sign in"})
        if path in ("state", "login"):
            return route.fulfill(json={"role": "companion", "name": "Chat test", "nodeId": self.node, "tx": 1})
        if path == "contacts":
            rows = [p for p in self.people if not data.get("favourite") or p["favourite"]]
            return route.fulfill(json={"contacts":rows,"total":len(self.people),"next":-1})
        if path == "contact":
            matches = [p for p in self.people if p["id"] == data.get("id") or p["name"] == data.get("name")]
            contact = matches[0] if len(matches) == 1 else None
            if data.get("action"):
                assert contact and data["id"] == contact["id"]
                if data["action"] == "telemetry":
                    if "tag" not in data:
                        return route.fulfill(json={"tag":137})
                    assert data["tag"] == 137
                    if self.readings is None:
                        return route.fulfill(status=400,json={"error":"Telemetry request timed out"})
                    return route.fulfill(json={"sensors":self.readings,"packet":self.packet,"undecoded":self.undecoded})
                if data["action"] == "favourite":
                    contact["favourite"] = data["favourite"]
                elif data["action"] == "delete":
                    self.people.remove(contact)
                    contact = None
            return route.fulfill(json={"contact":contact,"ambiguous":len(matches)>1,"total":len(self.people)})
        if path == "join":
            self.channels.append({"thread":"c"+"f"*16,"name":data["name"],"id":2})
            return route.fulfill(json={"channels":self.channels})
        assert path in ("chat", "messages", "send"), path
        if path == "send" and "resend" not in data:
            thread = "d"+data["peer"] if "peer" in data else data["thread"]
            self.add(thread, data["text"], True, source="Robin" if thread == NEW_PEER else "#local")
        start = data.get("since", 0) if data.get("bootId", self.boot) == self.boot else 0
        reply = dict(cursor=len(self.messages), bootId=self.boot, messages=self.messages[max(start,len(self.messages)-8):])
        if self.heard and data.get("heardRevision", 0) != self.heard[0]["count"]:
            reply["heard"] = self.heard
            reply["heardRevision"] = self.heard[0]["count"]
        if path == "chat":
            reply["channels"] = self.channels
        route.fulfill(json=reply)


def exercise(page, origin, radio, shots):
    def tab(name):
        nav = page.get_by_role("navigation", name="Console views")
        nav.wait_for()
        menu = nav.get_by_role("combobox", name="Console view")
        if menu.is_visible():
            menu.select_option(name)
        else:
            nav.locator('button[data-tab="'+name+'"]').click()

    def choose(thread):
        page.locator('#channels button[data-thread="'+thread+'"]').click()

    def send(text):
        page.locator("#message").fill(text)
        page.locator("#compose button").click()
        expect(page.locator("#message")).to_have_value("")

    def shot(name):
        if shots:
            page.locator("#chat").screenshot(path=str(Path(shots)/("chat-"+name+".png")))

    channels, log = page.locator("#channels"), page.locator("#messages")
    radio.add(CHANNEL, "Ada: First report for @[Robin]")
    radio.add(CHANNEL, "Received, @[MÉSH Room] and @[<b>Ada</b>]. @[] @[unfinished", True)
    radio.messages[0]["hops"] = 7
    radio.messages[1]["hash"] = "1122334455667788"
    radio.add(PEER, "Same name, private message for @[Robin]")
    radio.add(CHANNEL, "Ada: Twice")
    radio.add(CHANNEL, "Ada: Twice")
    radio.messages[-1]["hops"] = -1
    page.goto(origin)
    tab("chat")
    expect(channels.locator("button")).to_have_count(3)
    choose(CHANNEL)
    expect(log.locator(".bubble")).to_have_count(4)
    expect(log.locator(".bubble strong").first).to_have_text("Ada")
    expect(log.locator(".mine strong")).to_have_text("You")
    expect(log.locator(".chatMeta").first).to_contain_text("7 Hops")
    expect(log.locator(".chatMeta").nth(2)).to_contain_text("Hops Unknown")
    expect(log.locator(".chatMeta").last).to_contain_text(" · Direct")
    own_meta = log.locator(".mine .chatMeta")
    expect(own_meta).to_contain_text("Heard 0 Repeats")
    own_meta.get_by_text("Heard 0 Repeats").click()
    expect(page.get_by_role("dialog")).to_contain_text("No repeats heard")
    page.get_by_role("button",name="Close contact card").click()
    for count, label in ((1,"Heard 1 Repeat"),(8,"Heard 8 Repeats")):
        update = {"hash":radio.messages[1]["hash"],"count":count,"id":1,
                  "recent":[{"time":1234567,"relay":"ABCD","hops":7,"snr":-3}]}
        page.evaluate("data => receiveChat(data)",{"bootId":radio.boot,"heard":[update]})
        expect(own_meta.get_by_text(label,exact=True)).to_be_visible()
    own_meta.get_by_text("Heard 8 Repeats").click()
    expect(page.get_by_role("dialog")).to_contain_text("relay ABCD")
    page.get_by_role("button",name="Close contact card").click()
    expect(log.locator(".bubble p").first).to_have_text("First report for @Robin")
    expect(log.locator(".mine p")).to_have_text("Received, @MÉSH Room and @<b>Ada</b>. @[] @[unfinished")
    expect(log.locator(".mine .mention")).to_have_count(2)
    expect(log.locator(".mine p b")).to_have_count(0)
    expect(channels.locator(".mention")).to_have_text("@Robin")
    expect(channels.locator("button button")).to_have_count(0)
    original_time = own_meta.locator("time").get_attribute("datetime")
    original_msg = radio.messages[1]
    send_again = own_meta.get_by_text("Send Again")
    before = len([c for c in radio.calls if c[0] == "send"])
    page.once("dialog", lambda dialog: dialog.dismiss())
    send_again.click()
    assert len([c for c in radio.calls if c[0] == "send"]) == before
    expect(own_meta.locator("time")).to_have_attribute("datetime", original_time)
    expect(own_meta).to_contain_text("Heard 8 Repeats")

    page.route("**/api/send", lambda route: route.fulfill(status=400,json={"error":"Radio queue full"}), times=1)
    page.once("dialog", lambda dialog: dialog.accept())
    send_again.click()
    expect(page.locator("#notice")).to_have_text("Radio queue full")
    expect(own_meta.locator("time")).to_have_attribute("datetime", original_time)
    expect(own_meta).to_contain_text("Heard 8 Repeats")

    # The node heard another repeat since our last poll. Its resend reply supplies the baseline.
    radio.heard = [{**update, "count":9}]
    page.once("dialog", lambda dialog: dialog.accept())
    with page.expect_request("**/api/send") as req:
        send_again.click()
    assert req.value.post_data_json["resend"] == original_msg["hash"]
    assert req.value.post_data_json["time"] == original_msg["time"]
    assert req.value.post_data_json["text"] == original_msg["text"]
    expect(own_meta).to_contain_text("Heard 0 Repeats")
    timestamp = own_meta.locator("time")
    assert timestamp.evaluate("el => Math.abs(Date.now() - Date.parse(el.dateTime)) < 5000")
    resend_time = timestamp.get_attribute("datetime")
    expect(channels.locator('[data-thread="'+CHANNEL+'"] time')).to_have_attribute("datetime",resend_time)
    expect(log.locator(".bubble")).to_have_count(4)
    own_meta.get_by_text("Heard 0 Repeats").click()
    expect(page.get_by_role("dialog")).to_contain_text("No repeats heard")
    expect(page.get_by_role("dialog")).not_to_contain_text("relay ABCD")
    page.get_by_role("button",name="Close contact card").click()

    page.reload(); tab("chat"); choose(CHANNEL)
    expect(own_meta).to_contain_text("Heard 0 Repeats")
    expect(timestamp).to_have_attribute("datetime",resend_time)
    page.once("dialog", lambda dialog: dialog.accept())
    with page.expect_request("**/api/send") as retry:
        send_again.click()
    assert retry.value.post_data_json["time"] == original_msg["time"]
    assert retry.value.post_data_json["resend"] == original_msg["hash"]
    expect(timestamp).not_to_have_attribute("datetime",resend_time)
    resend_time = timestamp.get_attribute("datetime")

    radio.heard[0] = {**radio.heard[0], "count":10, "recent":[*update["recent"], {**update["recent"][0],"relay":"EF01"}]}
    page.evaluate("data => receiveChat(data)", {"bootId":radio.boot,"heard":radio.heard})
    own_meta.get_by_text("Heard 1 Repeat",exact=True).click()
    expect(page.get_by_role("dialog")).to_contain_text("relay EF01")
    expect(page.get_by_role("dialog")).not_to_contain_text("relay ABCD")
    page.get_by_role("button",name="Close contact card").click()

    assert not any(path == "contact" for path,_ in radio.calls)
    log.get_by_role("button",name="@Robin",exact=True).click()
    card = page.get_by_role("dialog")
    expect(card.get_by_role("heading",name="Robin")).to_be_visible()
    expect(card.get_by_role("button",name="Open in chat")).to_be_visible()
    assert radio.calls[-1] == ("contact",{"name":"Robin"})
    card.get_by_role("button",name="Close contact card").click()
    expect(log).not_to_contain_text("private message")
    left, right = page.locator("#chatList").bounding_box(), page.locator("#chatThread").bounding_box()
    assert left["x"] + left["width"] < right["x"] and abs(left["y"] - right["y"]) <= 1
    assert abs(left["height"] - right["height"]) <= 1
    for mode in ("dark", "light"):
        page.emulate_media(color_scheme=mode)
        divider = page.locator("#chatList details")
        expect(divider).to_have_css("border-top-width","1px")
        expect(divider).to_have_css("border-top-color",channels.locator("button").first.evaluate("e=>getComputedStyle(e).borderTopColor"))
        current = channels.locator(".threadChoice[aria-current=true]")
        other_thread = channels.locator(".threadChoice").filter(has_text="Public")
        other_thread.hover()
        for prop in ("background-color", "box-shadow"):
            expect(other_thread).to_have_css(prop, current.evaluate("(el, prop) => getComputedStyle(el).getPropertyValue(prop)", prop))
        page.mouse.move(0, 0)
        own = log.locator(".mine")
        other = log.locator(".bubble").first
        assert own.bounding_box()["x"] > other.bounding_box()["x"]
        assert own.evaluate("e=>getComputedStyle(e).backgroundColor") != other.evaluate("e=>getComputedStyle(e).backgroundColor")
        assert log.locator(".mention").first.evaluate("e=>getComputedStyle(e).color !== getComputedStyle(e.parentElement).color")
        shot("desktop-"+mode)
    card = page.get_by_role("dialog")
    author = log.get_by_role("button",name="Ada",exact=True).first
    author.click()
    expect(card).to_contain_text("Matched by display name")
    expect(card).to_contain_text("51.000000, 0.000000")
    expect(card).to_contain_text("1 hop · 7A")
    expect(card).to_contain_text("Last advert")
    fetch = card.get_by_role("button",name=re.compile(r"^(Get|Refresh) Telemetry$"))
    last_fetch = card.locator("dt",has_text="Last telemetry fetch").locator("+ dd")
    expect(card.locator("#cardActions button").first).to_have_text("Get Telemetry")
    expect(card.locator("#cardActions button").nth(1)).to_have_text("Unfavourite")
    expect(last_fetch).to_have_count(0)
    assert not any(body.get("action") == "telemetry" for _,body in radio.calls)
    fetch.click()
    expect(fetch).to_be_disabled()
    expect(last_fetch).to_be_visible()
    expect(fetch).to_have_text("Refresh Telemetry")
    expect(card).to_contain_text("4.12 V")
    expect(card).to_contain_text("0 °C")
    packet_row = card.locator("dt",has_text="Last telemetry bytes").locator("+ dd")
    expect(packet_row).to_have_text(radio.packet.lower())
    stamp = last_fetch.inner_text()
    radio.readings = None
    fetch.click()
    expect(card).to_contain_text("Telemetry request timed out")
    expect(fetch).to_have_text("Refresh Telemetry")
    expect(last_fetch).to_have_text(stamp)
    expect(card).to_contain_text("4.12 V")
    radio.readings = [{"channel":1,"name":"voltage","value":0},
                      {"channel":2,"name":"gps","value":{"latitude":51,"longitude":0,"altitude":17}},
                      {"channel":10,"name":"digital_in","value":1},
                      {"channel":7,"type":228,"name":"generic","value":[0,3,9]},
                      {"channel":6,"name":"generic","value":107101},
                      {"channel":2,"name":"generic","value":2602},
                      {"channel":1,"name":"temperature","value":45}]
    radio.undecoded = "09E701670000"
    radio.packet = "06404EFEA5D5" + "AF"*32
    fetch.click()
    # Close before the reply and open a different contact.
    page.keyboard.press("Escape")
    log.get_by_role("button",name="@Robin",exact=True).click()
    expect(card.get_by_role("heading",name="Robin")).to_be_visible()
    page.wait_for_function("pendingTelemetry.size === 0")
    expect(last_fetch).to_have_count(0)
    page.keyboard.press("Escape")
    author.click()
    expect(card).not_to_contain_text("4.12 V")
    groups = card.locator(".sensorChannel")
    def check_readings():
        expected = [
            (1, ["Voltage","Temperature"], ["0 V","45 °C"]),
            (2, ["GPS · Latitude","GPS · Longitude","GPS · Altitude","Generic"], ["51","0","17 m","2602"]),
            (6, ["Generic"], ["107101"]),
            (7, ["Generic","Generic","Generic"], ["0","3","9"]),
            (10, ["Digital In"], ["1"]),
        ]
        expect(groups.locator(":scope > dt")).to_have_text([f"Telemetry Channel {n}" for n,_,_ in expected])
        for group, (_, names, values) in zip(groups.all(), expected):
            expect(group.locator("dl dt")).to_have_text(names)
            expect(group.locator("dl dd")).to_have_text(values)
        expect(card.locator("#cardDetails > div:last-child > dt")).to_have_text("Last telemetry fetch")
    check_readings()
    expect(card).to_contain_text("Undecoded LPP bytes")
    expect(card).to_contain_text("09e701670000")
    expect(packet_row).to_have_text(radio.packet.lower())
    expect(last_fetch).not_to_have_text(stamp)
    stamp = last_fetch.inner_text()
    # Reopen a snapshot written by web-telem3 after reloading the page.
    page.evaluate("""() => {
        const key = telemetryKey(currentCard.person.id);
        const saved = JSON.parse(localStorage.getItem(key));
        Object.assign(saved.sensors.find(s=>s.type === 228), {
            name:'particulate_matter',value:{'PM1.0':0,'PM2.5':3,'PM10':9}
        });
        localStorage.setItem(key,JSON.stringify(saved));
    }""")

    for mode, bg in (("dark","rgb(0, 0, 0)"),("light","rgb(255, 255, 255)")):
        page.emulate_media(color_scheme=mode)
        expect(card).to_have_css("background-color",bg)
        channel = groups.first
        for prop in ("font-weight","color"):
            label_style = channel.locator("dl dt").first.evaluate("(el, prop) => getComputedStyle(el).getPropertyValue(prop)",prop)
            expect(channel.locator(":scope > dt")).to_have_css(prop,label_style)
    if shots:
        page.screenshot(path=str(Path(shots)/"contact-card-desktop.png"))
    assert card.evaluate("e=>getComputedStyle(e,'::backdrop').backgroundColor") == "rgba(0, 0, 0, 0.8)"
    page.set_viewport_size({"width":1080,"height":430})
    page.evaluate("window.scrollTo(0,0)")
    assert page.evaluate("getComputedStyle(document.body).overflowY !== 'hidden'")
    page.mouse.move(6,20); page.mouse.wheel(0,180)
    page.wait_for_function("scrollY>0")
    page.set_viewport_size({"width":1080,"height":820})
    card.get_by_role("button",name="Unfavourite",exact=True).click()
    expect(card.get_by_role("button",name="Favourite",exact=True)).to_be_enabled()
    assert radio.calls[-1][1] == {"action":"favourite","favourite":False,"id":"a"*64}
    page.mouse.click(4,4)
    expect(card).to_be_hidden()
    radio.people.append({"name":"Ada","id":"b"*64})
    author.click()
    expect(card).to_contain_text("Several stored contacts")
    expect(fetch).to_have_count(0)
    expect(card.get_by_role("button",name="Delete contact")).to_have_count(0)
    expect(card.get_by_role("button",name="Open in chat")).to_have_count(0)
    page.keyboard.press("Escape"); radio.people.pop()
    send("Outgoing on local")
    assert radio.calls[-1][1]["channel"] == 1 and radio.calls[-1][1]["thread"] == CHANNEL
    count = len(radio.calls)
    page.set_viewport_size({"width":390, "height":844})
    page.locator("#chatBack").click()
    expect(page.locator("#chatThread")).to_be_hidden()
    page.locator("#chatSearch").fill("PUB")
    expect(channels.locator("button")).to_have_count(1)
    page.locator("#chatSearch").fill("")
    list_height = page.locator("#chatList").bounding_box()["height"]
    shot("mobile-list")
    choose(PEER)
    expect(page.locator("#chatList")).to_be_hidden()
    assert abs(page.locator("#chatThread").bounding_box()["height"] - list_height) <= 1
    expect(log.locator(".bubble")).to_have_count(1)
    expect(log).to_contain_text("Same name, private message")
    assert len(radio.calls) == count
    page.locator("#chatTitle button").click()
    expect(card).to_contain_text("no longer stored")
    expect(card).to_contain_text(PEER[1:])
    box = card.bounding_box()
    assert box == {"x":0,"y":0,"width":390,"height":844}, box
    expect(card.get_by_role("button",name="Open in chat")).to_have_count(0)
    card.get_by_role("button",name="Close contact card").click()
    expect(card).to_be_hidden()
    send("Private reply")
    assert radio.calls[-1][1]["peer"] == PEER[1:] and "channel" not in radio.calls[-1][1]
    assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
    shot("mobile-thread")

    # Reopening the same ring keeps distinct identical posts and deduplicates old reads.
    page.reload(); tab("chat"); choose(CHANNEL)
    expect(log.get_by_text("Heard 1 Repeat",exact=True)).to_be_visible()
    expect(log.locator(".mine time").first).to_have_attribute("datetime",resend_time)
    expect(log.locator(".bubble")).to_have_count(5)
    expect(log.get_by_text("Twice", exact=True)).to_have_count(2)
    expect(log.get_by_role("button",name="@Robin",exact=True)).to_have_count(1)
    page.locator("#logout").click()
    expect(page.locator("#app")).to_be_hidden()
    expect(log).to_be_empty()
    radio.boot += 1; radio.messages.clear(); radio.heard.clear(); radio.add(CHANNEL,"Ada: After restart")
    page.locator("#credential").fill("fixture"); page.locator("#login button").click()
    tab("chat"); choose(CHANNEL)
    expect(log.locator(".bubble")).to_have_count(6)
    expect(log).to_contain_text("After restart")
    extra = [{"name":name,"type":kind,"id":digit*64,"favourite":False}
             for name,kind,digit in [("Room",3,"1"),("Sensor",4,"2"),("Unknown",0,"3")]]
    radio.people.extend(extra)
    tab("contacts")
    page.locator("#people").get_by_role("button",name="Ada",exact=True).click()
    expect(fetch).to_have_text("Refresh Telemetry")
    expect(last_fetch).to_have_text(stamp)
    check_readings()
    assert card.evaluate("e=>e.scrollWidth <= e.clientWidth")
    value = groups.get_by_text("107101", exact=True)
    value.scroll_into_view_if_needed()
    bounds = value.bounding_box()
    value.dblclick()
    assert value.evaluate("""e=>{
        const s = getSelection();
        return s.toString() === e.textContent && e.contains(s.anchorNode) && e.contains(s.focusNode);
    }""")
    assert value.bounding_box() == bounds
    # Firefox for Android draws the trailing selection handle up to 34 CSS pixels past the text.
    assert bounds["x"] + bounds["width"] + 34 <= page.evaluate("visualViewport.width")
    page.evaluate("getSelection().removeAllRanges()")
    assert sum(body.get("action") == "telemetry" and "tag" not in body for _,body in radio.calls) == 3
    expect(packet_row).to_have_text(radio.packet.lower())
    radio.readings = []
    radio.packet = "06404EFEA5D5" + "EF"*16
    fetch.click()
    expect(packet_row).to_have_text(radio.packet.lower())
    expect(groups).to_have_count(0)
    expect(card.locator("#cardDetails > div:last-child > dt")).to_have_text("Last telemetry fetch")
    expect(fetch).to_have_text("Refresh Telemetry")
    page.reload(); tab("contacts")
    page.locator("#people").get_by_role("button",name="Ada",exact=True).click()
    expect(packet_row).to_have_text(radio.packet.lower())
    expect(fetch).to_have_text("Refresh Telemetry")
    radio.readings = None
    fetch.click()
    expect(card).to_contain_text("Telemetry request timed out")
    expect(packet_row).to_have_text(radio.packet.lower())
    page.keyboard.press("Escape")
    for person in extra:
        page.locator("#people").get_by_role("button",name=person["name"],exact=True).click()
        expect(card.get_by_role("button",name="Favourite",exact=True)).to_be_enabled()
        expect(card.get_by_role("button",name="Open in chat")).to_have_count(int(person["type"] == 3))
        card.get_by_role("button",name="Close contact card").click()
    del radio.people[-len(extra):]
    page.locator("#people").get_by_role("button",name="Robin",exact=True).click()
    expect(card.get_by_role("button",name="Favourite",exact=True)).to_be_enabled()
    if shots:
        page.screenshot(path=str(Path(shots)/"contact-card-mobile.png"))
    page.once("dialog",lambda dialog: dialog.dismiss())
    card.get_by_role("button",name="Delete contact").click()
    expect(card).to_be_visible()
    assert not any(body.get("action") == "delete" for _,body in radio.calls)
    card.get_by_role("button",name="Open in chat").click()
    expect(page.locator("#chatTitle")).to_have_text("Robin")
    expect(page.get_by_role("combobox", name="Console view")).to_have_value("chat")
    expect(log).to_contain_text("No messages yet.")
    send("Starting a direct chat")
    assert radio.calls[-1][1]["peer"] == NEW_PEER[1:]
    # Another tab picks up a write without fetching the ring.
    second = page.context.new_page()
    second.goto(origin)
    second.locator('button[data-tab="chat"]').click()
    second.locator(f'[data-thread="{NEW_PEER}"]').click()
    send("Shared with other tab")
    expect(second.locator("#messages")).to_contain_text("Shared with other tab")
    second.close()

    page.locator("#chatBack").click()
    page.locator("#chatList summary").click()
    page.locator("#channelName").fill("#new")
    page.locator("#join button").click()
    expect(page.locator("#chatTitle")).to_have_text("#new")
    # A channel removed from the device keeps its history and loses its send action.
    radio.channels.pop(0)
    tab("overview"); tab("chat"); choose(CHANNEL)
    expect(log).to_contain_text("After restart")
    expect(page.locator("#compose")).to_be_hidden()
    tab("contacts")
    page.locator("#people").get_by_role("button",name="Robin",exact=True).click()
    page.once("dialog",lambda dialog: dialog.accept())
    card.get_by_role("button",name="Delete contact").click()
    expect(card).to_be_hidden()
    expect(page.locator("#people").get_by_role("button",name="Robin")).to_have_count(0)
    assert len(radio.people) == 1
    tab("chat"); choose(NEW_PEER)
    expect(log).to_contain_text("Starting a direct chat")
    radio.node = "b"*64; radio.messages.clear()
    page.reload(); tab("chat")
    expect(channels.locator("button")).to_have_count(2)
    expect(channels).not_to_contain_text("#local")
    expect(log.locator(".bubble")).to_have_count(0)

    tab("contacts")
    page.locator("#people").get_by_role("button",name="Ada",exact=True).click()
    expect(fetch).to_have_text("Get Telemetry")
    expect(last_fetch).to_have_count(0)
    page.keyboard.press("Escape")

    # Fill this node’s browser archive to the limit, then receive through normal polling.
    prefix = "meshChat.v1."+radio.node+"."
    page.evaluate("""([prefix,thread])=>{
        for (let seq=1;seq<=1000;seq++) localStorage.setItem(prefix+'1.'+seq,JSON.stringify(
            {seq,at:seq,time:100,thread,source:'Public',text:'Saved '+seq,sent:false}));
    }""", [prefix, EMPTY])
    page.reload(); tab("chat"); choose(EMPTY)
    expect(log.locator(".bubble")).to_have_count(1000)
    radio.add(EMPTY, "Robin: Via poll", source="Public")
    expect(log.get_by_text("Via poll", exact=True)).to_be_visible(timeout=20000)
    expect(log.locator(".bubble")).to_have_count(1000)
    assert page.evaluate("prefix=>localStorage.getItem(prefix+'1.1')",prefix) is None


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--chromium")
    parser.add_argument("--node", help="Serve the page from this URL. All API calls use fixtures.")
    parser.add_argument("--screenshots", help="Optional directory for layout checks.")
    args = parser.parse_args()
    server = ThreadingHTTPServer(("127.0.0.1",0), partial(SimpleHTTPRequestHandler,directory=ROOT))
    Thread(target=server.serve_forever,daemon=True).start()
    try:
        with sync_playwright() as playwright:
            browser = playwright.chromium.launch(executable_path=args.chromium)
            context = browser.new_context(viewport={"width":1080,"height":820})
            radio = Radio()
            context.route("**/api/**", radio.handle)
            page = context.new_page()
            errors = []
            page.on("pageerror", lambda error: errors.append(str(error)))
            exercise(page,args.node or f"http://127.0.0.1:{server.server_port}",radio,args.screenshots)
            assert not errors, errors
            print("Passed desktop and mobile chat, recipient isolation, persistence, reboot, cross-tab updates and join.")
            browser.close()
    finally:
        server.shutdown()
