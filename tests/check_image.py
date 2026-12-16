"""Check the actual linked descriptors and UF2 against the flat BIN."""
import struct
import subprocess
from pathlib import Path

base = Path("build/pico_midi6")
binary = base.with_suffix(".bin").read_bytes()
uf2 = base.with_suffix(".uf2").read_bytes()
flash = 0x10000000
payload = bytearray()
assert len(uf2) % 512 == 0
for offset in range(0, len(uf2), 512):
    a, b, flags, addr, size, index, total, family = struct.unpack_from("<8I", uf2, offset)
    assert (a, b) == (0x0A324655, 0x9E5D5157)
    assert flags & 0x2000 and family == 0xE48BFF56
    assert addr == flash + len(payload) and 0 < size <= 476
    assert index == offset // 512 and total == len(uf2) // 512
    assert struct.unpack_from("<I", uf2, offset+508)[0] == 0x0AB16F30
    payload.extend(uf2[offset+32:offset+32+size])
assert payload[:len(binary)] == binary and not any(payload[len(binary):])

symbols = subprocess.check_output(["arm-none-eabi-nm", "-S", base.with_suffix(".elf")],
                                  text=True).splitlines()


def descriptor(name):
    (line,) = [s for s in symbols if s.endswith(" r " + name)]
    addr, size = (int(v, 16) for v in line.split()[:2])
    return binary[addr-flash:addr-flash+size]


device = descriptor("device")
assert device == bytes.fromhex("12 01 00 02 ef 02 01 40 fe ca 66 40 10 01 01 02 00 01")
cfg = descriptor("config")
assert len(cfg) == int.from_bytes(cfg[2:4], "little") == 435
assert cfg[4:9] == bytes([12, 1, 0, 128, 50])
pos = 9
for p in range(6):
    ac, ms, label = 2*p, 2*p+1, 3+p
    for expected in (
        [8, 11, ac, 2, 1, 1, 0, label],
        [9, 4, ac, 0, 0, 1, 1, 0, label],
        [9, 36, 1, 0, 1, 9, 0, 1, ms],
        [9, 4, ms, 0, 1, 1, 3, 0, label],
        [7, 36, 1, 0, 1, 36, 0],
        [6, 36, 2, 1, 1, label],
        [9, 36, 3, 2, 2, 1, 1, 1, label],
        [9, 5, p+1, 2, 64, 0, 0, 0, 0],
        [5, 37, 1, 1, 1],
    ):
        assert cfg[pos:pos+len(expected)] == bytes(expected), (p, pos)
        pos += len(expected)
assert pos == len(cfg)
print(f"PASS: {len(binary)} BIN bytes in UF2, 6 IADs, 12 interfaces, 6 OUT-only EPs")
