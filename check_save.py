#!/usr/bin/env python3
import struct
from pathlib import Path

save = Path.home() / "Games/MidtownMadness/remix/players/player0.sav.backup"
data = save.read_bytes()

print(f"Save file size: {len(data)} bytes (0x{len(data):X})")
print(f"Expected mmPlayerData size: 0x2178 bytes")
print()

# Try to find the structure boundaries
print("First 200 bytes:")
for i in range(0, min(200, len(data)), 16):
    hex_str = ' '.join(f'{b:02x}' for b in data[i:i+16])
    ascii_str = ''.join(chr(b) if 32 <= b < 127 else '.' for b in data[i:i+16])
    print(f"{i:08x}  {hex_str:<48}  {ascii_str}")

