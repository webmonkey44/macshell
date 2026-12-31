#!/usr/bin/env python3
"""
make-docs.py -- build the project's reference PDFs.

TWO DOCUMENTS, because they have two audiences and two licences:

    macshell-reference.pdf   the shell: its data files and its own
                             documentation
    nano-reference.pdf       the nano port: how it was done, what it
                             needed, and the GPL it ships under

They are kept apart rather than bound together for the same reason the
programs are: nano is GPL-3.0 and macshell is not. A single document
describing both invites the assumption that they are one work. See
LICENCE-COMPATIBILITY.md, which is itself included in the nano one.

WHY A PDF WRITER RATHER THAN A TOOL. groff and ps2pdf are on this
machine, pandoc and LaTeX are not, and a build step that works only
where somebody happened to install the right converter is a build step
that quietly stops producing output. This writes the PDF itself: no
dependency beyond Python 3, which means the documentation is generated
wherever the project is built.

It is deliberately a SMALL subset of PDF -- Courier from the base-14
fonts so nothing has to be embedded, one content stream per page, no
compression. The file is larger than it needs to be and completely
inspectable, which for build output is the right trade.

WHAT IT COVERS. Everything macshell reads at run time and nothing else:

    manpages.json    the manual pages
    macprompts.json  the prompt styles
    macmodels.json   the Macintosh model table

Each is read the same way macshell reads it, so a page that renders
here is a page that exists there.

WHAT IS DELIBERATELY LEFT OUT. `description of common library.txt` and
`howToLogExtract.txt` look like documentation from their names and are
not: the first is a pasted assistant transcript, the second a pasted
terminal session. Neither belongs in a reference, and folding them in
because they had a .txt extension would have made the document worse.
"""

import json, os, sys, time

PAGE_W, PAGE_H = 612, 792          # US Letter, in points
MARGIN_X, MARGIN_TOP = 54, 54
LINE_H = 11.5
BODY_SIZE, HEAD_SIZE = 9, 13
LINES_PER_PAGE = int((PAGE_H - MARGIN_TOP - 60) / LINE_H)
WRAP = 92                           # Courier 9pt fits comfortably


# ---- text helpers ---------------------------------------------------

# The data files are Mac Roman in places -- \311 is an ellipsis, \325 a
# curly apostrophe. A PDF using WinAnsi would render those as something
# else entirely, so they are folded to ASCII rather than mangled.
MAC_ROMAN_FIXUPS = {
    "…": "...", "’": "'", "‘": "'",
    "“": '"',   "”": '"', "–": "-", "—": "--",
    "\xd0": "-",     "\xc9": "...",
}

def to_ascii(s):
    for a, b in MAC_ROMAN_FIXUPS.items():
        s = s.replace(a, b)
    return "".join(c if 32 <= ord(c) < 127 else "?" for c in s)

def esc(s):
    return s.replace("\\", r"\\").replace("(", r"\(").replace(")", r"\)")

def wrap(s, width=WRAP):
    """Wraps while PRESERVING LEADING INDENT, because these are manual
    pages and the indentation carries meaning."""
    s = s.rstrip()
    if len(s) <= width:
        return [s]
    indent = len(s) - len(s.lstrip())
    pad = " " * (indent + 2)
    out, cur = [], s[:indent]
    for word in s.split():
        trial = (cur + " " + word) if cur.strip() else (cur + word)
        if len(trial) > width and cur.strip():
            out.append(cur.rstrip()); cur = pad + word
        else:
            cur = trial
    if cur.strip():
        out.append(cur.rstrip())
    return out


# ---- the document model ---------------------------------------------

class Doc:
    """Lines are collected first and paginated second, so a heading can
    be kept with the text under it and the contents can know real page
    numbers."""

    def __init__(self):
        self.pages = [[]]           # each page: list of (kind, text)
        self.toc = []               # (title, page number, level)

    def _page(self):
        return self.pages[-1]

    def newpage(self):
        if self._page():
            self.pages.append([])

    def room(self, n):
        return len(self._page()) + n <= LINES_PER_PAGE

    def line(self, text="", kind="body"):
        if len(self._page()) >= LINES_PER_PAGE:
            self.pages.append([])
        self._page().append((kind, text))

    def heading(self, title, level=1, toc=True):
        # A heading with nothing under it at the foot of a page is worse
        # than a page break, so it takes four lines with it.
        if not self.room(5):
            self.newpage()
        if toc:
            self.toc.append((title, len(self.pages), level))
        if self._page():
            self.line()
        self.line(title, "head1" if level == 1 else "head2")
        self.line()

    def body(self, text):
        for ln in wrap(to_ascii(text)):
            self.line(ln)


# ---- PDF output -----------------------------------------------------

