"""Build a tiny uncompressed newc archive without root privileges or cpio."""
import itertools
from pathlib import Path
import stat
import sys

image = bytearray()
numbers = itertools.count(1)


def append(data):
    image.extend(data)
    image.extend(bytes(-len(image) % 4))


def entry(name, mode, body=b"", major=0, minor=0):
    label = name.encode("ascii") + b"\0"
    fields = (next(numbers), mode, 0, 0, 1, 0, len(body), 0, 0, major, minor, len(label), 0)
    header = "070701" + "".join(f"{n:08x}" for n in fields)
    append(header.encode("ascii") + label)
    append(body)


def save(name):
    entry("TRAILER!!!", 0)
    Path(name).write_bytes(image)
