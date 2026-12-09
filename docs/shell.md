# Shell reference

The shell starts after boot (`boxos> `). It runs on the kernel's main thread, so a command that waits for a container idles the CPU and lets the containers run. Typed-ahead input is queued. Backspace edits the line, and Ctrl-C cancels a wait: it stops the container being waited for, or ends a `sleep`.

Arguments are split on spaces. Double quotes keep spaces together: `echo "a  b"`. A line starting with `#` is a comment. A line is at most 127 characters with at most 16 words.

A *box* is a container. Anywhere a command takes `<box>`, you can use its name or its numeric id.

## Containers

| Command | What it does |
| --- | --- |
| `images` | list images (built-in and committed) with file count and bytes |
| `run [options] <image> <prog> [args...]` | create a container from an image and run a program in it |
| `ps [-a]` | list running containers, or all with `-a` |
| `procs <box>` | list a container's processes with their container-local pids and host pids |
| `exec <box> <prog> [args...]` | run another program inside a running container |
| `start <box> <prog> [args...]` | run a program in an existing container that has exited |
| `logs <box>` | print everything the container has written |
| `stop <box>` | kill every process in the container |
| `wait <box>` | wait for the container to exit and print its status |
| `rm <box\|image>` | delete a container, or a committed image |
| `commit <box> <image>` | save the container's filesystem as a new image |
| `diff <box>` | show what the container changed: `A` added, `C` changed, `D` deleted |
| `inspect <box>` | id, image, state, command, usage and limits |

### `run` options

| Option | Meaning |
| --- | --- |
| `-d`, `--detach` | start and return immediately |
| `--rm` | remove the container when it exits |
| `--name NAME` | container name (letters, digits, `_ - .`; not all digits) |
| `--mem KB` | memory limit |
| `--pids N` | maximum live processes |
| `--cpu TICKS` | CPU limit in timer ticks (100 ticks = 1 second) |
| `--disk KB` | limit on the data the container writes |

Without `-d` the shell waits, prints the container's output, then `[box N] exit status X`. A container killed by its CPU limit prints `[box N] killed: cpu quota exceeded`.

## Files inside a container

| Command | What it does |
| --- | --- |
| `ls <box> [path]` | list a directory (directories end in `/`) |
| `cat <box> <path>` | print a file |
| `write <box> <path> <text...>` | write a line of text to a file, creating or replacing it |

These operate on the container's own root, so a file written into one container is invisible to the others and to the image it came from.

## System

| Command | What it does |
| --- | --- |
| `help` | list commands |
| `echo <text...>` | print text |
| `sleep <ms>` | wait |
| `free` | memory use |
| `uptime` | time since boot |
| `programs` | the programs built into the kernel |
| `version` | kernel version |
| `halt` | power off (QEMU exits) |

## Built-in images and programs

Images: `base` (the programs below plus `/etc/motd`, `/etc/hostname`, `/etc/os-release`, `/greeting.txt` and empty `/home` and `/tmp`) and `tiny` (two small files and no programs).

| Program | Behaviour |
| --- | --- |
| `hello` | prints a greeting, exits 0 |
| `echo` | prints its arguments |
| `counter` | prints its pid and a count five times, 200 ms apart |
| `hog` | spins forever (use `--cpu` or `stop`) |
| `spinner` | spins for a fixed amount of work, exits 42 |
| `sleeper` | sleeps 50 ms |
| `memhog` | allocates 256 KB and checks it; exits 2 if the allocation is refused |
| `forker` | tries to start six `sleeper` processes; exits with how many it started |
| `pidshow` | prints its pid, starts `hello`, prints the child's pid and exit status |
| `writer` | writes its arguments to `/data/note.txt` |
| `reader` | prints `/data/note.txt`, or says there is no note |
| `lister` | lists the directory given as its argument |
| `crasher` | writes to address 0 |
| `badcall` | makes invalid system calls and checks they fail |
| `spawner` | starts `hello` and waits for it |

## Examples

```
boxos> run --name mem --mem 48 base memhog
[box 1] exit status 2
boxos> run --name cpu --cpu 15 base hog
[kernel] cpu quota exceeded
[box 2] killed: cpu quota exceeded
boxos> run --pids 3 base forker
forker: spawned 2
[box 3] exit status 2
boxos> inspect cpu
id:        2
name:      cpu
image:     base
state:     exited
command:   hog
processes: 0
memory:    0 KB used, limit 0 KB
cpu:       15 ticks used, limit 15
pids:      limit 0
disk:      limit 0 KB
exit code: -9
boxos> ps -a
ID  NAME          IMAGE         STATE    PROCS  MEM(KB)    CPU  COMMAND
1   mem           base          exited       0        0      0  memhog
2   cpu           base          exited       0        0     15  hog
3   box3          base          exited       0        0      0  forker
```

```
boxos> run --name a base hello
hello from ring 3
[box 1] exit status 0
boxos> write a /home/note.txt hello box
wrote 10 bytes
boxos> diff a
C /home
A /home/note.txt
boxos> commit a mine
committed mine (20 files, 6200 bytes)
boxos> images
IMAGE          TYPE        FILES     BYTES
base           builtin        19      6190
tiny           builtin         2        16
mine           committed      20      6200
boxos> run --name b mine hello
hello from ring 3
[box 2] exit status 0
boxos> cat b /home/note.txt
hello box
```
