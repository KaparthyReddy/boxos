#!/usr/bin/env python3
import argparse
import os
import selectors
import shutil
import subprocess
import sys
import time


def decode(chunks):
    text = b"".join(chunks).decode("utf-8", "replace")
    return text.replace("\r\n", "\n").replace("\r", "")


def build_command(args):
    qemu = shutil.which(args.qemu)
    if qemu is None:
        sys.exit("qemu-system-i386 not found (brew install qemu / apt install qemu-system-x86)")
    return [
        qemu,
        "-drive", f"format=raw,file={args.image}",
        "-m", args.memory,
        "-serial", "stdio",
        "-display", "none",
        "-monitor", "none",
        "-no-reboot",
        "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04",
    ]


def main():
    parser = argparse.ArgumentParser(description="Boot a boxos image in QEMU and check its output.")
    parser.add_argument("--image", required=True)
    parser.add_argument("--qemu", default="qemu-system-i386")
    parser.add_argument("--memory", default="64M")
    parser.add_argument("--timeout", type=float, default=20.0)
    parser.add_argument("--expect", action="append", default=[])
    parser.add_argument("--reject", action="append", default=[])
    parser.add_argument("--exit-code", type=int, default=None)
    parser.add_argument("--input", default=None)
    parser.add_argument("--input-after", default="boxos> ")
    parser.add_argument("--show", action="store_true")
    args = parser.parse_args()

    pending = None
    if args.input:
        with open(args.input, "rb") as handle:
            pending = handle.read()

    proc = subprocess.Popen(
        build_command(args),
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
    )

    fd = proc.stdout.fileno()
    os.set_blocking(fd, False)
    selector = selectors.DefaultSelector()
    selector.register(fd, selectors.EVENT_READ)

    chunks = []
    reason = "timeout"
    deadline = time.monotonic() + args.timeout
    while time.monotonic() < deadline:
        for _key, _events in selector.select(timeout=0.1):
            try:
                data = os.read(fd, 65536)
            except BlockingIOError:
                data = b""
            if data:
                chunks.append(data)
        text = decode(chunks)
        if pending is not None and args.input_after in text:
            try:
                proc.stdin.write(pending)
                proc.stdin.flush()
            except BrokenPipeError:
                pass
            pending = None
        if args.reject and any(item in text for item in args.reject):
            reason = "rejected"
            break
        if args.exit_code is None and args.expect and all(item in text for item in args.expect):
            reason = "matched"
            break
        if proc.poll() is not None:
            while True:
                try:
                    data = os.read(fd, 65536)
                except BlockingIOError:
                    break
                if not data:
                    break
                chunks.append(data)
            reason = "exited"
            break

    if proc.poll() is None:
        proc.kill()
    proc.wait()
    text = decode(chunks)

    problems = []
    missing = [item for item in args.expect if item not in text]
    if missing:
        problems.append(f"missing expected output: {missing}")
    rejected = [item for item in args.reject if item in text]
    if rejected:
        problems.append(f"found rejected output: {rejected}")
    if pending is not None:
        problems.append(f"never saw the prompt '{args.input_after}', input was not sent")
    if args.exit_code is not None:
        if reason != "exited":
            problems.append(f"qemu did not exit by itself ({reason})")
        elif proc.returncode != args.exit_code:
            problems.append(f"qemu exit status {proc.returncode}, expected {args.exit_code}")

    if problems or args.show:
        print(text)
    if problems:
        for problem in problems:
            print(f"FAIL: {problem}")
        sys.exit(1)
    print(f"ok ({reason})")


if __name__ == "__main__":
    main()
