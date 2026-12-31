# libnativeui

The transcript widget the Mac frontends share: a scrolling ring of
wrapped lines with a scrollbar, drawn with plain QuickDraw. Used by
adventureNative, wumpNative, spirhuntNative and macshellNative.

## ANSI attributes

The widget honours the ANSI SGR escapes the shell emits. Two decisions
keep this cheap and safe:

**Attributes go to `TextFace()`, not to colour.** This is RetroConsole's
approach and it is the right one: bold, italic and underline are Font
Manager calls that work on a black-and-white Macintosh Plus, so styled
output stays readable on the oldest machine this project targets.

**Colour goes through `ForeColor()`** — *original* QuickDraw, present
since the 64K ROM. It is safe on a 68000 and simply draws black on a
1-bit screen. Nothing here touches Color QuickDraw, so nothing here can
raise an unimplemented trap.

### Cost

| | |
|---|---|
| Code added to the widget | **+214 bytes** |
| `shcolor.c` (the escape parser) | 918 bytes, already linked |
| **Extra RAM** | **0** |

Zero RAM because the escapes stay inline in the line buffer that
already exists, and are parsed at draw time. A line with no escapes
yields exactly one run, so unstyled output costs nothing extra. Line
measurement strips the escapes first, or a styled line would wrap many
characters early.

## Font, size and inverse video

`TV_SetFont(fontNum, size)`, `TV_SetInverse(on)` and their getters, so a
frontend can offer them from the menu bar. macshellNative wires them to
a **Font** menu — filled at run time with `AppendResMenu(..., 'FONT')`,
because hard-coding a font list would be wrong on any machine but the
author's — and a **View** menu with 9/10/12/14/18 point and *White on
Black*, both ticked to match the current state.

All three are widget state, not port state: the widget applies them
before every measurement and every draw. A frontend that also draws —
macshellNative draws its own prompt — therefore cannot leave the port in
the wrong font and corrupt the layout.

Inverse video uses `ForeColor`/`BackColor` with the classic white and
black constants, so it works on a 1-bit screen with no Color QuickDraw.
Two details that are easy to miss and are handled: `EraseRect` uses the
port's *back* colour, so inverting without setting it leaves white gaps
behind black rows; and text is drawn in `srcOr` mode so each run does
not paint a white box behind itself and undo the inversion.

**Reflow limitation, stated plainly:** changing font or size does *not*
re-wrap lines already in the buffer, for the same reason `TV_Resize`
does not — the widget stores lines already wrapped and no longer has the
original text to re-break. New output uses the new metrics; clearing the
transcript gives a uniform result.

Cost: **+396 bytes of code and 6 bytes of state**, measured.

## What was deliberately NOT taken from RetroConsole

RetroConsole is a terminal emulator; this is a transcript. The
expensive parts of the former are the parts the latter does not need:

- **A per-cell attribute grid.** RetroConsole stores an attributed
  character per screen cell. That is what makes arbitrary cursor
  addressing possible, and it is by far the largest cost. A transcript
  appends lines and never moves the cursor backwards.
- **Cursor addressing, save/restore, erase-in-display, erase-in-line,
  scroll regions.** All meaningless without the cell grid.
- **A blinking cursor.** TextEdit already provides one in the input
  field, which is where the caret belongs.

So the useful 5% was taken and the costly 95% left behind. If a future
program needs real cursor addressing, RetroConsole is the right tool
for it rather than growing this one.
