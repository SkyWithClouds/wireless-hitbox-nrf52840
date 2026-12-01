"""Check every UF2 header and payload against the linked flash image."""
from pathlib import Path
from struct import unpack_from
import sys

base, limit, family = map(lambda s: int(s, 0), sys.argv[2:])
raw = Path(sys.argv[1] + ".bin").read_bytes()
uf2 = Path(sys.argv[1] + ".uf2").read_bytes()
blocks = (len(raw) + 255) // 256
assert len(uf2) == blocks * 512 and base + 256 * blocks <= limit
sp, reset = unpack_from("<II", raw)
assert sp & 7 == 0 and 0x20000000 < sp <= 0x20040000
assert reset & 1 and base <= reset - 1 < base + len(raw)
for i in range(blocks):
    off = i * 512
    assert unpack_from("<8I", uf2, off) == (0xa324655, 0x9e5d5157, 0x2000,
        base + i * 256, 256, i, blocks, family)
    assert uf2[off+32:off+288] == raw[i*256:i*256+256].ljust(256, b"\xff")
    assert unpack_from("<I", uf2, off+508)[0] == 0xab16f30
print(f"{blocks} UF2 blocks verified, vectors {sp:#x}, {reset:#x}")
