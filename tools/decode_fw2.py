"""The FW2 package format of the CronusMAX PLUS: decode a package into a flash image, encode an image.

usage: decode_fw2.py PACKAGE IMAGE

Every record is a header word and 256 bytes. The low 12 bits of the header are the page number, the high 4 bits a key.
Pages with a key hold 16-bit words with the high byte first, XORed with the 74 bytes of the boot loader's own USB
descriptors, read with a step that depends on the key. Pages without a key (from 0x10000 on) are plain.
"""
import sys
from pathlib import Path

RECORD, KEYED = 258, 256             # bytes in a record; the first 256 records have a key
MASK = bytes.fromhex("12011001000000400825018020010000000109022200010100c03209040000010300000009211101000122160007058103400040069cff091ca1887508150026ff00960201092d9102c0")


def crypt(data, key):
    """The mask is its own inverse; it runs on over the pages."""
    out, index = bytearray(), key - 1
    for i, value in enumerate(data):
        out.append(value ^ MASK[index])
        index += key if i % 2 == 0 else key - 1
        if index >= len(MASK):
            index -= len(MASK) - 1
    return out


def swap(data):
    out = bytearray(data)
    out[::2], out[1::2] = data[1::2], data[::2]
    return bytes(out)


def split(package):
    """Returns the key and {page: 256 plain bytes}."""
    if not package or len(package) % RECORD:
        raise ValueError("the length is not a multiple of 258")
    records = [package[i:i + RECORD] for i in range(0, len(package), RECORD)]
    marker = records[0][1]
    if len(records) < KEYED or not marker >> 4 or marker & 15:
        raise ValueError("not an FW2 package")
    pages = {}
    for i, r in enumerate(records):
        page = int.from_bytes(r[:2], "little") & 0xfff
        if (i < KEYED and (r[0], r[1]) != (i, marker)) or (i >= KEYED and (r[1] != 1 or page in pages)):
            raise ValueError(f"unexpected header in record {i}")
        pages[page] = r[2:]
    plain = swap(crypt(b"".join(r[2:] for r in records[:KEYED]), marker >> 4))
    pages |= {i: plain[i * 256:i * 256 + 256] for i in range(KEYED)}
    return marker >> 4, pages


def decode(package):
    key, pages = split(package)
    image = bytearray(b"\xff" * (max(pages) + 1) * 256)
    for page, data in pages.items():
        image[page * 256:page * 256 + 256] = data
    return key, bytes(image)


def encode(image, key, skip=()):
    """skip: pages that are left out, the device keeps what it has there."""
    body = crypt(swap(image[:KEYED * 256]), key)
    out = b"".join(bytes((i, key << 4)) + body[i * 256:i * 256 + 256] for i in range(KEYED))
    return out + b"".join(bytes((p & 255, p >> 8)) + image[p * 256:p * 256 + 256] for p in range(KEYED, len(image) // 256) if p not in skip)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    Path(sys.argv[2]).write_bytes(decode(Path(sys.argv[1]).read_bytes())[1])
