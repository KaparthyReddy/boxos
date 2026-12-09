# Design decisions

## Boot

- **Two stages.** The 512-byte boot sector uses the BIOS extended-read call (`INT 13h`, LBA addressing) to load an 8-sector second stage and the kernel. The kernel is read in 64-sector chunks, moving the destination segment, so the read never crosses a 64 KB boundary. A BIOS without LBA support stops with a message.
- **Stage 2 gathers facts and enters protected mode.** It stores the BIOS memory map (`E820`, up to 64 entries) and the boot drive in a boot-info block at `0x5000`, enables the A20 line through port `0x92`, loads a flat GDT and jumps to the kernel at `0x10000`. The kernel never calls the BIOS again.
- **Size is checked, not hoped for.** The Makefile fails if the kernel exceeds 448 KB or stage 2 exceeds 4 KB, and the linker script asserts that the image ends below `0x80000`, so it cannot reach the boot stack at `0x90000` or the BIOS area above it.

## CPU setup

- **Own GDT.** Six entries: null, ring-0 code and data, ring-3 code and data, and a TSS. The TSS exists only for `ss0`/`esp0`, the stack the CPU switches to on a ring 3 to ring 0 transition. The scheduler rewrites `esp0` on every context switch. The I/O permission bitmap offset points past the TSS limit, so ring-3 code cannot touch I/O ports.
- **One gate reachable from user mode.** The IDT has 256 entries: exceptions 0 to 31, hardware interrupts 32 to 47, and `0x80` with privilege level 3. Every other gate is ring 0 only.
- **Stubs from macros.** A NASM macro emits each stub and appends its address to a table, so the table and the stubs cannot drift apart. Stubs for vectors without a hardware error code push a zero, so every interrupt builds the same `TrapFrame` and one C function dispatches all of them.
- **Faults are policy, not accidents.** An exception from ring 3 kills the process and logs where it happened, and the system carries on. An unhandled exception in kernel mode prints a register dump and exits QEMU with a distinct status. Tests install a hook to catch and resume deliberate exceptions.
- **Interrupt controller.** The PIC is remapped away from the exception vectors. Spurious IRQs 7 and 15 are detected through the in-service register and need no end-of-interrupt. The timer runs at 100 Hz.

## Memory

- **Physical frames:** a bitmap over usable RAM between 1 MB and 1 GB, taken from the BIOS map. The first megabyte, where the kernel and its stacks live, is never handed out. Freeing an unaligned or already-free frame panics immediately.
- **Paging:** the kernel identity-maps all RAM with 4 KB pages and leaves page 0 unmapped, so a null dereference faults. Every address space copies the kernel's page-directory entries, so system calls need no address-space switch. User memory occupies 1 GB to 3 GB. The write-protect bit is set, so ring 0 also respects read-only pages.
- **User memory is accessed physically.** `vmm_copy_to` and `vmm_copy_from` validate the whole range, then walk the page tables and copy through the identity map. The kernel therefore never faults on a bad user pointer: it returns an error, and `badcall` tests exactly that.
- **Kernel heap:** a first-fit allocator over one block of contiguous frames reserved at boot (a quarter of free memory, capped at 32 MB). Blocks carry a header with a magic value and are split and coalesced. An invalid pointer or double free panics with a clear message, and `heap_check` walks every block and verifies the links. Tests assert that the heap returns to its starting state after each subsystem is exercised, which catches leaks directly.

## Processes and scheduling

- **Fixed table of 32 slots.** Slot 0 is the boot thread, which later becomes the shell and doubles as the idle thread. Every other process has its own page directory and an 8 KB kernel stack.
- **Context switch in assembly.** It saves the four callee-saved registers and swaps stack pointers. A new process's kernel stack is primed so that its first switch "returns" into a start routine that either `iret`s to ring 3 or calls a kernel entry function.
- **Preemption only where it is safe.** The timer forces a reschedule when it interrupts ring-3 code, or when the boot thread is idling in `hlt`. Other kernel code is never preempted, so the kernel needs no locks. The few places that must not be interrupted use `irq_save`/`irq_restore`.
- **Round robin over all slots,** including the boot thread, so the shell stays responsive while containers spin.
- **Exit and reaping.** An exiting process frees its address space immediately, becomes a zombie, and wakes its parent. The parent collects it with `wait`; orphans are reaped by the idle loop. A process killed from outside (`stop`, a CPU limit) goes through the same path.

## System calls

- **`int 0x80`:** number in `eax`, arguments in `ebx`, `ecx`, `edx`, `esi`, result in `eax`. The calls are exit, write, yield, getpid, sleep, sbrk, ticks, spawn, wait, args, and six file operations (read, write, stat, unlink, mkdir, readdir, truncate).
- **Every pointer is validated** before use, strings are copied with a length limit, and sizes are clamped. Unknown call numbers return an error.
- **Virtual pids.** Inside a container, `getpid`, `spawn` and `wait` use container-local pids, translated at the system call boundary. The kernel uses global pids internally.

## Filesystem stack

