"""flash.py accepts the published packages and a complete own build, and refuses everything else. Nothing is sent.

Needs the package of tools/build.py in build/.
"""
import hashlib
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT), str(ROOT / "tools")]
import flash  # noqa: E402
from build import NAME, VERSION  # noqa: E402
from decode_fw2 import RECORD, decode, encode  # noqa: E402

text = f"{VERSION // 100}.{VERSION % 100:02}"
built = (ROOT / "build" / NAME).read_bytes()
key, image = decode(built)
SKIP = flash.LEFT_ALONE


def accepted(package, own_build=True, checksum=True):
    """checksum: True = made for this package, None = missing, bytes = made for that one"""
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp, "test.fw2")
        path.write_bytes(package)
        if checksum is not None:
            digest = hashlib.sha256(package if checksum is True else checksum).hexdigest()
            Path(tmp, "test.fw2.sha256").write_text(f"{digest}  test.fw2\n", encoding="ascii")
        try:
            return flash.load_package(path, own_build)[1].version
        except ValueError:
            return None


for name in (flash.PACKAGE_NAME, "original/CronusMAX_PLUS_1.24_FW2.download"):
    package = (ROOT / name).read_bytes()
    assert accepted(package, own_build=False, checksum=None), name
    assert accepted(package[:-RECORD], own_build=False) is None, f"{name}, cut off"
assert flash.load_package(ROOT / "build" / NAME, True)[1].version == text, "with the checksum of the build"
image = image[:-1] + bytes((image[-1] ^ 1,))                            # no published package, even right after a release
built = encode(image, key, skip=SKIP)
assert accepted(built, own_build=False) is None, "own build without --own-build"
assert accepted(built) == text
assert accepted(built, checksum=None) is None, "no checksum"
count = len(built) // RECORD
for n in range(1, count):                                                # every shorter package
    assert accepted(built[:-n * RECORD], checksum=built) is None, f"{n} records missing"
changed = bytearray(built)
changed[-2] ^= 1
assert accepted(bytes(changed), checksum=built) is None, "one bit changed"
# even with a matching checksum: pages missing, or outside the firmware area
added = range(SKIP.stop, len(image) // 256)
assert accepted(built[:-len(added) * RECORD]) is None, "all of the added code missing"
assert accepted(encode(image, key, skip=(*SKIP, added[2]))) is None, "a page in the middle missing"
assert accepted(encode(image, key)) is None, "covers the copy of the boot loader"
long = image + b"\xff" * (flash.SCRIPT_SLOTS - len(image))
assert accepted(encode(long, key, skip=SKIP)) == text, "up to the script slots"
assert accepted(encode(long + bytes(256), key, skip=SKIP)) is None, "reaches the script slots"
print(f"OK updater: published packages and own build {text} accepted, incomplete and changed ones refused")
