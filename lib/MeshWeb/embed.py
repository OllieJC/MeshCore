"""Embed the single console asset in flash, independently for each build."""
import gzip
from pathlib import Path

Import("env")
source = Path(env.subst("$PROJECT_DIR")) / "lib/MeshWeb/index.html"
data = gzip.compress(source.read_bytes(), compresslevel=9, mtime=0)
folder = Path(env.subst("$BUILD_DIR")) / "mesh-web"
folder.mkdir(parents=True, exist_ok=True)
header = folder / "ConsolePage.h"
content = "static const unsigned char consolePage[] = {" + ",".join(map(str, data)) + "};\n"
if not header.exists() or header.read_text() != content:
    header.write_text(content)
env.Append(CPPPATH=[str(folder), env.subst("$PROJECT_SRC_DIR")])
