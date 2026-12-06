#!/usr/bin/env python3
import argparse
import os
import struct
import sys
import zlib

MAGIC = b"BXI1"
HEADER = struct.Struct("<4sIII")
ENTRY = struct.Struct("<IBBHII32s")
FILE, DIR = 1, 2
NAME_MAX = 27
NO_PARENT = 0xFFFFFFFF
MAX_ENTRIES = 1024


class Node:
    def __init__(self, kind):
        self.kind = kind
        self.children = {}
        self.data = b""


def fail(message):
    sys.exit(f"mkimage: {message}")


def check_name(name):
    raw = name.encode("utf-8")
    if not raw or len(raw) > NAME_MAX:
        fail(f"name '{name}' must be 1 to {NAME_MAX} bytes")
    if name in (".", "..") or "/" in name or "\0" in name or name.startswith(".wh."):
        fail(f"invalid name '{name}'")
    return raw


def split_path(path):
    parts = [p for p in path.split("/") if p not in ("", ".")]
    if ".." in parts:
        fail(f"'..' is not allowed in '{path}'")
    for part in parts:
        check_name(part)
    return parts


def ensure_dir(root, parts):
    node = root
    for part in parts:
        child = node.children.get(part)
        if child is None:
            child = Node(DIR)
            node.children[part] = child
        elif child.kind != DIR:
            fail(f"'{part}' is a file, not a directory")
        node = child
    return node


def add_file(root, parts, data):
    if not parts:
        fail("empty file path")
    parent = ensure_dir(root, parts[:-1])
    existing = parent.children.get(parts[-1])
    if existing is not None and existing.kind == DIR:
        fail(f"'{'/'.join(parts)}' is a directory")
    node = Node(FILE)
    node.data = data
    parent.children[parts[-1]] = node


def collect_dir(root, base):
    if not os.path.isdir(base):
        fail(f"directory '{base}' does not exist")
    for dirpath, dirnames, filenames in os.walk(base):
        dirnames[:] = sorted(d for d in dirnames if not d.startswith("."))
        rel = os.path.relpath(dirpath, base)
        parts = [] if rel == "." else rel.split(os.sep)
        if parts:
            ensure_dir(root, parts)
        for fname in sorted(f for f in filenames if not f.startswith(".")):
            with open(os.path.join(dirpath, fname), "rb") as handle:
                add_file(root, parts + [fname], handle.read())


def build(root):
    entries = []

    def walk(name, node, parent):
        index = len(entries)
        entries.append((parent, name, node))
        for child_name in sorted(node.children):
            walk(child_name, node.children[child_name], index)

    walk("", root, NO_PARENT)
    count = len(entries)
    if count > MAX_ENTRIES:
        fail(f"too many entries ({count}, max {MAX_ENTRIES})")

    table_end = HEADER.size + ENTRY.size * count
    pos = table_end
    placed = []
    for parent, name, node in entries:
        if node.kind == DIR:
            placed.append((parent, name, node, 0, 0))
        elif not node.data:
            placed.append((parent, name, node, table_end, 0))
        else:
            pos = (pos + 15) & ~15
            placed.append((parent, name, node, pos, len(node.data)))
            pos += len(node.data)

    body = bytearray(pos - HEADER.size)
    for i, (parent, name, node, offset, size) in enumerate(placed):
        raw = name.encode("utf-8")
        packed = ENTRY.pack(parent, node.kind, len(raw), 0, offset, size, raw)
        body[i * ENTRY.size:(i + 1) * ENTRY.size] = packed
        if size:
            start = offset - HEADER.size
            body[start:start + size] = node.data

    crc = zlib.crc32(bytes(body)) & 0xFFFFFFFF
    return HEADER.pack(MAGIC, count, pos, crc) + bytes(body), count


def main():
    parser = argparse.ArgumentParser(description="Pack a directory into a boxos BXI1 image.")
    parser.add_argument("--dir", action="append", default=[])
    parser.add_argument("--add", action="append", default=[], metavar="DEST=SRC")
    parser.add_argument("--mkdir", action="append", default=[])
    parser.add_argument("-o", "--output", required=True)
    args = parser.parse_args()

    root = Node(DIR)
    for base in args.dir:
        collect_dir(root, base)
    for path in args.mkdir:
        ensure_dir(root, split_path(path))
    for item in args.add:
        if "=" not in item:
            fail(f"--add expects DEST=SRC, got '{item}'")
        dest, src = item.split("=", 1)
        with open(src, "rb") as handle:
            add_file(root, split_path(dest), handle.read())

    blob, count = build(root)
    os.makedirs(os.path.dirname(os.path.abspath(args.output)), exist_ok=True)
    with open(args.output, "wb") as handle:
        handle.write(blob)
    print(f"mkimage: {args.output}: {count} entries, {len(blob)} bytes")


if __name__ == "__main__":
    main()
