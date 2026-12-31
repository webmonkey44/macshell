# macshell

A Bourne-ish shell with the POSIX utilities built in, for Classic Mac
OS — and, from the same sources, for Unix and Windows.

## Why the commands are built in

Classic Mac OS has no `fork`/`exec` and no notion of a child process,
so there is nothing to launch. The utilities are compiled into the one
binary. That is the single structural difference from a Linux shell.
Everything else — clustered short options (`ls -la`), `--` ending
option parsing, operand order, exit statuses, `cmd: operand: reason`
error lines — follows the Linux behaviour, including the GNU
extensions worth having (`ls -h`, `grep -r`, `mkdir -p`, `rm -rf`).

## Commands

```
ls [-la1hA]   cd    pwd     cat [-n]    head/tail [-n N]   wc [-lwc]
cp [-r]       mv    rm [-rf]   mkdir [-p]   rmdir   touch
grep [-invlr] find [-name P] [-type f|d]
echo [-n]     ps    env     date    free   df   uptime   uname [-a]
history       clear help    exit
```

Redirection `>` `>>` `<`, globbing `*` `?`, single and double quotes
with backslash escapes, `#` comments, and `$?` / `$PWD` expansion.

File ownership and permissions are deliberately absent: HFS has no
equivalent, so `chmod`/`chown` would be theatre.

## /proc

Synthesised, laid out the way Linux lays it out, reporting figures that
mean something on a Mac:

```
/proc/meminfo      MemTotal / MemFree / MemAvailable in kB
/proc/uptime       two floats
/proc/loadavg      1/5/15, running/total, last pid
/proc/cpuinfo      processor, vendor_id, model name
/proc/version      OS version in Linux's shape
/proc/stat         cpu jiffies, btime, processes
/proc/filesystems  /proc/mounts   /proc/self
/proc/<pid>/       cmdline comm stat status cwd
```

The numbers come from `FreeMem()`, `MaxBlock()`, `Gestalt()` and
`TickCount()` on a Mac, and from the host elsewhere. `MemAvailable`
maps to `MaxBlock()` rather than `FreeMem()`, because on a fragmented
Mac heap the largest single allocation is the honest answer to "how
much can I actually use".

`loadavg` reports zeros: Classic Mac OS is cooperatively scheduled and
has no run queue to sample, so inventing a number would be worse than
reporting none.

## Memory

The shell allocates nothing at run time. Argument vectors, the glob
buffer and the 24-entry history ring are fixed-size statics, `/proc`
files are generated on demand into a caller's buffer with no caching,
and every file operation streams through one shared 512-byte buffer —
so `cp` of a large file never reads it in.

## Frontends

The shell is line-driven exactly like the games in this project, so it
presents itself as a `TextGame` and reuses their frontends unchanged
rather than duplicating several hundred lines of window code:

| Build | Frontend |
|---|---|
| Mac console | RetroConsole (`macshell/`) |
| Mac windowed | QuickDraw |
| Unix | console and X11 |

**Not built for Windows.** Windows already has cmd, PowerShell and
WSL, so a Unix shell emulator there adds nothing. The reason macshell
exists is Classic Mac OS, which has no shell at all. Carrying a Windows
port meant maintaining a `_WIN32` filesystem branch that nothing
exercised — and that branch was the source of a real build failure, so
it has been removed rather than left to rot. The *games* still build
for Windows.

Up-arrow recalls previous commands in the X11 build; the prompt
shows the working directory.

## Verification status

- **Shell core, commands, `/proc`, POSIX backend** — built and
  exercised: navigation, globbing, redirection, `grep -r`, `find`,
  `cp`/`mv`/`rm -r`, `mkdir -p`, exit statuses, history, `/proc` reads.
- **X11 frontend** — built and run; prompt and history confirmed.
- **Win32 frontend** — syntax-checked in both word sizes against a stub
  `windows.h`; no mingw here, so not a real build.
