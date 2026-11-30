"""Embed the single console asset in flash, independently for each build."""
import gzip
from pathlib import Path

Import("env")
source = Path(env.subst("$PROJECT_DIR")) / "lib/MeshWeb/index.html"
html = source.read_bytes()
for asset in ("vendor/js-sha512/sha512.min.js", "sha512crypt.js", "vendor/js-sha256/sha256.min.js"):
    tag = f'<script src="{asset}"></script>'.encode()
    if html.count(tag) != 1:
        raise ValueError(f"Expected one local script tag for {asset}")
    html = html.replace(tag, b"<script>" + (source.parent / asset).read_bytes() + b"</script>")
data = gzip.compress(html, compresslevel=9, mtime=0)
folder = Path(env.subst("$BUILD_DIR")) / "mesh-web"
folder.mkdir(parents=True, exist_ok=True)
header = folder / "ConsolePage.h"
target = folder / "ConsoleTarget.h"
target_text = f'#define MESH_WEB_TARGET "{env.subst("$PIOENV")}"\n'
if not target.exists() or target.read_text() != target_text:
    target.write_text(target_text)
content = "static const unsigned char consolePage[] = {" + ",".join(map(str, data)) + "};\n"
if not header.exists() or header.read_text() != content:
    header.write_text(content)
env.Append(CPPPATH=[str(folder), env.subst("$PROJECT_SRC_DIR")])
