#!/usr/bin/env python3
"""Fill in the cartridge header (boot logo, title, checksum) so the ROM runs on hardware."""
import sys
LOGO = bytes.fromhex(
    "24FFAE51699AA2213D84820A84E409AD11248B98C0817F21A352BE199309CE2010464A4AF82731EC58C7E83382E3CEBF"
    "85F4DF94CE4B09C194568AC01372A7FC9F844D73A3CA9A615897A327FC039876231DC7610304AE56BF38840040A70EFD"
    "FF52FE036F9530F197FBC08560D68025A963BE03014E38E2F9A234FFBB3E0344780090CB88113A9465C07C6387F03CAF"
    "D625E48B380AAC7221D4F807")
def crc16(d):
    c = 0xFFFF
    for b in d:
        c ^= b
        for _ in range(8): c = c >> 1 ^ 0xA001 if c & 1 else c >> 1
    return c
assert len(LOGO) == 156 and crc16(LOGO) == 0xCF56, "bad logo data"
r = bytearray(open(sys.argv[1], "rb").read())
r[4:0xA0] = LOGO
r[0xA0:0xB2] = b"WITCHHAT".ljust(12, b"\0") + b"AWHE" + b"00"
r[0xB2] = 0x96
r[0xBD] = -(sum(r[0xA0:0xBD]) + 0x19) & 0xFF
r.extend(b"\0" * (-len(r) % 4))
open(sys.argv[1], "wb").write(r)