def build_pdf(doc, title):
    objs = ["", ]                   # 1-based; objs[0] unused
    def add(s):
        objs.append(s); return len(objs) - 1

    font_body = add("<< /Type /Font /Subtype /Type1 /BaseFont /Courier "
                    "/Encoding /WinAnsiEncoding >>")
    font_bold = add("<< /Type /Font /Subtype /Type1 /BaseFont /Courier-Bold "
                    "/Encoding /WinAnsiEncoding >>")

    page_ids, total = [], len(doc.pages)
    for n, page in enumerate(doc.pages, 1):
        parts, y = [], PAGE_H - MARGIN_TOP
        for kind, text in page:
            if text:
                size = HEAD_SIZE if kind.startswith("head") else BODY_SIZE
                font = "/F2" if kind.startswith("head") else "/F1"
                parts.append(f"BT {font} {size} Tf {MARGIN_X} {y:.1f} Td "
                             f"({esc(to_ascii(text))}) Tj ET")
            y -= LINE_H
        # A footer, so a printed page can be found again.
        foot = f"macshell reference    page {n} of {total}"
        parts.append(f"BT /F1 7 Tf {MARGIN_X} 36 Td ({esc(foot)}) Tj ET")
        stream = "\n".join(parts)
        cid = add(f"<< /Length {len(stream)} >>\nstream\n{stream}\nendstream")
        page_ids.append((cid, None))

    pages_obj = len(objs) + len(page_ids)      # reserved below
    real_page_ids = []
    for cid, _ in page_ids:
        pid = add(f"<< /Type /Page /Parent {pages_obj} /MediaBox "
                  f"[0 0 {PAGE_W} {PAGE_H}] /Resources << /Font << "
                  f"/F1 {font_body} 0 R /F2 {font_bold} 0 R >> >> "
                  f"/Contents {cid} 0 R >>")
        real_page_ids.append(pid)
    # Fix the /Font references, which need "N 0 R" form.
    for i, pid in enumerate(real_page_ids):
        objs[pid] = objs[pid].replace(f"/F1 {font_body} 0 R",
                                      f"/F1 {font_body} 0 R")
    kids = " ".join(f"{p} 0 R" for p in real_page_ids)
    pages_id = add(f"<< /Type /Pages /Kids [{kids}] /Count {len(real_page_ids)} >>")
    for pid in real_page_ids:
        objs[pid] = objs[pid].replace(f"/Parent {pages_obj}",
                                      f"/Parent {pages_id} 0 R")
    info = add(f"<< /Title ({esc(title)}) /Producer (bsd2mac make-json-docs) >>")
    root = add(f"<< /Type /Catalog /Pages {pages_id} 0 R >>")

    out, offsets = bytearray(b"%PDF-1.4\n"), [0]
    for i in range(1, len(objs)):
        offsets.append(len(out))
        out += f"{i} 0 obj\n{objs[i]}\nendobj\n".encode("latin-1")
    xref = len(out)
    out += f"xref\n0 {len(objs)}\n".encode()
    out += b"0000000000 65535 f \n"
    for i in range(1, len(objs)):
        out += f"{offsets[i]:010d} 00000 n \n".encode()
    out += (f"trailer\n<< /Size {len(objs)} /Root {root} 0 R "
            f"/Info {info} 0 R >>\nstartxref\n{xref}\n%%EOF\n").encode()
    return bytes(out)


# ---- prose documents -----------------------------------------------

def add_markdown(doc, path, toc_title=None):
    """Renders a Markdown file almost VERBATIM, and on purpose.

    These files are written as readable plain text already -- hand
    wrapped, with aligned tables and indented code. A real Markdown
    renderer would reflow all of that and make it worse. So only the
    headings are interpreted, because the contents needs them; every
    other line is passed through, wrapped only if it is too wide to fit.
    """
    if not os.path.exists(path):
        return 0

    doc.newpage()
    lines = open(path, encoding="utf-8", errors="replace").read().split("\n")

    # The file's own first heading names it better than a filename does.
    first = next((l for l in lines if l.startswith("# ")), None)
    doc.heading(toc_title or (first[2:].strip() if first else
                              os.path.basename(path)), 1)
    doc.body("From " + path)
    doc.line()

    in_fence = False
    for raw in lines:
        ln = raw.rstrip()
        if ln.startswith("```"):
            in_fence = not in_fence
            doc.line()
            continue
        if in_fence:
            # Verbatim, truncated rather than wrapped: a wrapped line of
            # code is a lie about what the code says.
            doc.line("    " + to_ascii(ln)[:WRAP - 4])
            continue
        if ln.startswith("#"):
            n = len(ln) - len(ln.lstrip("#"))
            title = ln[n:].strip()
            if title and title != (first[2:].strip() if first else None):
                doc.heading(title, 2 if n <= 2 else 3, toc=(n <= 2))
            continue
        if not ln:
            doc.line()
            continue
        # A table row or an indented block keeps its shape.
        if ln.lstrip().startswith("|") or raw.startswith("    "):
            doc.line("  " + to_ascii(ln)[:WRAP - 2])
        else:
            doc.body(ln)
    return 1


