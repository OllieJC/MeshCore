"""Embed the console and its content-addressed wordmark in flash."""
import gzip
import hashlib
import runpy
from pathlib import Path


def compressed_array(name, data):
    packed = gzip.compress(data, compresslevel=9, mtime=0)
    return f"static const unsigned char {name}[] = {{" + ",".join(map(str, packed)) + "};\n"


Import("env")
source = Path(env.subst("$PROJECT_DIR")) / "lib/MeshWeb/index.html"
html = source.read_bytes()
logo = (source.parent / "wordmark.svg").read_bytes()
logo_path = "/meshcore-" + hashlib.sha256(logo).hexdigest()[:12] + ".svg"
logo_src = b'src="wordmark.svg"'
if html.count(logo_src) != 1:
    raise ValueError("Expected one console wordmark")
html = html.replace(logo_src, f'src="{logo_path}"'.encode())
for asset in ("vendor/js-sha512/sha512.min.js", "sha512crypt.js", "vendor/js-sha256/sha256.min.js", "chat.js", "contact-card.js"):
    tag = f'<script src="{asset}"></script>'.encode()
    if html.count(tag) != 1:
        raise ValueError(f"Expected one local script tag for {asset}")
    html = html.replace(tag, b"<script>" + (source.parent / asset).read_bytes() + b"</script>")
folder = Path(env.subst("$BUILD_DIR")) / "mesh-web"
folder.mkdir(parents=True, exist_ok=True)
cert = folder / "BearCertificateTemplate.h"
template = runpy.run_path(str(source.parent / "cert_template.py"))["header"]()
if not cert.exists() or cert.read_text() != template:
    cert.write_text(template)
header = folder / "ConsolePage.h"
target = folder / "ConsoleTarget.h"
target_text = f'#define MESH_WEB_TARGET "{env.subst("$PIOENV")}"\n'
if not target.exists() or target.read_text() != target_text:
    target.write_text(target_text)
tls_marker = b"<!-- tls-settings -->"
tls_form = (source.parent / "tls-settings.html").read_bytes()
content = (f'static const char consoleLogoPath[] = "{logo_path}";\n'
           + compressed_array("consoleLogo", logo) + "#if MESH_WEB_TLS\n"
           + compressed_array("consolePage", html.replace(tls_marker, tls_form)) + "#else\n"
           + compressed_array("consolePage", html.replace(tls_marker, b"")) + "#endif\n")
if not header.exists() or header.read_text() != content:
    header.write_text(content)
env.Append(CPPPATH=[str(folder), env.subst("$PROJECT_SRC_DIR")])
