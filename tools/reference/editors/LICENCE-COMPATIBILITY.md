# Can nano (GPL-3.0) live in this project?

**Yes, with one hard constraint.** Checked rather than assumed:

## What is actually in the tree

| Component | Licence |
|---|---|
| Adventure, from the Gillogly BSD source | **BSD 4-clause** (with the advertising clause) |
| Adventure, NetBSD revision | BSD 3-clause |
| `libcommon`, `libmacshell`, `libnativeui`, `libmacscreen` | original to this project |

Verified: none of the shared libraries contain source derived from the
game code. They were written for this project.

## The incompatibility, and where it is

**BSD 4-clause is GPL-incompatible.** The advertising clause imposes a
requirement the GPL does not permit adding. That licence is confined to
the *Adventure game sources*.

So the rule is simple and narrow:

> **Nothing GPL may ever link against `adventurecore`.**

Nothing does, and nothing should. nano needs `libmacscreen` and
`libcommon`; it has no reason to touch the game code.

## What is fine

- **Separate programs on one disk image.** The GPL calls this mere
  aggregation and explicitly allows it. `BSD-Games-All.dsk` carrying
  both Adventure and nano is not a combined work.
- **nano linking `libmacscreen` and `libcommon`**, provided those stay
  under a permissive, GPL-compatible licence. They should carry an
  explicit notice saying so — an unstated licence is its own problem.

## The decision, now made: nano stays its own application

Embedding nano *inside* macshell — running it as a built-in rather than
launching it — makes the whole macshell binary a combined work, and it
would have to ship under **GPL-3.0**.

**Decided: nano is its own application, and macshell LAUNCHES it.**
macshell stays permissively licensed and the two are merely
aggregated, which is the case the GPL explicitly allows.

`macshell` gained a `nano` command that finds `Nano-68k` / `Nano-ppc`
beside itself and launches it with `LaunchApplication`. See
`shared/libmacshell/shlaunch.h`.

### A shared library would NOT have avoided this

The question that prompted the decision was whether nano could be an
external library sitting next to macshell. It cannot, not without the
same consequence: what matters to the GPL is that the code ends up in
one address space, not how it got there. Dynamic linking is still a
combined work. Putting nano in a separate file changes the packaging
and nothing else.

It would not have worked technically either. Retro68 can build a CFM
shared library on PowerPC — it ships a `SharedLibrary` sample — but
Classic Mac OS on 68k has no dynamic linking at all, so half the
supported machines could never have loaded it.

### What the two programs may share

macshell and nano both link `libmacshell`'s filesystem layer,
`libmacscreen`, `libmaccurses` and `libmaccompat`. All are original to
this project and permissively licensed, so nano linking them is fine
and macshell linking them changes nothing. The rule that still stands
without exception:

> **Nothing GPL may ever link against `adventurecore`.**
