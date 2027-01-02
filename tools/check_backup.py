#!/usr/bin/env python3
"""Checks that a firmware backup is complete and could start a Flipper. Changes nothing."""
import hashlib
import struct
import sys

SIZE = 880640  # everything up to the protected Bluetooth area


def problem_with(image):
    """Returns what's wrong, or None."""
    if len(image) != SIZE:
        return f"it is {len(image)} bytes; a complete backup is {SIZE}"
    stack, entry = struct.unpack("<II", image[:8])
    if not 0x20000000 < stack <= 0x20040000 or stack % 4:
        return "it doesn't begin like firmware (bad stack address)"
    if not 0x08000000 < entry < 0x08000000 + SIZE or not entry & 1:
        return "it doesn't begin like firmware (bad start address)"
    start = (entry & ~1) - 0x08000000
    if image[start:start + 16] in (b"\xff" * 16, b"\0" * 16):
        return "the place it starts from is empty"
    if len(image.rstrip(b"\xff")) < 64 * 1024:
        return "it is almost empty"
    return None


def describe(image):
    if b"Bok OS" in image:
        return "Bok OS itself, not the original firmware"
    return "a firmware other than Bok OS, as it should be"


def main():
    if len(sys.argv) != 2:
        sys.exit("use: check_backup.py FILE")
    try:
        with open(sys.argv[1], "rb") as f:
            image = f.read()
    except FileNotFoundError:
        sys.exit(f"{sys.argv[1]} isn't there. Make one with: make backup")
    wrong = problem_with(image)
    if wrong:
        sys.exit(f"Don't rely on this backup: {wrong}.")
    print(f"Looks good: {describe(image)}.")
    print(f"sha256 {hashlib.sha256(image).hexdigest()}")


if __name__ == "__main__":
    main()