- **`shellfs_mac.c`** — **never compiled.** It needs `Files.h` and
  `Memory.h` from Retro68, which this environment does not have. The
  HFS path conversion and `PBGetCatInfo` enumeration are written from
  the documented API. Treat the first Retro68 build as a debugging
  pass.

## Colour

`ls`, `grep` and error messages emit ANSI escapes, using the same
conventions GNU coreutils does: directories blue, grep filenames
magenta with green line numbers, errors red.

ANSI rather than a side-channel API, because that is what
`ls --color` and `grep --color` genuinely emit — so the console builds
can hand the bytes to a real terminal and get the right result for
free, and colour stays a property of the text rather than a parallel
path through every widget.

`color off` (or `color never`) disables it; `color on` restores it.

| Frontend | Behaviour |
|---|---|
| Unix console | escapes passed through to the terminal |
| X11 | parsed, `XSetForeground` per run |
| Mac native | parsed; Color QuickDraw where present |
| Mac console | **stripped** — RetroConsole cannot render them |

**Colour is never load-bearing.** This project targets System 6 on a
68000, and a Mac Plus has no Color QuickDraw at all — it draws in
black and white, full stop. So nothing in the shell uses colour as the
only carrier of meaning: an error is still `rm: nosuch: No such file or
directory` whether or not it is red, and `ls -l` still marks
directories with `d` in the first column. Every renderer is free to
drop colour entirely and lose nothing.

Two details that are easy to get wrong and are handled: line wrapping
measures **visible** width, with the escape bytes removed, or a
coloured line wraps many characters early; and `ls` column padding is
computed from the name length rather than the printed length, for the
same reason.

## fastfetch

`fastfetch` (also `ff`, `neofetch`) prints the usual system summary
beside a rainbow Apple, coloured through the same ANSI path as
everything else.

Fields come from Gestalt, the Memory Manager, QuickDraw's globals and
the File Manager:

| Field | Source |
|---|---|
| OS / System | `gestaltSystemVersion` |
| Host | `gestaltUserVisibleMachineName`, falling back to `gestaltMachineType` |
| ROM | `gestaltROMVersion` |
| Uptime | `TickCount()` |
| Display | `qd.screenBits.bounds`, depth from the main `GDevice` |
| CPU / FPU | `gestaltNativeCPUtype`, `gestaltFPUType` |
| GPU | `gestaltQuickdrawVersion` (original / Color / 32-bit Color) |
| Memory | `FreeMem()` for the app heap, `gestaltPhysicalRAMSize` for the machine |
| VM | `gestaltVMAttr` |
| Disk | `PBHGetVInfo` on the boot volume |
| Sound | `gestaltSoundAttr` |

**What is deliberately omitted**, rather than filled with
plausible-looking noise:

- **Packages** — Mac OS 7/8/9 has no package manager.
- **Kernel** — there is no kernel in the Unix sense. The nearest honest
  equivalents are the System and ROM versions, and they are shown under
  *those* names rather than mislabelled.
- **Terminal** — the application *is* the terminal.
- **Locale** — the Script Manager models this quite differently from a
  POSIX locale.

One reporting detail worth stating: **Memory** shows the free space in
the *application heap* alongside the machine's physical RAM, and says
so. `FreeMem()` describes our partition, not the system, and printing
it as though it were system-wide free memory would be misleading.

## Shell variables

POSIX parameter expansion, per XCU 2.6:

```
NAME=value              assignment (persistent)
NAME=value command      assignment for that command only
$NAME   ${NAME}         expansion
${NAME:-word}           use word if unset or null
${NAME:=word}           assign word if unset or null
${NAME:+word}           use word only if set and non-null
${NAME:?word}           error if unset or null
${#NAME}                string length
$?  $$  $0  $#          special parameters
export NAME[=value]     mark for the environment (no operands: list)
unset NAME              remove
set                     list every variable, sorted
env                     list the exported ones
```

Quoting follows POSIX exactly, which is the part that is easy to get
wrong:

