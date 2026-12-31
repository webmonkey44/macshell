# GNU nano, vendored

`src/` and `COPYING` are GNU nano, unmodified, redistributed under the
**GNU General Public License version 3**. `COPYING` is the full licence
text and must travel with this directory.

## Why it is here rather than fetched

The build is self-contained and works offline — which suits a
retrocomputing project better than one that reaches out to GitHub
mid-build. It also discharges the licence obligation by construction:
anyone given a disk image containing the nano binary is owed the
corresponding source, and here it is, in the same tree.

The earlier reasoning that nano was "too large to vendor" was inherited
from vim, where 17 MB is genuinely too much for something nothing
compiles. nano is 724 KB across 18 files. Checking the number is what
changed the decision.

## It is unmodified

The port modifies **zero lines**. `nano.c` is compiled with
`-Dmain=nano_main` so the Macintosh entry point can supply `main()`,
which is a compiler flag rather than an edit. Configuration lives in
`shared/libmaccompat/nano/config.h`, written by hand because autoconf
cannot probe a cross-compiler — its tests compile *and run* programs.

Updating to a newer nano is therefore a copy, not a merge.

## What this means for the rest of the project

nano is GPL-3. It links only `libmacscreen`, `libmaccurses`,
`libmaccompat` and `libmaclaunch` — all original to this project and
permissively licensed.

**It must never link `adventurecore`**, which is BSD 4-clause; that
licence's advertising clause is GPL-incompatible. Nothing does, and
nano has no reason to. Separate programs on one disk image is mere
aggregation, which the GPL explicitly permits.

See `../LICENCE-COMPATIBILITY.md` for the full reasoning.
