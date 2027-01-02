import os
import random
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from check_backup import SIZE, problem_with  # noqa: E402

good = bytearray(random.Random(1).randbytes(SIZE))
good[:8] = struct.pack("<II", 0x20030000, 0x08001235)


def changed(at, data):
    b = bytearray(good)
    b[at:at + len(data)] = data
    return bytes(b)


assert problem_with(bytes(good)) is None
bad = {"short": bytes(good[:-4096]), "empty file": b"", "erased chip": b"\xff" * SIZE,
       "zeros": b"\0" * SIZE, "odd stack": changed(0, struct.pack("<I", 0x08000000)),
       "start outside": changed(4, struct.pack("<I", 0x08100001)),
       "erased start": changed(0x1234, b"\xff" * 16),
       "mostly erased": bytes(good[:20000]) + b"\xff" * (SIZE - 20000)}
for name, image in bad.items():
    assert problem_with(image), name
print(f"{len(bad) + 1} backup checks, 0 failed")
