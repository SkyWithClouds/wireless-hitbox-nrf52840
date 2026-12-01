"""Package a linked raw image in addressed, family-tagged UF2 blocks."""
import argparse
from pathlib import Path
import struct

def number(value):
    return int(value, 0)

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("binary", type=Path)
    parser.add_argument("origin", type=number)
    parser.add_argument("family", type=number)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    data = args.binary.read_bytes()
    count = (len(data) + 255) // 256
    sp, reset = struct.unpack_from("<II", data)
    if sp >> 24 != 0x20 or not reset & 1 or not args.origin <= reset-1 < args.origin+len(data):
        parser.error("vector table disagrees with application address")
    image = bytearray()
    for i in range(count):
        pos = 256 * i
        image += struct.pack("<8I", 0x0A324655, 0x9E5D5157, 0x2000,
                             args.origin + pos, 256, i, count, args.family)
        image += data[pos:pos+256].ljust(256, b"\xff") + bytes(220)
        image += struct.pack("<I", 0x0AB16F30)
    args.output.write_bytes(image)

if __name__ == "__main__":
    main()