def add_plaintext(doc, path, title, note=None):
    """A plain text file, passed through unchanged. Used for the licence,
    where altering so much as the wrapping would be inappropriate."""
    if not os.path.exists(path):
        return 0
    doc.newpage()
    doc.heading(title, 1)
    if note:
        doc.body(note)
        doc.line()
    for raw in open(path, encoding="utf-8", errors="replace"):
        ln = raw.rstrip()
        doc.line(to_ascii(ln)[:WRAP] if ln else "")
    return 1


# ---- the content ----------------------------------------------------

def add_manpages(doc, path):
    d = json.load(open(path, encoding="utf-8"))
    doc.heading("COMMANDS AND MANUAL PAGES", 1)
    doc.body("From manpages.json. macshell reads the same file at run "
             "time, so a page here is a page `man` will show.")
    doc.line()
    names = sorted(p["name"] for p in d["pages"])
    doc.body("Pages: " + ", ".join(names))
    doc.line()
    aliases = d.get("aliases", {})
    if aliases:
        doc.body("Also reachable as: " +
                 ", ".join(f"{a} -> {t}" for a, t in sorted(aliases.items())))
    for p in sorted(d["pages"], key=lambda x: x["name"]):
        doc.newpage()
        doc.heading(f"{p['name']} - {p.get('summary','')}", 2)
        for ln in p["body"]:
            doc.body(ln) if ln else doc.line()
    return len(d["pages"]), len(aliases)


# macprompts.json is DELIBERATELY NOT STRICT JSON, and must be read the
# way macshell reads it.
#
# Its values are taken verbatim, so a prompt contains \w and \e -- which
# are not valid JSON escapes. commands.c scans the file a line at a time
# with strstr rather than parsing it, for exactly that reason, and the
# file says so in its own header. json.load() refuses it, correctly.
#
# So this mirrors pf_field() in commands.c: find "key": and take the
# bytes between the next pair of quotes, unchanged.
def scan_field(line, key):
    pat = '"%s":' % key
    i = line.find(pat)
    if i < 0:
        return None
    i += len(pat)
    while i < len(line) and line[i] == " ":
        i += 1
    if i >= len(line) or line[i] != '"':
        return None
    i += 1
    j = line.find('"', i)
    return line[i:j] if j > i - 1 else None


def scan_prompts(path):
    """Returns (header notes, prompt rows), scanned not parsed."""
    notes, rows = [], []
    for line in open(path, encoding="utf-8", errors="replace"):
        name = scan_field(line, "name")
        if name is not None:
            rows.append((name, scan_field(line, "ps1") or "",
                         scan_field(line, "note") or ""))
            continue
        stripped = line.strip()
        if stripped.startswith('"_'):
            k = stripped[2:stripped.find('"', 2)] if '"' in stripped[2:] else ""
            v = scan_field(line, "_" + k)
            if k and v:
                notes.append((k, v))
    return notes, rows


def add_prompts(doc, path):
    notes, rows = scan_prompts(path)
    doc.newpage()
    doc.heading("PROMPT STYLES", 1)
    doc.body("From macprompts.json, offered by the `prompt` command. The "
             "PS1 text is shown exactly as stored -- it is taken verbatim, "
             "so \\u here means the shell's \\u and not a JSON escape.")
    doc.line()
    for k, v in notes:
        doc.body(f"{k}: {v}")
        doc.line()
    doc.line(f"{'NAME':<12}{'PS1':<34}NOTE", "head2")
    for name, ps1, note in rows:
        doc.body(f"{name:<12}{ps1:<34}{note}")
    return len(rows)


def add_models(doc, path):
    d = json.load(open(path, encoding="utf-8"))
    doc.newpage()
    doc.heading("MACINTOSH MODELS AND PROCESSORS", 1)
    doc.body("From macmodels.json, consulted by `fastfetch` to name the "
             "machine it is running on. Edit the file to add a model; no "
             "rebuild is needed.")
    doc.line()
    count = 0
    for key, rows in d.items():
        if key.startswith("_") or not isinstance(rows, list):
            continue
        doc.heading(key, 2)
        # The keys present vary by table, so the columns are taken from
        # the data rather than assumed.
        cols = []
        for r in rows:
            for k in r:
                if k not in cols:
                    cols.append(k)
        doc.line("".join(f"{c:<16}" for c in cols), "head2")
        for r in rows:
            doc.body("".join(f"{str(r.get(c,'')):<16}" for c in cols))
            count += 1
    return count