```
X="a b"
echo $X        -> a b        expanded
echo "$X"      -> a b        expanded, one word
echo '$X'      -> $X         NOT expanded
ls $X          -> two arguments   (field splitting)
ls "$X"        -> one argument
```

That is why expansion lives **inside** the tokenizer rather than as a
pass over the line: whether a `$` expands at all depends on which kind
of quotes it is sitting in, and a whole-line pass cannot know. An
earlier version did exactly that and wrongly expanded inside single
quotes.

Unquoted expansions are field-split on blanks (the default `IFS`), so
`ls $F` with `F="aa bb"` really does pass two operands.

**Not implemented**, because each needs a feature the shell does not
have: `$1`..`$9` and `"$@"` need script arguments, and `$!` needs
background jobs, which need `fork()`.

**Limits**: 32 variables, names to 31 characters, values to 127. Fixed
tables, no allocation — the same rule as the rest of the shell.

## Scripts

```
sh script.sh args      run with fresh positional parameters
./script.sh            same; a bare name works too
. script.sh            run in the CURRENT shell -- variables persist
source script.sh       synonym for .
```

A `#!` line is skipped, as it is meaningless without `exec`.

Supported: `if`/`then`/`elif`/`else`/`fi`, `while`/`do`/`done`,
`for NAME in WORDS`/`do`/`done`, `test` and `[ ]`, `$1`..`$9`, `$#`,
`$@`, `$*`, `$0`, `shift`, `exit [N]`, `#` comments, and `;` as a
command separator so the one-line forms work:

```sh
if [ -f demo.sh ]; then
  echo "found myself"
elif [ -z "$1" ]; then
  echo "no argument"
fi

for f in alpha beta gamma; do echo "item $f"; done

N=0
while [ $N -lt 3 ]; do
  echo "loop $N"
  N=$((N + 1))
done
```

Arithmetic expansion `$(( ))` handles `+ - * / %` and parentheses, with
bare words read as variables. Division by zero yields 0 rather than
trapping — there is no signal to catch it with.

### Control flow

```sh
if C; then ... elif C; then ... else ... fi     # also all on one line
while C; do ... done          until C; do ... done
for NAME in WORDS; do ... done
case WORD in  pat|pat) ... ;;  *) ... ;;  esac
break [n]    continue [n]    :    true    false
cmd1 && cmd2      cmd1 || cmd2      cmd1 ; cmd2
```

`case` patterns use the same glob matcher as the rest of the shell,
several may be separated by `|`, and only the first match runs.

### Reading input mid-script

```sh
read -p "name? " NAME
read FIRST REST          # last variable takes the remainder, per POSIX
read                     # with no names, the line goes to REPLY
```

This is the one place the line-driven design needed real work. The
shell hands control back to the frontend after every line, so a script
cannot simply block on stdin — in a GUI there is no stdin, and the
event loop *is* the caller.

Each frontend therefore supplies a reader:

| Frontend | How |
|---|---|
| Console | plain `fgets` |
| X11 | a **nested event loop** pumping redraws and keys until Return |
| Win32 | a **nested message loop**; `submit()` captures the line |

That keeps the window responsive without the script executor having to
be rewritten as a resumable state machine. Escape (X11) aborts the
read, which makes `read` fail exactly as end-of-input does on Unix.

**Not supported**, each for a concrete reason:

| | Why |
|---|---|
| functions | need a call stack there is no room for |
| pipelines `\|`, `&` | no second process without `fork()` |
| `$(...)`, backticks | command substitution wants a subshell |

**Limits**: 8 KB of script text, 200 lines, 8 levels of block nesting,
and scripts may call scripts 4 deep. `while` stops after 10,000
iterations — a runaway loop on a cooperatively scheduled Mac locks the
whole machine with no way to interrupt it, so the cap is a safety
feature rather than a limitation.

## Text tools

```
sed [-n] SCRIPT FILE     s/RE/REPL/[g], d, p
sort [-rnuf]   uniq [-cdu]   cut -f LIST [-d C] | -c LIST
tr [-ds] SET1 [SET2]     nl   rev   tac   fold [-w N]
paste F1 F2   comm F1 F2   tee SRC DEST
basename PATH [SUFFIX]   dirname PATH   seq [FIRST [STEP]] LAST
```

