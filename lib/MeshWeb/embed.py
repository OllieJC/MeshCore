"""Embed the console and its content-addressed wordmark in flash."""
import gzip
import hashlib
import re
import runpy
from platformio.fs import match_src_files
from pathlib import Path


def compressed_array(name, data):
    packed = gzip.compress(data, compresslevel=9, mtime=0)
    return f"static const unsigned char {name}[] = {{" + ",".join(map(str, packed)) + "};\n"


def inline_script(html, asset, enabled=True):
    tag = f'<script src="{asset}"></script>'.encode()
    if html.count(tag) != 1:
        raise ValueError(f"Expected one local script tag for {asset}")
    script = b"<script>" + (source.parent / asset).read_bytes() + b"</script>" if enabled else b""
    return html.replace(tag, script)


Import("env")
source = Path(env.subst("$PROJECT_DIR")) / "lib/MeshWeb/index.html"
html = source.read_bytes()
logo = (source.parent / "wordmark.svg").read_bytes()
logo_path = "/meshcore-" + hashlib.sha256(logo).hexdigest()[:12] + ".svg"
logo_src = b'src="wordmark.svg"'
if html.count(logo_src) != 1:
    raise ValueError("Expected one console wordmark")
html = html.replace(logo_src, f'src="{logo_path}"'.encode())
# Match actual entry points so custom environment names get the same role as their firmware.
sources = match_src_files(env.subst("$PROJECT_SRC_DIR"), env.GetProjectOption("build_src_filter"), ["cpp"])
social = any(Path(path).as_posix() in ("../examples/companion_radio/main.cpp",
                                        "../examples/simple_room_server/main.cpp") for path in sources)
observer = "WITH_MQTT_OBSERVER" in env.Flatten(env.get("CPPDEFINES", []))
for marker, asset in [(b"<!-- observer-settings -->", "observer-settings.html"),
                      (b"/* observer-script */", "observer-settings.js")]:
    html = html.replace(marker, (source.parent / asset).read_bytes() if observer else b"")
assets = ["sha512crypt.js"]
if social:
    assets += ["chat.js", "contact-card.js", "contacts-map.js"]
else:
    html = re.sub(rb"<!-- social -->.*?<!-- /social -->|/\* social \*/.*?/\* /social \*/",
                  b"", html, flags=re.S)
for asset in assets:
    html = inline_script(html, asset)
fallback = "vendor/noble-hashes/sha2.min.js"
folder = Path(env.subst("$BUILD_DIR")) / "mesh-web"
folder.mkdir(parents=True, exist_ok=True)
cert = folder / "BearCertificateTemplate.h"
template = runpy.run_path(str(source.parent / "cert_template.py"))["header"]()
if not cert.exists() or cert.read_text() != template:
    cert.write_text(template)
header = folder / "ConsolePage.h"
target = folder / "ConsoleTarget.h"
ota_target = env.GetProjectOption("custom_ota_target", env.subst("$PIOENV"))
target_text = f'#define MESH_WEB_TARGET "{ota_target}"\n'
if not target.exists() or target.read_text() != target_text:
    target.write_text(target_text)
tls_marker = b"<!-- tls-settings -->"
tls_form = (source.parent / "tls-settings.html").read_bytes()
tls_page = inline_script(html, fallback, enabled=False).replace(tls_marker, tls_form)
http_page = inline_script(html, fallback).replace(tls_marker, b"")
def console_pages(page):
    def packet_logs(enabled):
        if enabled:
            return page.replace(b"/* logging-script */", (source.parent / "logging.js").read_bytes())
        return re.sub(rb"<!-- logging -->.*?<!-- /logging -->", b"", page, flags=re.S).replace(b"/* logging-script */", b"")

    plain = compressed_array("consolePage", packet_logs(False))
    if not any(Path(path).as_posix() == "../examples/simple_repeater/main.cpp" for path in sources):
        return plain
    return "#if LOG_ALWAYS\n" + compressed_array("consolePage", packet_logs(True)) + "#else\n" + plain + "#endif\n"

content = (f'static const char consoleLogoPath[] = "{logo_path}";\n'
           + compressed_array("consoleLogo", logo) + "#if MESH_WEB_TLS\n"
           + console_pages(tls_page) + "#else\n"
           + console_pages(http_page) + "#endif\n")
if not header.exists() or header.read_text() != content:
    header.write_text(content)
env.Append(CPPPATH=[str(folder), env.subst("$PROJECT_SRC_DIR")])