def emit(out_path, title, blurb, sections):
    """Lays out one document. `sections` are callables taking a Doc."""
    body = Doc()
    counts = []
    for fn in sections:
        r = fn(body)
        if r:
            counts.append(r)
    if not body.pages or not body.pages[0]:
        return None

    cover = Doc()
    cover.line(title, "head1")
    cover.line()
    cover.body("Generated on " + time.strftime("%Y-%m-%d") + " by "
               "tools/make-docs.py.")
    cover.line()
    for para in blurb:
        cover.body(para)
        cover.line()

    # The contents length and the page numbers depend on each other, so
    # this converges rather than guesses.
    ntoc = 1
    for _ in range(4):
        toc = Doc()
        toc.line("CONTENTS", "head1")
        toc.line()
        offset = len(cover.pages) + ntoc
        for t, page, level in body.toc:
            indent = "    " if level > 1 else ""
            toc.line(f"{indent}{to_ascii(t)[:74]:<76}{page + offset}")
        if len(toc.pages) == ntoc:
            break
        ntoc = len(toc.pages)

    doc = Doc()
    doc.pages = cover.pages + toc.pages + body.pages
    os.makedirs(os.path.dirname(out_path) or ".", exist_ok=True)
    open(out_path, "wb").write(build_pdf(doc, title))
    return len(doc.pages)


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    outdir = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "build")
    if outdir.lower().endswith(".pdf"):          # a path was given
        outdir = os.path.dirname(outdir)
    J = lambda *p: os.path.join(root, *p)
    # The JSON lives with the code that reads it, in shared/libmacshell.
    D = lambda name: J("shared", "libmacshell", name)
    stats = {}

    # ---- macshell ---------------------------------------------------
    def mp(d):
        stats["pages"], stats["aliases"] = add_manpages(d, D("manpages.json"))
        return 1
    def pr(d):
        stats["prompts"] = add_prompts(d, D("macprompts.json")); return 1
    def md(d):
        stats["models"] = add_models(d, D("macmodels.json")); return 1

    n = emit(os.path.join(outdir, "macshell-reference.pdf"),
             "macshell reference",
             ["Everything the shell reads at run time, plus its own "
              "documentation. The manual pages, prompt styles and model "
              "table are read back out of the JSON that ships beside the "
              "application, so this cannot describe a command the shell "
              "does not have -- or miss one it does.",
              "macprompts.json is scanned rather than parsed: its values "
              "are taken verbatim and contain backslash escapes that are "
              "not valid JSON. This reads it the same way the shell does.",
              "The nano port is documented separately, in "
              "nano-reference.pdf. They are kept apart because nano is "
              "GPL-3.0 and this is not."],
             [mp, pr, md,
              lambda d: add_markdown(d, J("shared/libmacshell/README.md")),
              lambda d: add_markdown(d, J("shared/libnativeui/README.md")),
              lambda d: add_markdown(d, J("platform/README.md"))])
    if n:
        print(f"make-docs: macshell-reference.pdf ({n} pages; "
              f"{stats.get('pages',0)} manual pages, "
              f"{stats.get('aliases',0)} aliases, "
              f"{stats.get('prompts',0)} prompt styles, "
              f"{stats.get('models',0)} model rows)")

    # ---- nano -------------------------------------------------------
    E = "tools/reference/editors"
    n2 = emit(os.path.join(outdir, "nano-reference.pdf"),
              "GNU nano for Classic Mac OS",
              ["How nano was ported, what had to be built underneath it, "
               "and the licence it ships under.",
               "The port modifies ZERO lines of nano's own source: its "
               "main() is renamed on the compiler command line and the "
               "Macintosh entry point supplies the real one. Everything "
               "else is in the layers described here.",
               "nano is GPL-3.0. The full licence is reproduced at the "
               "end, which is a condition of distributing it. macshell "
               "and the games are separate works under their own terms "
               "and are documented separately."],
              [lambda d: add_markdown(d, J(E, "NANO-PORT-PLAN.md")),
               lambda d: add_markdown(d, J(E, "ASSESSMENT.md")),
               lambda d: add_markdown(d, J(E, "LICENCE-COMPATIBILITY.md")),
               lambda d: add_markdown(d, J("shared/libmaccompat/posix/README.md")),
               lambda d: add_markdown(d, J("shared/libmaclaunch/USAGE.md")),
               lambda d: add_plaintext(d, J(E, "nano-COPYING.txt"),
                                       "GNU GENERAL PUBLIC LICENSE",
                                       "Reproduced verbatim. Distributing "
                                       "nano requires it, and altering even "
                                       "the wrapping of a licence would be "
                                       "inappropriate.")])
    if n2:
        print(f"make-docs: nano-reference.pdf ({n2} pages)")

    return 0 if (n or n2) else 1


if __name__ == "__main__":
    sys.exit(main())