**They read named files rather than a pipe**, because there is no
second process to pipe into. Compose them with redirection:

```sh
sort names.txt > sorted.txt
uniq -c sorted.txt > counts.txt
```

That is the one ergonomic difference; option letters, operand order
and exit statuses all follow the usual behaviour.

### Regular expressions

`grep` and `sed` share a small POSIX **Basic** Regular Expression
engine: `^ $ . * [abc] [^abc] [a-z]` and backslash escapes. `grep`
previously did substring matching only, so this is an upgrade there
too.

Back-references, `\{n,m\}` intervals and alternation are deliberately
absent — each needs saved backtracking state, and unbounded recursion
is a real hazard on a machine with a few hundred K. Anything
unsupported is treated as a literal, which fails safe: a pattern
matches what was meant or matches nothing, never something surprising.

`grep -i` still falls back to substring matching; a case-folding regex
engine would roughly double its size for a flag almost always used
with a plain word.

### Memory

The streaming tools (`sed`, `tr`, `nl`, `rev`, `tee`, `fold`, `cut`,
`uniq`) hold exactly one line. The three that cannot stream by nature —
`sort`, `tac`, and grouping in general — use a bounded table of 400
lines / 16 KB and **say so when a file is too big**, rather than
truncating silently.

## man

```
man             list the pages
man sh          the shell language, and what differs from bash
man scripting   writing .sh scripts, with a worked example
man builtins    every command, one line each
man proc        the synthesised /proc
```

Pages are compiled in rather than read from a directory: a disk image
carrying the shell will not reliably carry the documentation beside it,
and a manual you cannot count on is worse than none. They sit in the
code segment (~13 KB), so they cost nothing until read.

`man sh` and `man scripting` are the two worth reading first — they set
out precisely where this shell agrees with bash and where it cannot,
with the reason in each case and the workaround where one exists.

## Functions

```sh
greet() {
  echo "hello $1 from $2"
  return 0
}
greet world script
```

Functions take positional parameters, may call one another, contain
loops and conditionals, and restore the caller's parameters on return.
`return [n]` sets the exit status.

### How they fit

An earlier version of this README said functions "need a call stack
there is no room for". That was wrong, and worth correcting: SVR2's
Bourne shell had functions on PDP-11-class machines, and `ash` has them
in embedded footprints today. The trick is not to store much per call.

Two decisions do the work:

**A function body is stored once, not per call.** It is copied into a
shared pool when defined — it has to be copied at all only because the
script buffer that held it may be reused later — and calling it costs
nothing further. The body is executed through the same `run_block()`
as any script, by pointing a lightweight *view* at the pool rather than
copying it into another 8 KB structure.

**Positional parameters are referenced, not copied.** They live in an
arena and are held as pointers, so a call frame is nine pointers, a
count and an arena mark:

| | |
|---|---|
| Frame, this design | **44 bytes** |
| Frame, parameters saved by value | 1,152 bytes |
| Eight frames, this design | **352 bytes** |
| Eight frames, by value | 9,216 bytes |

Whole cost of the feature, all static: **under 4 KB**.

```
function pool   2048 B    bodies, stored once
function table    320 B   16 entries
line index        240 B
parameter arena  1024 B
call frames       352 B   8 x 44
```

**Limits**: 16 functions, 2 KB of body text, 120 body lines, 8 calls
deep. The depth cap is not about memory but about the C stack —
`run_block()` recurses, and on Classic Mac OS a runaway recursion
crashes the machine rather than raising an error.

**Variables are global.** There is no `local`, so a function's
assignments are visible to its caller. That is the POSIX baseline;
`local` is a bash extension.

## Memory optimisation

The shell's static RAM went from **84,576 to 49,132 bytes — 35 KB
freed, 41%** — with no functionality removed. Several limits went *up*.

### What was wrong

