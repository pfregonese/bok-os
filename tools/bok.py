#!/usr/bin/env python3
"""Talk to a Flipper running Bok OS over its USB cable. macOS and Linux, nothing to install.

  bok.py info                     version, battery, hen
  bok.py log                      what it has been doing
  bok.py card                     facts about the SD card
  bok.py power                    charger and battery registers
  bok.py ls [FOLDER]              files on the SD card
  bok.py get FILE [LOCAL]         copy a file to this computer
  bok.py put LOCAL [FILE]         copy a file to the SD card
  bok.py rm PATH | mkdir PATH | mv FROM TO
  bok.py time                     set its clock from this computer's
  bok.py screen [PICTURE.png]     save what its screen shows
  bok.py press BUTTON... | hold BUTTON      up down left right ok back
  bok.py restart
  bok.py flash [FIRMWARE.bin]     install firmware without touching the buttons (needs dfu-util)

It finds the Flipper by itself; use --port to choose one.
"""
import glob
import os
import select
import shutil
import struct
import subprocess
import sys
import termios
import time
import tty
import zlib

FLASH_LIMIT = 512 * 1024


class Problem(Exception):
    pass


class Link:
    def __init__(self, port):
        try:
            self.fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        except OSError as e:
            raise Problem(f"can't open {port}: {e.strerror}. Is another program using it?")
        tty.setraw(self.fd)
        termios.tcflush(self.fd, termios.TCIOFLUSH)
        self.buffer = b""

    def close(self):
        os.close(self.fd)

    def write(self, data):
        view = memoryview(data)
        while view:
            if not select.select([], [self.fd], [], 5)[1]:
                raise Problem("the Flipper stopped taking data")
            try:
                view = view[os.write(self.fd, view[:2048]):]
            except BlockingIOError:
                pass

    def _more(self, timeout):
        if not select.select([self.fd], [], [], timeout)[0]:
            raise Problem("no answer from the Flipper")
        try:
            got = os.read(self.fd, 65536)
        except BlockingIOError:
            return
        except OSError:
            got = b""
        if not got:
            raise Problem("the Flipper was disconnected")
        self.buffer += got

    def read(self, n, timeout=5):
        while len(self.buffer) < n:
            self._more(timeout)
        out, self.buffer = self.buffer[:n], self.buffer[n:]
        return out

    def line(self, timeout=10):  # it can't answer during the startup animation
        while b"\n" not in self.buffer:
            self._more(timeout)
        out, self.buffer = self.buffer.split(b"\n", 1)
        return out.rstrip(b"\r").decode("cp437")

    def send(self, command):
        try:
            data = command.encode("cp437")
        except UnicodeEncodeError:
            raise Problem("that name has characters the Flipper's card reader can't spell")
        if any(c < 32 for c in data) or len(data) > 220:
            raise Problem("that name is too long or has control characters in it")
        self.write(data + b"\n")

    def ask(self, command, timeout=5):
        """Returns the lines before OK."""
        self.send(command)
        lines = []
        while True:
            l = self.line(timeout)
            if l.startswith("ERR "):
                raise Problem(l[4:])
            if l == "OK" or l.startswith("OK "):
                return lines
            lines.append(l)


def meter(name, did, total):
    if sys.stderr.isatty():
        end = "\n" if did >= total else ""
        sys.stderr.write(f"\r{name}  {did // 1024} of {total // 1024} KB{end}")


def get(link, path):
    link.send(f"get {path}")
    head = link.line()
    if not head.startswith("OK "):
        raise Problem(head.removeprefix("ERR "))
    size, data = int(head[3:]), bytearray()
    while len(data) < size:
        data += link.read(min(16384, size - len(data)))
        meter(path, len(data), size)
    if link.line() != f"CRC {zlib.crc32(data):08X}":
        raise Problem("it arrived damaged; try again")
    return bytes(data)


def put(link, path, data):
    link.send(f"put {len(data)} {zlib.crc32(data):08x} {path}")
    head = link.line()
    if head != "READY":
        raise Problem(head.removeprefix("ERR "))
    for at in range(0, len(data), 4096):
        link.write(data[at:at + 4096])
        answer = link.read(1, timeout=15)  # cards pause now and then
        if answer != b".":
            raise Problem("the copy stopped: " + (answer.decode() + link.line()).removeprefix("ERR "))
        meter(path, min(at + 4096, len(data)), len(data))
    answer = link.line(timeout=15)
    if answer != "OK":
        raise Problem(answer.removeprefix("ERR "))


