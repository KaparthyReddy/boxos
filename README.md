# boxos

![ci](https://github.com/KaparthyReddy/boxos/actions/workflows/ci.yml/badge.svg)

A small x86 operating system, written from scratch, where **containers are a kernel primitive**. It boots from a hand-written boot sector under QEMU, runs user programs in ring 3, and gives each container its own root filesystem, process-id space and resource limits, all in a few thousand lines of C and assembly. It is the merge of two classic learning projects: an OS-from-scratch tutorial and Bocker, "Docker in a hundred lines".

```
boxos> run --name cpu --cpu 15 base hog
[kernel] cpu quota exceeded
[box 2] killed: cpu quota exceeded
```

## What is in it

| Layer | What it does |
| --- | --- |
| Boot | BIOS boot sector, second stage, memory map, A20, protected mode |
| CPU | GDT with ring 3 and a TSS, IDT, 48 interrupt stubs, remapped PIC, 100 Hz timer, PS/2 keyboard, serial console |
| Memory | bitmap frame allocator, paging with per-process address spaces, safe user-memory copies, kernel heap with corruption checks |
| Processes | ring-3 processes, `int 0x80` system calls, preemptive round-robin scheduler, fault isolation |
| Filesystems | validated image format with CRC, VFS, RAM filesystem with quota, read-only image layer, overlay with copy-up and whiteouts |
| Containers | mount and PID namespaces, memory, process, CPU and disk limits, logs, `exec`, `stop`, `commit`, `diff` |
| Shell | Bocker-style commands over the serial console or VGA |

## Quickstart

On macOS:

```bash
brew install qemu nasm i686-elf-gcc i686-elf-binutils
git clone https://github.com/KaparthyReddy/boxos.git
cd boxos
make test
make e2e
make run
```

On Debian or Ubuntu:

```bash
sudo apt-get install nasm qemu-system-x86 gcc-multilib binutils python3
make test
make e2e
make run
```

At the `boxos>` prompt type `help`. `halt` powers off, and Ctrl-A then X always quits QEMU. If a terminal gets stuck, run `make stop` from another one.

## A short tour

```
boxos> images
IMAGE          TYPE        FILES     BYTES
base           builtin        19      6190
tiny           builtin         2        16
boxos> run base echo hello from a container
hello from a container
[box 1] exit status 0
boxos> run -d --name burn base hog
box 2 started
boxos> procs burn
PID   HOSTPID  STATE     NAME
1     2        runnable  hog
boxos> stop burn
box 2 stopped
```

Every container sees its own filesystem. Write a file, save the container as an image, and start a new container from it:

```
boxos> run --name a base hello
hello from ring 3
[box 3] exit status 0
boxos> write a /home/note.txt hello box
wrote 10 bytes
boxos> diff a
C /home
A /home/note.txt
boxos> commit a mine
committed mine (20 files, 6200 bytes)
boxos> run --name b mine hello
hello from ring 3
[box 4] exit status 0
boxos> cat b /home/note.txt
hello box
```

Limits are enforced by the kernel and each one has a clear failure mode:

```
boxos> run --name mem --mem 48 base memhog
[box 5] exit status 2
boxos> run --pids 3 base forker
forker: spawned 2
[box 6] exit status 2
boxos> run --name cpu --cpu 15 base hog
[kernel] cpu quota exceeded
[box 7] killed: cpu quota exceeded
```

Ready-made sessions live in [`examples/`](examples/). Replay one and print the whole transcript:

```bash
python3 tools/qemu_test.py --image build/boxos.img --input examples/quickstart.txt --exit-code 1 --timeout 60 --show
```

The full command reference is in [docs/shell.md](docs/shell.md). Box ids and CPU tick counts vary from run to run.

## How containers work here

A container is a *stack*: a read-only image on the bottom, an empty writable layer on top, and an overlay that merges them. Writing to a file that lives in the image first copies it up. Deleting an image file drops a whiteout marker in the writable layer. The container's processes resolve every path through that overlay, so `..` cannot leave it and two containers cannot see each other's changes. Pids start at 1 inside each container. Limits are enforced where the resource is used: pages are charged when mapped, process count when a process starts, CPU on every timer tick, disk by the writable layer's quota. `commit` flattens the overlay into a new image. Details and trade-offs are in [docs/design-decisions.md](docs/design-decisions.md).

## Project layout

```
boot/        boot sector and second stage (NASM)
kernel/
  arch/      GDT, IDT, interrupts, PIC, timer, keyboard, serial, VGA
  mm/        frame allocator, paging, kernel heap
  proc/      processes, scheduler, system calls, user-mode entry
  fs/        VFS, ramfs, image format, overlay, built-in images
  box/       containers, image registry, limits
  shell/     the shell
  lib/       string, printf, crc32
  test/      in-kernel self-tests
user/        user programs (hello, hog, forker, writer, ...)
images/      contents of the built-in images
tools/       mkimage.py (image builder), qemu_test.py (test runner)
tests/e2e/   scripted shell sessions
examples/    session scripts
docs/        design notes and shell reference
```

## Testing

`make test` builds a kernel with the self-test runner enabled, boots it headless and runs 58 tests inside the kernel. QEMU's exit status reports the result. Besides the happy paths, the tests cause deliberate faults and check that they are contained: exceptions are caught and resumed, user programs that crash or make invalid system calls are killed or refused, corrupted images are rejected field by field, and quotas and limits trip where they should. Many tests also assert that free memory and heap use return to exactly their starting values. `make e2e` boots the normal kernel and drives the shell with scripted input over the serial port. CI runs both on every push.

## Limitations

- 32-bit x86 on one CPU, run under QEMU.
- Flat user binaries only (no ELF loader).
- Everything lives in RAM: images are built into the kernel and committed images do not survive power-off.
- No networking, no user or permission model, no network namespace.
- Small fixed limits: 32 processes, 16 containers, 8 committed images, 8 KB log per container.

The full list is in [docs/design-decisions.md](docs/design-decisions.md).

## License

MIT