Every large buffer was a fixed-size array holding variable-size data,
each sized for its own worst case and reserving it permanently:

| | Reserved | Typically needs |
|---|---|---|
| 4 nested script buffers | 32,768 B | ~500 B for a 20-line script |
| sort/tac line pool | 16,384 B | nothing, unless sorting |
| glob results, 32 × 256 | 8,192 B | a few short filenames |
| history, 24 × 256 | 6,144 B | ~300 B of typed commands |

62 KB held so four unlikely worst cases could coincide.

### What replaced it

One 20 KB pool with a **stack discipline**. The lifetimes are already
strictly nested — a script outlives the `sort` it runs, which outlives
the glob that fed it — so callers take a mark, allocate what they
actually need, and release back to the mark. No free list, no
fragmentation, no bookkeeping beyond one offset.

This is the classic arrangement for constrained systems, and it also
*raises* limits: a single large script may now use the whole pool
rather than being capped at its own 8 KB slice, and a `sort` can exceed
the old 16 KB ceiling when nothing else holds the pool.

`free` reports the pool alongside system memory, with a peak figure, so
a script's working-set can actually be seen.

### One thing that could not move

Function bodies keep their own 2 KB region. They must **outlive the
script that defined them**, and the shared pool releases in strict
stack order when a script exits — which would reclaim exactly the bytes
a function still needs. Being clever with marks there would have been a
use-after-free waiting to happen.

### A leak the work exposed

Glob expansions were allocated per command and never released, so every
`ls *.txt` lost a few bytes for the rest of the session. Commands now
release their pool mark on every exit path; verified at zero growth
over repeated globbed commands.


## Paths: the separator swap

The shell speaks Unix paths while HFS uses colons, and the two
conventions conflict **symmetrically**:

| | HFS | Unix path syntax |
|---|---|---|
| separator | `:` | `/` |
| illegal in a name | `:` | `/` |
| **legal** in a name | **`/`** | **`:`** |

So a Macintosh file genuinely named `Read/Me` is legal on disk, and a
shell that reads `/` as a separator could never open it — `cat Read/Me`
would look for `Me` inside a folder `Read`.

The two characters are **swapped at the boundary**, which is exactly
what macOS does at its own POSIX boundary:

| In the Finder | In this shell |
|---|---|
| `Read/Me` | `Read:Me` |
| `Notes:2024` | `Notes/2024` |

The swap is lossless because each character is illegal in the domain it
translates into: there is no name either side can express that the
other cannot.

**Both directions must be applied**, and applying only one is worse
than applying neither — names would come back from `ls` unusable while
paths going the other way appeared to work. The swap therefore lives in
four places, and they have to agree: `unix_to_hfs()`, the name
conversion in `pstr_to_c()`, `shfs_fopen()`, and the leaf name built by
`shfs_rename()`.


## Running on older Macintoshes

A Macintosh Plus bombs with **"unimplemented trap"** the moment you
call something its ROM and System do not provide. Two routines the
shell wanted are exactly that:

| Call | Requires |
|---|---|
| `Gestalt` | System 6.0.4 or later |
| `GetMainDevice` | Color QuickDraw — absent on any 68000 Mac |

Both now go through `mactrap.c`, which asks the only question that
actually matters: **is the trap implemented?** It compares the trap's
address against `_Unimplemented`, which is Apple's own documented test.
Guarding on machine type or System version would be the wrong question.

When a trap is missing the caller gets "unknown" instead of a bomb, so
`fastfetch` and `/proc` still work on a Plus — they simply report less.
`/proc/meminfo` falls back to 4 MB, which is the realistic ceiling for
a machine that old rather than an invented figure, and `fastfetch`
reports "QuickDraw (original)", which on such a machine is a fact
rather than a guess.

The application also carries a `SIZE` resource — 512K preferred, 384K
minimum. It had none before, so it received whatever default the System
handed out. The figures are deliberately modest so the shell still runs
on a 4 MB Plus: enough for the 20K pool, the ~29K of remaining static
tables, and the built-in manual.
