# run_python

Runs a short Python 3 program the model writes, in a sandbox on the device, and hands back what it printed: for work
the calculator and date_info cannot do, such as several steps of arithmetic or sorting and counting text.

## When the model uses it

For "multi-step calculations, text processing or anything calculator and date_info cannot do", as its description
says: "sort these names alphabetically", "how many words are in this sentence", a loan worked out month by month.
Its neighbours come first wherever they fit:

- **One expression** goes to [calculator](calculator.md), whose every error points here for "anything beyond
  arithmetic".
- **Days between dates and weekdays** go to [date_info](date_info.md); the prompt names it for date work.
- **Anything that needs the internet, the user's files or another tool** cannot be done here: the sandbox has none of
  them, and the description says so.

In practice it is the tool of last resort. In the two 0.7.0 release runs (30 November 2026: 3,272 case runs of the
scored set and the suite, on the everyday and the held-out seed), the model called it not once: sums went to the
calculator, dates to date_info.

## What the model reads

The description: "Run Python 3 in an isolated sandbox and return what it prints." It names what the tool is for (above),
and what the sandbox lacks: "the standard library only, no internet and no access to the user's files or the other
tools; each call starts fresh." Then two instructions that matter for the result: "Always print() the result" and
"Time limit 20 seconds".

| Parameter | Type | What it is for |
|---|---|---|
| `code` | text, required | Complete Python source code |

It takes no `say`, is always offered (even where the sandbox is missing; it then fails with a sentence), its schema is
fixed, and it has no holding sentence and adds no card. While it runs the screen shows "Running Python".

## How it works

