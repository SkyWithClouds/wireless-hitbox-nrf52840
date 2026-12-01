"""Assemble uniquely named release assets and check each target manifest."""
from pathlib import Path
import hashlib
import shutil
import sys

out = Path("release-assets")
out.mkdir()
manifest = {}
for arg in sys.argv[1:]:
    folder = Path(arg)
    listed = {}
    for line in (folder / "SHA256SUMS").read_text().splitlines():
        digest, name = line.split()
        listed[name] = digest
    expected = {p.name for p in folder.iterdir() if p.suffix in {".bin", ".hex", ".elf", ".uf2"}}
    required = {".bin", ".hex", ".elf"} if folder.name == "first-flash" else {".bin", ".hex", ".elf", ".uf2"}
    if set(listed) != expected or {Path(f).suffix for f in expected} != required:
        raise ValueError(f"incomplete manifest: {folder}")
    for name in sorted(expected):
        src = folder / name
        digest = hashlib.sha256(src.read_bytes()).hexdigest()
        if digest != listed[name] or name in manifest:
            raise ValueError(f"corrupt or duplicate release asset: {name}")
        shutil.copyfile(src, out / name)
        manifest[name] = digest
(out / "SHA256SUMS").write_text("".join(f"{manifest[f]}  {f}\n" for f in sorted(manifest)))
