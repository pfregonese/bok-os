"""Runs tools/bok.py against the simulator through a pretend serial port: make test"""
import os
import random
import subprocess
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import bok  # noqa: E402

SIM = os.path.join(HERE, "../../build/sim")
checks = failed = 0


def check(ok, what):
    global checks, failed
    checks += 1
    if not ok:
        failed += 1
        print("FAILED", what)


def refused(what, action, *words):
    try:
        action()
    except bok.Problem as e:
        check(all(w in str(e) for w in words), f"{what}: said {e!r}")
    else:
        check(False, f"{what}: should have been refused")


def start(script):
    sim = subprocess.Popen([SIM, tempfile.mkdtemp()], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    sim.stdin.write(script + "serve 50\n")
    sim.stdin.close()
    return sim, sim.stdout.readline().strip()


sim, port = start("")
try:
    link = bok.Link(port)
    check(any(l.startswith("version ") for l in link.ask("info")), "info")
    check("dir\tmusic" in link.ask("ls"), "ls")
    for size in (0, 1, 63, 64, 65, 4095, 4096, 4097, 300000):
        data = random.Random(size).randbytes(size)
        bok.put(link, "music/a file.bin", data)
        check(bok.get(link, "music/a file.bin") == data, f"round trip of {size} bytes")
    check(link.ask("ls /music/") == ["300000\ta file.bin"], "no leftovers after copying")

    # A damaged copy must leave the old file alone.
    link.send("put 5 00000000 music/a file.bin")
    check(link.line() == "READY", "ready")
    link.write(b"hello")
    check(link.read(1) == b"." and link.line().startswith("ERR arrived damaged"), "damage noticed")
    check(zlib.crc32(bok.get(link, "music/a file.bin")) == zlib.crc32(data), "old file kept")
    # So must one that stops half way.
    link.send("put 9000 12345678 music/a file.bin")
    link.line()
    link.write(b"x" * 100)
    check(link.line(timeout=8).startswith("ERR the transfer stopped"), "stall noticed")
    check(link.ask("ls music") == ["300000\ta file.bin"], "still no leftovers")

    link.ask("mv music/a file.bin > music/b.bin")
    check(link.ask("ls music") == ["300000\tb.bin"], "rename")
    refused("delete a full folder", lambda: link.ask("rm music"), "can't delete")
    link.ask("rm music/b.bin")
    link.ask("mkdir new folder")
    link.ask("rm new folder")
    refused("missing file", lambda: bok.get(link, "nope"), "no such file")
    refused("unknown command", lambda: link.ask("fly"), "unknown")
    refused("write into a missing folder", lambda: bok.put(link, "no/where", b"x"), "can't write")
    refused("bad time", lambda: link.ask("time 2027-13-01 00:00:00"), "couldn't")
    refused("bad size", lambda: link.ask("put 99999999999 0 x"), "use: put")
    link.write(b"a" * 1000 + b"\n")
    check(link.line() == "ERR that line is too long", "long line")
    check(link.ask("time")[0].startswith("2027-"), "time")

    link.send("screen")
    link.line()
    before = link.read(1024)
    link.line()
    link.ask("press ok")
    link.ask("info")
    link.send("screen")
    link.line()
    check(link.read(1024) != before, "a remote press changes the screen")
    link.line()
    check(bok.png(before)[:4] == b"\x89PNG", "picture")
    link.close()
finally:
    sim.kill()

sim, port = start("set lock 2\nlock\n")
try:
    link = bok.Link(port)
    check("locked" in link.ask("info"), "says it's locked")
    for command in ("ls", "get readme.txt", "put 1 0 x", "rm readme.txt", "mkdir x", "mv a > b", "screen",
                    "press ok", "hold up", "log", "time", "restart", "update"):
        refused(f"locked: {command}", lambda: link.ask(command), "locked")
    link.close()
finally:
    sim.kill()

print(f"{checks} USB checks, {failed} failed")
sys.exit(failed != 0)
