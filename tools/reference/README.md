# Reference sources

Everything this port was derived from or checked against, kept here so
that any claim in the code can be traced back to a primary source
rather than to anyone's memory. Several bugs in this project were found
precisely because these files were on hand to check against — see
`CONTINUE_HERE.md` for the list.

Nothing in this directory is compiled into the games. It is reference
material and licence documentation.

## Contents

| Path | What it is |
|---|---|
| `glorkz` | Data file for the 350-point Adventure, from Jim Gillogly's BSD C port. This is the ground truth the built-in campaign is generated from. |
| `adv350jg/` | Jim Gillogly's complete BSD C source (1977). The game **logic** — `subr.c`, `main.c`, `done.c`, `init.c` — transcribed into this port's engine. |
| `adv-netbsd/` | The later NetBSD revision of the same game. Source of campaign 2. |
| `advent-family/` | Selected variants from the Quuxplusone/Advent collection (see below). |

### `advent-family/`

| Directory | Version | Used for |
|---|---|---|
| `CROW0005/` | Crowther's original (~1975–76) | Local only (no licence notice). Examined; **not shipped** — its data has only sections 1–6, so it carries no object placements, room light bits, scoring or hints. |
| `WOOD0350/` | Woods 350-point (1977) | Local only (no licence notice). Cross-check against `glorkz`. |
| `WOOD0430/` | Woods 430-point / Adventure 2.5 | **Shipped** as `campaigns/woods430.dat`. |
| `MCDO0551/` | McDonald 551-point | Local only: no permission to redistribute. Its ADVDAT is `campaigns/mcdonald551.dat` (see the top README). Source of the symbolic dialect. |
| `LONG0751/` | Long 751-point | Local only: copyright David E. Long, no permission to redistribute. Its decompiled-advdat.txt is `campaigns/long751.dat`. |
| `ANON0501/` | Anonymous 501-point | Local only (no licence notice). Examined; **not shipped** — parses structurally but its vocabulary section is empty. |
| `adventure-family-tree/` | Lineage documentation for the whole family. Local only. |

`LONG0751.zip` was deleted from that directory: it was a 26 MB archive
duplicating the sources already extracted beside it.

## Licensing

**These are other people's works, under their own terms.** They are
included for reference and attribution. Check the notices inside each
directory before redistributing.

- **Crowther & Woods Adventure** — released by its authors for free
  use and widely redistributed for nearly fifty years. Don Woods has
  consistently permitted non-commercial use and derivative work.
- **`adv350jg/` (Gillogly BSD port)** and **`adv-netbsd/`** — carry the
  **BSD licence**. `adv350jg/` predates the 1999 clause revision and so
  is 4-clause (including the advertising clause); the NetBSD revision
  is 3-clause. The notices are in the file headers and must be kept
  with any redistribution.
- **`advent-family/`** — assembled by the Quuxplusone/Advent project.
  Individual variants carry their own notices and were written by
  different authors across two decades; there is no single licence
  covering the directory. See `advent-family/README` and each
  variant's own files.

### This port

The Mac, Windows and Unix frontends, the shared libraries, the
generators under `tools/`, and the test suite are original work for
this project. They are derived from the BSD-licensed sources above and
should be treated as carrying the same terms — keep the upstream
notices.

The `glorkz`-derived tables in `shared/libadventurecore/advent_data.c`
are **generated from** the BSD-licensed data file and are not
independent work; they carry its licence.

## Regenerating from these

```sh
python3 tools/gen_world.py        # built-in world      <- reference/glorkz
python3 tools/gen_campaign2.py    # campaign 2 delta    <- reference/adv-netbsd/glorkz
python3 tools/gen_compliance.py   # ground-truth header + COMPLIANCE_REPORT.md
```

Swap in a different reference file and re-run; nothing is hand-copied,
which is the point.
