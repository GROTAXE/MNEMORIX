#!/usr/bin/env python3
"""MMX CONNECT client for user-activated MNEMORIX Directory mode (USB CDC)."""
import argparse
import os
from pathlib import Path
import sys
import zlib


def packet(data):
    return b"MNX1\t%08x\t" % zlib.crc32(data) + data + b"\n"


def field(value):
    data = os.fspath(value).encode("utf-8")
    if not data or any(c < 32 or c == 127 for c in data):
        raise ValueError("Invalid protocol field")
    return data


class Client:
    def __init__(self, port):
        self.port = port

    def request(self, *args):
        msg = packet(b"\t".join(field(a) for a in args))
        if len(msg) > 1072:
            raise ValueError("Command too long")
        if self.port.write(msg) != len(msg):
            raise OSError("Short write")
        for _ in range(12):
            line = self.port.readline(1100)
            if not line:
                raise TimeoutError("No reply. Start MMX CONNECT in Directory mode on the device.")
            if line.startswith(b"MNX1\t"):
                body = line[14:-1]
                if packet(body) != line:
                    raise OSError("Invalid reply checksum")
                if body == b"ERR":
                    raise OSError("Command rejected. Check name, permissions, free space and existing files.")
                return body
        raise OSError("Unexpected USB responses")

    def ok(self, *args):
        if self.request(*args) != b"OK":
            raise OSError("Unexpected reply")

    def listing(self, path=None):
        self.ok("LIST", *([path] if path else []))
        while True:
            result = self.request("NEXT")
            if result == b"END":
                return
            if result.startswith((b"D\t", b"F\t")):
                yield result.decode("utf-8")
            elif result != b"OK":
                raise OSError("Invalid entry")

    def put(self, source, target):
        size = os.stat(source).st_size
        if size > 0x7fffffff or not Path(source).is_file():
            raise ValueError("Expected a regular file under 2 GiB")
        crc = sent = 0
        with open(source, "rb") as f:
            self.ok("PUT", target)
            while True:
                block = f.read(512)
                if not block:
                    break
                self.ok("DATA", block.hex())
                sent += len(block)
                crc = zlib.crc32(block, crc)
            if sent != size:
                raise OSError("Source changed during upload")
            self.ok("COMMIT", "%08x" % sent, "%08x" % crc)
        return sent, crc

    def get(self, source, target):
        # Create exclusively. Remove only an incomplete file created by this invocation.
        dest = Path(target)
        f = dest.open("xb")
        try:
            with f:
                self.ok("GET", source)
                size = crc = 0
                while True:
                    line = self.request("NEXT")
                    if line == b"END\t%08x\t%08x" % (size, crc):
                        return size, crc
                    if not line.startswith(b"DATA\t"):
                        raise OSError("Download length or checksum mismatch")
                    block = bytes.fromhex(line[5:].decode("ascii"))
                    f.write(block)
                    size += len(block)
                    crc = zlib.crc32(block, crc)
        except BaseException:
            dest.unlink()
            raise


def main():
    parser = argparse.ArgumentParser(description=__doc__, epilog="All remote names are relative to /MNEMORIX/. Existing files are never replaced.")
    parser.add_argument("--port", required=True, help="COM port or /dev/cu.usbmodem… or /dev/ttyACM…")
    commands = parser.add_subparsers(dest="action", required=True)
    commands.add_parser("ls").add_argument("remote", nargs="?")
    commands.add_parser("mkdir").add_argument("remote")
    for name in ("put", "get", "mv"):
        sub = commands.add_parser(name)
        sub.add_argument("source")
        sub.add_argument("target")
    remove = commands.add_parser("delete")
    remove.add_argument("remote")
    remove.add_argument("--confirm", action="store_true", required=True)
    commands.add_parser("eject")
    args = parser.parse_args()
    try:
        import serial
    except ImportError:
        parser.error("Install pyserial with python3 -m pip install pyserial==3.5")
    with serial.Serial(args.port, 115200, timeout=5, write_timeout=5) as port:
        client = Client(port)
        client.ok("RESET")
        try:
            if args.action == "ls":
                for entry in client.listing(args.remote):
                    print(entry)
            elif args.action in ("put", "get"):
                size, crc = getattr(client, args.action)(args.source, args.target)
                print(f"{size} bytes, CRC32 {crc:08x}")
            elif args.action == "mv":
                client.ok("MOVE", args.source, args.target)
            elif args.action == "eject":
                client.ok("EJECT")
            else:
                client.ok(args.action.upper(), args.remote)
        except BaseException:
            try:
                client.ok("RESET")
            except OSError:
                pass
            raise


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as error:
        sys.exit(str(error))