def png(frame, scale=4):
    """The LCD's memory is 8 rows of 128 columns, each byte a strip of 8 pixels downwards."""
    rows = b""
    for y in range(64):
        row = b"".join((b"\x14\x0a\x00" if frame[y // 8 * 128 + x] >> (y % 8) & 1 else b"\xff\x8c\x14") * scale
                       for x in range(128))
        rows += (b"\0" + row) * scale

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    size = struct.pack(">IIBBBBB", 128 * scale, 64 * scale, 8, 2, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", size) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")


def in_update_mode():
    found = subprocess.run(["dfu-util", "-l"], capture_output=True, text=True).stdout
    return "0483:df11" in found


def flash(link, path):
    with open(path, "rb") as f:
        image = f.read()
    stack, entry = struct.unpack("<II", image[:8]) if len(image) > 1024 else (0, 0)
    if not (0x20000000 < stack <= 0x20030000 and 0x08000000 < entry < 0x08000000 + len(image)) or len(image) > FLASH_LIMIT:
        raise Problem(f"{path} doesn't look like Bok OS firmware")
    if not shutil.which("dfu-util"):
        raise Problem("dfu-util is missing (brew install dfu-util)")
    if link:
        link.ask("update")
        link.close()
    print("Waiting for update mode...")
    for _ in range(40):
        if in_update_mode():
            break
        time.sleep(0.5)
    else:
        raise Problem("the Flipper didn't appear in update mode")
    subprocess.run(["dfu-util", "-a", "0", "-s", "0x08000000:leave", "-D", path])
    # dfu-util reports an error when the device restarts itself, so look at the result instead.
    for _ in range(40):
        time.sleep(0.5)
        if find_ports():
            print("Installed. It's back.")
            return
    raise Problem("it was written, but hasn't come back. Unplug it, hold Back for 30 seconds, and plug it in")


def find_ports():
    return sorted(glob.glob("/dev/cu.usbmodembok_*") or glob.glob("/dev/serial/by-id/*Bok_OS*"))


def find_port():
    ports = find_ports()
    if not ports:
        raise Problem("no Flipper running Bok OS found. Is it plugged in and switched on?")
    if len(ports) > 1:
        raise Problem("more than one found; pick with --port: " + ", ".join(ports))
    return ports[0]


def main(args):
    port = None
    if args[:1] == ["--port"] and len(args) > 2:
        port, args = args[1], args[2:]
    if not args or args[0] in ("-h", "--help", "help"):
        print(__doc__.strip())
        return
    what, rest = args[0], args[1:]
    needed = {"get": (1, 2), "put": (1, 2), "rm": (1, 1), "mkdir": (1, 1), "mv": (2, 2), "press": (1, 99),
              "hold": (1, 1), "ls": (0, 1), "screen": (0, 1), "flash": (0, 1),
              "info": (0, 0), "card": (0, 0), "power": (0, 0), "log": (0, 0), "time": (0, 0), "restart": (0, 0)}
    if what not in needed or not needed[what][0] <= len(rest) <= needed[what][1]:
        raise Problem("see: bok.py --help")
    if what == "flash":
        already = not port and shutil.which("dfu-util") and not find_ports() and in_update_mode()
        here = os.path.dirname(os.path.abspath(__file__))
        flash(None if already else Link(port or find_port()),
              rest[0] if rest else os.path.join(here, "..", "build", "bokos.bin"))
        return
    link = Link(port or find_port())
    if what == "get":
        local = rest[1] if len(rest) > 1 else os.path.basename(rest[0].rstrip("/"))
        if os.path.isdir(local):
            local = os.path.join(local, os.path.basename(rest[0]))
        if len(rest) == 1 and os.path.exists(local):
            raise Problem(f"{local} already exists here; say where to put it")
        data = get(link, rest[0])
        with open(local, "wb") as f:
            f.write(data)
        print(f"Saved {local}, {len(data)} bytes")
    elif what == "put":
        with open(rest[0], "rb") as f:
            data = f.read()
        name = os.path.basename(rest[0])
        path = rest[1] if len(rest) > 1 else name
        put(link, path + name if path.endswith("/") else path, data)
        print(f"Copied {len(data)} bytes")
    elif what == "screen":
        link.send("screen")
        head = link.line()
        if head != "OK 1024":
            raise Problem(head.removeprefix("ERR "))
        local = rest[0] if rest else "screen.png"
        with open(local, "wb") as f:
            f.write(png(link.read(1024)))
        print(f"Saved {local}")
    elif what == "press":
        for button in rest:
            link.ask(f"press {button}")
            time.sleep(0.35)
    elif what == "mv":
        link.ask(f"mv {rest[0]} > {rest[1]}")
    elif what == "time":
        print("\n".join(link.ask(time.strftime("time %Y-%m-%d %H:%M:%S"))))
    else:
        for l in link.ask(" ".join([what] + rest)):
            print(l)


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except Problem as e:
        sys.exit(f"bok: {e}")
    except FileNotFoundError as e:
        sys.exit(f"bok: no such file: {e.filename}")
    except KeyboardInterrupt:
        sys.exit(130)