- **Image format `BXI1`.** A 16-byte header (magic, entry count, total size, CRC32 of everything after the header), a table of 48-byte entries (parent index, type, name length, data offset and size, a 32-byte name field), then 16-byte-aligned file data. Parents always precede their children, which keeps lookup simple and forbids cycles by construction. `tools/mkimage.py` writes images at build time, and the kernel validates every rule at open: magic, size, checksum, entry count, root entry, parent indexes, types, names (no `/`, `.`, `..`, or the reserved `.wh.` prefix), data ranges and duplicate names. Tests corrupt each field in turn and expect the matching error.
- **One interface.** A small operation table (stat, read, write, create, unlink, truncate, readdir) with POSIX-style negative error codes, reference counting, and path normalisation that resolves `.` and `..` before any layer sees a path.
- **`ramfs`:** a tree of nodes in heap memory with an optional byte limit. The limit is the disk quota. A write that would exceed it fails with no space left and changes nothing.
- **`imagefs`:** read-only, served directly from the embedded blob. Writes return a read-only error.
- **`overlay`:** an ordered stack of layers, writable one first. Lookups go top-down. Writing or truncating a file that lives in a lower layer first copies it up, creating parent directories as needed. If the copy fails, for example on quota, the partial copy is removed. Deleting a lower-layer entry creates a *whiteout* file named `.wh.<name>` in the upper layer. Deleting and recreating a directory marks the new one *opaque* with `.wh..opq`, so lower contents stay hidden. Directory listings merge the layers, remove duplicates and hide the bookkeeping files. Because of the `.wh.` prefix, overlay names are limited to 27 bytes.
- **Layers are just filesystems,** so overlays nest. That is what makes a container a stack: image, plus a writable layer.

## Containers

- **A container is** an overlay (the image below, a fresh `ramfs` above), a process group, a log buffer and a set of counters.
- **Mount namespace.** File system calls resolve through the calling process's container root, never a global one, and paths are normalised first, so `..` cannot climb out of the root. The same program sees different files in different containers.
- **PID namespace.** Pids restart at 1 in each container. `procs` shows both numbers.
- **Limits are checked where the resource is consumed.** Memory: every user page (code, stack, heap) is charged to the container when mapped and credited when freed, and the allocation fails if it would exceed the limit. Processes: checked before a spawn. CPU: the timer charges each tick to the container of the running process, and a process in user mode is killed once the container passes its budget. Disk: the quota of its writable layer. Page tables and kernel stacks are not charged.
- **Output** from `write` goes to the container's 8 KB log instead of the console; the shell prints it when you run or ask for `logs`. Faults and CPU kills are logged there too.
- **Stopping is deterministic.** `stop` kills every process, `rm` also reaps them and frees the layers, and tests assert that frames and heap bytes return to their starting values.
- **Commit flattens.** The container's merged view is copied into a new `ramfs` and registered as an image, so a committed image has no dependency on its parent and survives removing the container. Up to 8 committed images; built-in images cannot be removed.

## Shell

The shell is a plain command table on the kernel thread. Commands that wait use `hlt` so the CPU is not burned, and they poll for Ctrl-C. Characters typed during a long command are queued rather than dropped. Output of the shell functions can be captured, which is how `test_shell.c` checks exact output text.

## Testing

- **In-kernel self-tests.** Building with `-DBOX_SELFTEST` makes the kernel run 58 tests after boot and then exit QEMU through the `isa-debug-exit` device. The exit status encodes the result: 1 for success, 3 for failure, 33 for a kernel panic. `tools/qemu_test.py` boots the image headless with the serial port on stdio, enforces a timeout, and checks both the output and the exit status.
- **What is covered.** Library code, GDT/IDT/PIC/PIT/keyboard, frame allocator, paging, heap (including a randomised stress test), processes and preemption, user crashes and invalid system calls, the image format and every corruption of it, `ramfs` and its quota, overlay copy-up and whiteouts, all four container limits, namespaces, stop/remove, commit, and the shell's exact output.
- **Resource accounting is a test, not a hope.** Many tests record free frames and heap use first and assert they are identical at the end.
- **End to end.** `make e2e` boots the normal build and drives the shell with scripted input sent over the serial port after the first prompt appears, asserting on output such as exit statuses and the CPU-kill message.

## Known limitations

- One CPU, 32-bit, no SMP.
- Programs are flat binaries linked at 1 GB. There is no ELF loader and no dynamic linking.
- Everything lives in RAM. There is no disk driver, so images are compiled into the kernel and committed images disappear at power-off.
- No networking and no network namespace. Containers share the kernel and its heap, and there is no user or permission model.
- Memory limits count user pages only. The kernel does not reclaim memory from a container that exits except by unmapping its pages.
- Limits of the current design: 32 processes, 16 containers, 8 committed images, 256-byte paths, 31-byte names, 63-byte program arguments, an 8 KB log per container, an 8-layer overlay.
- The shell cannot delete a file inside a container (a program can, using the unlink system call); `diff` shows `D` lines when that happens.
- Kernel code is not preemptible by design: a kernel bug that loops forever hangs the machine.