`t_python` in `src/agent/tools/run_python.cpp` builds a `bwrap` ([bubblewrap](https://github.com/containers/bubblewrap))
command line and runs it with `proc::run` (`src/platform/proc.cpp`), feeding the code on standard input to
`python3 -I -`. Nothing is written to disk: there is no script file, and the code never appears on a command line.

What the sandbox has:

- **New namespaces for everything** (`--unshare-all`): no network at all, not even the device's own loopback
  services; its own process tree and host name.
- **The system's programs and libraries, read-only** (`/usr`, with `/bin` and `/lib` as links into it, and the
  loader's cache). Nothing else of the system: no `/etc` beyond that cache, no `/var`, `/run` or `/sys`.
- **Fresh, empty, in-memory folders** for `/tmp` (also its home and working folder) and for the folder that holds
  the users' homes; a new `/proc` and a minimal `/dev`.
- **Its own session** (`--new-session`), so it cannot type into a terminal the app was started from, and it dies
  with the app (`--die-with-parent`).
- **About 200 MB of address space** (`ulimit -v 200000`, in KiB), set by a shell inside the sandbox before it
  `exec`s Python. Python with its common modules needs under 30 MB (measured on a PC); the device has about 350 MB
  for everything. A runaway list ends in a `MemoryError` instead of pushing the whole device into swap.
- **Isolated mode** (`-I`): Python ignores its environment variables and the user's site-packages. Packages installed
  system-wide under `/usr` are visible, so "the standard library only" in the description is what the model can count
  on, not all there may be.

`proc::run` is called with a 20-second limit, 6,000 bytes of output and standard error joined to standard output
(so a traceback is part of what comes back). It starts the program in its own process group, closes every descriptor
of the app's above standard error in the child (`proc::spawn`), and kills the group with `SIGKILL` at the deadline.
It also watches the request's cancel flag (`Context::cancel`): ESC stops the program within about 50 ms. The output is
trimmed and any broken UTF-8 replaced before the model reads it.

The tool runs on the agent's worker thread, which waits for it. There is no dry-run branch: a run changes nothing
outside the sandbox, so `ZB_DRY_RUN` has nothing to hold back.

## Results and errors

A result is what the program printed, as text:

```
45
```

| Case | What the model reads |
|---|---|
| it printed nothing | `(the code ran but printed nothing; use print() to see a result)` |
| more than 6,000 bytes of output | the first 6,000, then `(output cut short after 6000 bytes; print less, e.g. a summary or the first lines)` |
| empty code | `ERROR: code is required: complete Python source as text` |
| no `bwrap` on the device | `ERROR: the Python sandbox is not available on this device` |
| ESC pressed | `ERROR: stopped: the user cancelled the request` |
| past 20 seconds | `ERROR: the code ran for more than 20 seconds and was stopped.` and the output so far |
| the program failed | `ERROR: the code stopped with an error (exit code 1). Fix it and run it again, or tell the user it could not be worked out. Its output:` and the traceback |

Two things the shared rules do to a result that are worth knowing here:

- **Printed text can read as a failure.** The runner reads any result that begins with `ERROR`, or is a JSON object
  holding `"error"`, as a [failure](README.md#failures) and gives it the `ERROR: ...` shape; a result that begins with
  `CONFIRM` reads as waiting for the user's yes. A program that prints `{"error": "disk full"}` therefore comes back as
  `ERROR: disk full`, and the loop will not run the identical call again in that request. `tests/sim/tools_cli.py`
  checks this on purpose (ZB-090): a failure must look the same whatever printed it.
- **The loop caps every tool result at 6,000 bytes** (`kMaxToolResult` in `src/agent/agent.cpp`) and marks the cut
  with `…[truncated]`. Output that fills the sandbox's own 6,000 bytes is cut again there, so the model sees
  `…[truncated]` rather than the tool's advice to print less; and the end of a long failure's output, where a
  traceback's last line is, can be lost. `--tool` (and so `tools_cli.py`) calls the tool directly and shows the
  tool's own note.

The tool cannot tell a failure of `bwrap` itself (a kernel that refuses new namespaces) or a missing `python3` from a
failure of the code: either arrives as "the code stopped with an error" with the exit code (127 for a program not
found) and the system's own message.

## Safety and privacy

- **No network, no files, no other tools.** The code runs with the system's programs read-only and nothing of the
  user's: the music library, the settings with their keys, the calendar and the memories are all outside the sandbox.
  `tools_cli.py` checks that a connection to `127.0.0.1` and reading `/etc/passwd` both fail.
- **Nothing inherited.** The child gets standard input, output and error and no other descriptor of the app's: not
  the framebuffer, not a socket kept open for the next request. Where that cannot be made sure of, the program is not
  run (section 8 of AGENTS.md, and Decisions below).
- **Bounded.** 20 seconds, about 200 MB, 6,000 bytes back, and ESC stops it.
- **No yes needed.** Nothing the code does can leave the sandbox, so it does not wait for the
  [user's yes](README.md#the-users-yes) even with [text from outside](README.md#text-from-outside) in view.
- **The activity log** (temporary diagnostics, `src/core/activity.cpp`) keeps the first 400 bytes of every tool
  call's arguments and 600 of its result. For this tool that is the code, which can hold text the user asked it to work
  on.

`bubblewrap` and `python3` are only recommended by the package (`scripts/package-deb.sh`), not required: without
`bwrap` the tool answers that the sandbox is not available, and the README's troubleshooting says to install it.

## Tests

Offline:

- `tests/sim/tools_cli.py`, "the Python sandbox, where it can run" (skipped with a note where `bwrap` or `python3` is
  missing): a sum printed; the descriptors the sandbox holds (its standard streams, and the one listing them); a
  300 MB allocation ends in `MemoryError`; 10,000 bytes printed are cut at 6,000; empty code; an exception with its
  traceback and the "Fix it" advice; no connection to `127.0.0.1`; no `/etc/passwd`; printed JSON holding `"error"`
  (as 5, an object, empty, null or text, and with a letter of the key escaped, `err\u006fr`) comes back in the one
  failure shape, before the note on an unknown argument.
- `tests/unit/tools_test.cpp`, `test_processes` and `test_descriptors_without_close_range`: `proc::run` itself, which
  this tool stands on. A held descriptor does not reach the child; the time limit holds and the program is gone
  afterwards; a program that closes its output but keeps running is not waited for past the limit; a cancel stops it
  in a fraction of a second; and, with `close_range` (and in turn the listing of `/proc/self/fd`, and `close` itself)
  refused by a seccomp filter, the child either holds nothing of the app's or does not run at all.

Live: no case requires it. The scored case named `python` ("how many days until christmas") and the suite's `calc` and
`date` cases accept it, the calculator, date_info or an answer in words alike; their checks judge the number.

## Decisions and lessons

- **A sandbox, not a restricted interpreter.** Python is given the whole standard library and the kernel keeps it in:
  namespaces, a read-only `/usr`, a memory limit, a deadline. This has been there since the first version; nothing in
  the tool tries to judge what the code does.
- **ESC must reach a program the tool started.** An independent review of the code base found that the tool ignored
  its context, so a request could wait out the full 20 seconds after ESC. Fixed with the review of every tool (ZB-030,
  18 November 2026): `proc::run` takes the agent's cancel flag and polls it every 50 ms, and the wait for a program that
  closed its output is bounded by the same deadline.
- **A sandbox does not close what it inherits** (AGENTS.md section 8). The same review found `bwrap` passing the app's
  open descriptors (the framebuffer among them, which LVGL opens without close-on-exec) to the sandboxed Python, which
  could have written to them. `proc::spawn` closes everything above standard error in the child. Where `close_range` is
  missing or refused, its fallback was tightened over four successive review rounds on 22 November 2026: closing up
  to 4,096 missed descriptor 5,000; closing up to the soft limit missed one opened before the limit was lowered;
  closing up to the hard limit has no sure bound either; and a pass over `/proc/self/fd` that counted only what it
  closed read a refused `close()` as "nothing left". The child now closes what `/proc/self/fd` lists, checks that each
  is gone, and exits with 127 rather than run the program when it cannot be sure.
- **A memory cap sized for the device, not the PC.** About 200 MB is several times what Python needs and well short of
  the device's 350 MB, so a mistake in the code costs the user a `MemoryError`, not a device pushed into swap.
- **One shape for every failure applies here too** (ZB-090). The note on an unknown argument was once added after a
  printed `{"error": ...}`, which then no longer parsed as JSON and so read as a success. Failures are shaped before
  anything is added, and `tools_cli.py` checks it with this tool's output.

## Porting notes

The tool's contract (code in, printed text out, 20 seconds, no network, no files, a fresh start each call) carries over
to any device with a sandbox. What belongs to this one: `bubblewrap` on Linux, the namespaces the kernel allows, and a
memory cap sized for 350 MB. Where the kernel refuses `bwrap` its namespaces, the sandbox cannot start, and the tool
reports that as the code's error. Here the tool is offered even where the sandbox is missing; on a device that seldom
has Python, leaving it out of the list (`Tool::offered`, as web search does) would spare the model a tool that always
fails.
Whatever runs the program must close the app's descriptors in the child and be stoppable by the user; both cost real
time here.
