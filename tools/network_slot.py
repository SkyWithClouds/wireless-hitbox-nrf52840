"""Encode a custom paired-network slot for offline inspection or SWD provisioning."""
import argparse
import struct
import zlib

def number(s):
    return int(s, 0)

def slot_record(base, prefix, channels, generation):
    if base in (0, 0xffffffff, 0x37504248, 0x42485832) or not 0 < base < 2**32:
        raise ValueError("choose a distinct 32-bit network ID")
    if len(set(channels)) != 3 or not all(0 <= c <= 80 for c in channels):
        raise ValueError("three distinct channel offsets in 0..80 required")
    body = struct.pack("<III4B", 0x314e4248, generation, base, prefix, *channels)
    return body + struct.pack("<I", zlib.crc32(body))

def ihex(address, kind, data):
    row = struct.pack(">BHB", len(data), address, kind) + data
    return ":" + (row + bytes([(-sum(row)) & 255])).hex().upper()

if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--base", type=number, required=True)
    p.add_argument("--prefix", type=number, required=True)
    p.add_argument("--channels", type=number, nargs=3, required=True)
    p.add_argument("--generation", type=number, required=True)
    p.add_argument("--slot", choices=("a","b"), required=True)
    a = p.parse_args()
    data = slot_record(a.base,a.prefix,a.channels,a.generation)
    print(ihex(0,4,b"\x00\x0e"))
    print(ihex(0xb000 if a.slot=="a" else 0xc000,0,data))
    print(ihex(0,1,b""))
