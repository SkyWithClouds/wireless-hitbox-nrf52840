from pathlib import Path
from struct import unpack_from
import sys

base, app_limit, config_a, config_b, family = (int(value, 0) for value in sys.argv[1:6])
uf2_path = Path(sys.argv[6])
data = uf2_path.read_bytes()
if len(data) % 512:
    raise SystemExit("UF2 length is not a multiple of 512 bytes")
count = len(data) // 512
addresses = set()
for number in range(count):
    offset = number * 512
    header = unpack_from("<8I", data, offset)
    if header != (0x0A324655, 0x9E5D5157, 0x2000, header[3], 256, number, count, family):
        raise SystemExit(f"invalid UF2 block header {number}")
    address = header[3]
    if address in addresses or address % 256:
        raise SystemExit(f"duplicate or unaligned target address {address:#x}")
    if not (base <= address < app_limit or config_a <= address < config_a + 4096 or
            config_b <= address < config_b + 4096):
        raise SystemExit(f"UF2 block escapes authorized ranges at {address:#x}")
    if unpack_from("<I", data, offset + 508)[0] != 0x0AB16F30:
        raise SystemExit(f"invalid UF2 end magic in block {number}")
    addresses.add(address)
if any(config_a <= address < config_a + 4096 or config_b <= address < config_b + 4096
       for address in addresses):
    raise SystemExit("ordinary firmware UF2 must preserve board configuration and pairing pages")
if not addresses or min(addresses) != base or max(addresses) + 256 > app_limit:
    raise SystemExit("application UF2 bounds do not match the universal linker region")
print(f"{count} ordinary universal TX UF2 blocks verified without config-page overlap")
