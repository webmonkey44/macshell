/*
 * x11_main.c -- native X11 frontend for the text games.
 *
 * Plain Xlib: no toolkit, no external dependencies beyond libX11
 * itself, which is present on every Linux/BSD/Unix desktop. It draws a
 * scrolling transcript with a scrollbar and a single-line input field,
 * mirroring the Mac native frontends.
 *
 * ON WAYLAND: this runs unmodified under XWayland, which every mainstream
 * Wayland compositor (Mutter, KWin, Sway, Weston) ships and enables by
 * default. A *natively* Wayland client is a genuinely different piece of
 * work -- wl_compositor plus the xdg-shell protocol, shared-memory
 * buffers, and your own glyph rasterisation, because Wayland has no
 * server-side text drawing at all. That is a separate backend rather
 * than a tweak to this one; see platform/README.md.
 *
 * The transcript deliberately reuses the same design as the Mac
 * transcript widget: a fixed ring of wrapped lines rather than one
 * growing buffer, so a long session cannot exhaust memory.
 *
 * Compiled once per game (see textgame.h).
 */

#include "textgame.h"
#include "shcolor.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX_LINES     600
#define MAX_LINE_LEN  256
#define TRIM_BATCH    (MAX_LINES / 5)
#define INPUT_MAX     255
#define SCROLLBAR_W   14
#define MARGIN        6

static Display *dpy;
static Window   win;
static GC       gc;
static XFontStruct *font;
static int      scrW = 720, scrH = 480;
static int      lineH, ascent;
/* One pixel per SGR colour, allocated once. On a display that cannot
 * give us a colour the X server returns the closest it has, which on a
 * mono display is black -- exactly the graceful degradation we want. */
static unsigned long gPix[8];
static int      gHaveColour;

static char gLines[MAX_LINES][MAX_LINE_LEN];
static int  gCount, gScrollTop;
static char gInput[INPUT_MAX + 1];
static int  gInputLen;
static int  gHistPos;      /* 0 = editing a fresh line, N = N back */

/* ---- transcript ---- */

static int visible_lines(void) {
    int h = (scrH - 2 * MARGIN - lineH - 8) / lineH;
    return h > 0 ? h : 1;
}

static void add_line(const char *s) {
    if (gCount >= MAX_LINES) {
        memmove(gLines, gLines[TRIM_BATCH],
                (size_t)(MAX_LINES - TRIM_BATCH) * MAX_LINE_LEN);
        gCount -= TRIM_BATCH;
        gScrollTop -= TRIM_BATCH;
        if (gScrollTop < 0) gScrollTop = 0;
    }
    strncpy(gLines[gCount], s, MAX_LINE_LEN - 1);
    gLines[gCount][MAX_LINE_LEN - 1] = '\0';
    gCount++;
}

/* Greedy word wrap measured with the real font, not a guessed
 * characters-per-line figure. */
/* Measures a string as it will LOOK, i.e. with escape sequences
 * removed. Wrapping on the raw bytes would break coloured lines many
 * characters early, since the escapes are invisible. */
static int visible_width(const char *s, int len) {
    char tmp[MAX_LINE_LEN];
    int n = len < MAX_LINE_LEN - 1 ? len : MAX_LINE_LEN - 1;
    memcpy(tmp, s, (size_t)n);
    tmp[n] = '\0';
    n = shc_strip(tmp);
    return XTextWidth(font, tmp, n);
}

static void wrap_add(const char *seg) {
    int maxw = scrW - 2 * MARGIN - SCROLLBAR_W - 4;
    char line[MAX_LINE_LEN];
    int len = 0;
    const char *p = seg;

    if (!*seg) { add_line(""); return; }
    line[0] = '\0';
    while (*p) {
        const char *ws = p;
        int wl;
        while (*p && *p != ' ') p++;
        while (*p == ' ') p++;
        wl = (int)(p - ws);
        if (wl >= MAX_LINE_LEN - 1) wl = MAX_LINE_LEN - 2;
        if (len == 0) {
            memcpy(line, ws, (size_t)wl); len = wl; line[len] = '\0';
            continue;
        }
        {
            char trial[MAX_LINE_LEN];
            int tl = len + wl;
            if (tl >= MAX_LINE_LEN) tl = MAX_LINE_LEN - 1;
            memcpy(trial, line, (size_t)len);
            memcpy(trial + len, ws, (size_t)(tl - len));
            trial[tl] = '\0';
            if (visible_width(trial, tl) <= maxw) {
                memcpy(line, trial, (size_t)tl + 1); len = tl;
            } else {
                add_line(line);
                memcpy(line, ws, (size_t)wl); len = wl; line[len] = '\0';
            }
        }
    }
    add_line(line);
}

static void scroll_to_bottom(void) {
    gScrollTop = gCount - visible_lines();
    if (gScrollTop < 0) gScrollTop = 0;
}

void tg_out_puts(const char *s) {
    char buf[2048];
    char *start, *q;
    strncpy(buf, s, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    start = buf;
    for (q = buf; ; q++) {
        if (*q == '\n' || *q == '\r' || *q == '\0') {
            char save = *q;
            *q = '\0';
            wrap_add(start);
            if (!save) break;
            start = q + 1;
        }
    }
    scroll_to_bottom();
}

void tg_out_printf(const char *fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsprintf(buf, fmt, ap);
    va_end(ap);
    tg_out_puts(buf);
}

/* ---- drawing ---- */

/* SGR -> palette slot. Anything unrecognised falls back to the normal
 * foreground, so an unexpected sequence never makes text invisible. */
static unsigned long pix_for(int sgr) {
    switch (sgr) {
        case SHC_RED:     return gPix[2];
        case SHC_GREEN:   return gPix[3];
        case SHC_YELLOW:  return gPix[4];
        case SHC_BLUE:    return gPix[5];
        case SHC_MAGENTA: return gPix[6];
        case SHC_CYAN:    return gPix[7];
        default:          return gPix[0];
    }
}

/* Draws one stored line as a sequence of coloured runs. Returns the x
 * position reached, so the caller need not measure anything. */
static void draw_line(int x, int y, const char *line) {
    const char *p = line, *run;
    int sgr = SHC_RESET, len;
    if (!gHaveColour) {
        /* No usable colour map: strip rather than draw escape bytes. */
        char tmp[MAX_LINE_LEN];
        strncpy(tmp, line, sizeof(tmp) - 1);
        tmp[sizeof(tmp) - 1] = '\0';
        shc_strip(tmp);
        XDrawString(dpy, win, gc, x, y, tmp, (int)strlen(tmp));
        return;
    }
    while ((run = shc_next_run(&p, &sgr, &len)) != NULL) {
        XSetForeground(dpy, gc, pix_for(sgr));
        XDrawString(dpy, win, gc, x, y, run, len);
        x += XTextWidth(font, run, len);
    }
    XSetForeground(dpy, gc, gPix[0]);
}

static void draw(void) {
    int i, vis = visible_lines();
    int inputY = scrH - MARGIN - lineH;

    XClearWindow(dpy, win);

    for (i = 0; i < vis; i++) {
        int idx = gScrollTop + i;
        if (idx >= gCount) break;
        draw_line(MARGIN, MARGIN + ascent + i * lineH, gLines[idx]);
    }

    /* input box */
    XDrawRectangle(dpy, win, gc, MARGIN - 2, inputY - 2,
                   scrW - 2 * MARGIN + 2, lineH + 4);
    {
        /* Build from gInputLen rather than treating gInput as a C
         * string. gInput is a length-counted buffer: clearing the line
         * sets gInputLen to 0 but leaves the old characters in place,
         * and backspace just decrements. Printing it with %s therefore
         * drew whatever was there before -- the reported "input box
         * does not clear after a command". */
        char shown[INPUT_MAX + 96];
        const char *pr = tg_game.prompt ? tg_game.prompt() : "> ";
        int pl = (int)strlen(pr), n = gInputLen;
        if (pl > 80) { pr += pl - 80; pl = 80; }   /* keep the tail */
        if (n > INPUT_MAX) n = INPUT_MAX;
        memcpy(shown, pr, (size_t)pl);
        memcpy(shown + pl, gInput, (size_t)n);
        shown[pl + n] = '\0';
        XDrawString(dpy, win, gc, MARGIN + 2, inputY + ascent,
                    shown, pl + n);
    }

    /* scrollbar: track, then a thumb sized by the visible fraction */
    {
        int trackX = scrW - MARGIN - SCROLLBAR_W;
        int trackY = MARGIN, trackH = inputY - 2 * MARGIN - 4;
        int maxScroll = gCount - vis;
        XDrawRectangle(dpy, win, gc, trackX, trackY, SCROLLBAR_W, trackH);
        if (maxScroll > 0 && trackH > 8) {
            int thumbH = trackH * vis / gCount;
            int thumbY;
            if (thumbH < 8) thumbH = 8;
            thumbY = trackY + (trackH - thumbH) * gScrollTop / maxScroll;
            XFillRectangle(dpy, win, gc, trackX + 2, thumbY,
                           SCROLLBAR_W - 3, thumbH);
        }
    }
    XFlush(dpy);
}

/* ---- input ---- */

static int submit_line(void) {
    int cont;
    char echo[INPUT_MAX + 8];

    gInput[gInputLen] = '\0';
    sprintf(echo, "> %s", gInput);
    tg_out_puts("");
    tg_out_puts(echo);

    if (tg_supports_save() && strcmp(gInput, "save") == 0) {
        tg_out_puts(tg_save(tg_game.saveFile) ? "Game saved."
                                              : "Could not save.");
        gInputLen = 0; gInput[0] = '\0'; return 1;
    }
    if (tg_supports_save() && strcmp(gInput, "restore") == 0) {
        tg_out_puts(tg_restore(tg_game.saveFile) ? "Game restored."
                                                 : "No saved game found.");
        gInputLen = 0; gInput[0] = '\0'; return 1;
    }

    cont = tg_game.feed(gInput);
    gInputLen = 0;
    gInput[0] = '\0';
    gHistPos = 0;
    if (!cont) {
        tg_out_puts("");
        tg_out_puts("--- game over; press Return to play again, or close the window ---");
    }
    return cont;
}

#ifdef TG_GAME_SHELL
#include "shell.h"
/* Mid-script `read` in a GUI: pump a NESTED event loop until Return,
 * so the window keeps redrawing and the script executor does not have
 * to become resumable. Escape aborts the read, which makes `read`
 * fail the way end-of-input does on Unix. */
static void x11_clear(void) { gCount = 0; gScrollTop = 0; draw(); }

static int x11_reader(char *out, int cap) {
    XEvent ev;
    gInputLen = 0;
    gInput[0] = '\0';
    draw();
    for (;;) {
        XNextEvent(dpy, &ev);
        if (ev.type == Expose || ev.type == ConfigureNotify) { draw(); continue; }
        if (ev.type != KeyPress) continue;
        {
            char b[16];
            KeySym ks;
            int n = XLookupString(&ev.xkey, b, sizeof(b), &ks, NULL);
            if (ks == XK_Return || ks == XK_KP_Enter) {
                gInput[gInputLen] = '\0';
                strncpy(out, gInput, (size_t)cap - 1);
                out[cap - 1] = '\0';
                gInputLen = 0; gInput[0] = '\0';
                draw();
                return 1;
            }
            if (ks == XK_Escape) { gInputLen = 0; gInput[0] = '\0'; draw(); return 0; }
            if (ks == XK_BackSpace) {
                if (gInputLen > 0) gInputLen--;
                gInput[gInputLen] = '\0';
                draw();
                continue;
            }
            if (n == 1 && b[0] >= ' ' && b[0] < 127 && gInputLen < INPUT_MAX) {
                gInput[gInputLen++] = b[0];
                gInput[gInputLen] = '\0';
                draw();
            }
        }
    }
}
#endif

int main(int argc, char **argv) {
    XEvent ev;
    int screen, playing = 1, awaitingRestart = 0;

    (void)argc; (void)argv;
    srand((unsigned)time(NULL));

    dpy = XOpenDisplay(NULL);
    if (!dpy) {
        fprintf(stderr, "%s: cannot open display (is DISPLAY set?)\n",
                tg_game.name);
        return 1;
    }
    screen = DefaultScreen(dpy);

    font = XLoadQueryFont(dpy, "fixed");
    if (!font) {
        fprintf(stderr, "%s: cannot load the 'fixed' font\n", tg_game.name);
        return 1;
    }
    ascent = font->ascent;
    lineH  = font->ascent + font->descent + 2;

    win = XCreateSimpleWindow(dpy, RootWindow(dpy, screen), 0, 0,
                              (unsigned)scrW, (unsigned)scrH, 1,
                              BlackPixel(dpy, screen), WhitePixel(dpy, screen));
    XStoreName(dpy, win, tg_game.name);
    XSelectInput(dpy, win, ExposureMask | KeyPressMask | StructureNotifyMask |
                           ButtonPressMask);
    {   /* Allocate the palette. If the display has no colour map we
         * simply leave gHaveColour clear and draw everything in the
         * foreground colour. */
        static const char *names[8] = {
            "black", "black", "red", "green",
            "yellow", "blue", "magenta", "cyan"
        };
        Colormap cmap = DefaultColormap(dpy, screen);
        XColor c, e;
        int i, ok = 1;
        for (i = 0; i < 8; i++) {
            if (XAllocNamedColor(dpy, cmap, names[i], &c, &e)) gPix[i] = c.pixel;
            else { gPix[i] = BlackPixel(dpy, screen); ok = 0; }
        }
        gHaveColour = ok;
    }
    gc = XCreateGC(dpy, win, 0, NULL);
    XSetFont(dpy, gc, font->fid);
    XSetForeground(dpy, gc, BlackPixel(dpy, screen));
    XMapWindow(dpy, win);

#ifdef TG_GAME_SHELL
    sh_set_reader(x11_reader);
    sh_set_clear(x11_clear);
#endif
    tg_game.reset();
    /* A GUI has no command line the player might have read a README
     * on, so lay out the campaigns and the commands up front. */
    tg_print_intro(
        "Keys:  F1 this list      F2 new game\n"
        "       F3 save           F4 restore\n"
        "       F5 list campaigns Ctrl+1..9 switch campaign\n"
        "       F9 run tests      Esc quit");

    for (;;) {
        XNextEvent(dpy, &ev);
        switch (ev.type) {
        case Expose:
            draw();
            break;
        case ConfigureNotify:
            scrW = ev.xconfigure.width;
            scrH = ev.xconfigure.height;
            scroll_to_bottom();
            draw();
            break;
        case ButtonPress:
            /* wheel up / down scroll the transcript */
            if (ev.xbutton.button == 4) gScrollTop -= 3;
            else if (ev.xbutton.button == 5) gScrollTop += 3;
            if (gScrollTop < 0) gScrollTop = 0;
            if (gScrollTop > gCount - visible_lines())
                gScrollTop = gCount - visible_lines();
            if (gScrollTop < 0) gScrollTop = 0;
            draw();
            break;
        case KeyPress: {
            char buf[16];
            KeySym ks;
            int n = XLookupString(&ev.xkey, buf, sizeof(buf), &ks, NULL);

            if (ks == XK_Escape) goto done;

            /* X11 has no menu bar of its own -- drawing one would mean
             * writing a whole popup-menu widget in raw Xlib -- so the
             * Mac build's menus are reached by function key here, and
             * F1 lists them. The typed "menu", "campaigns", "campaign
             * <n>" and "test" commands from the console build also
             * work, since they are handled before the game sees them. */
            if (ks == XK_F1) {
                tg_print_intro(
                    "Keys:  F1 this list      F2 new game\n"
                    "       F3 save           F4 restore\n"
                    "       F5 list campaigns Ctrl+1..9 switch campaign\n"
                    "       F9 run tests      Esc quit");
                draw(); break;
            }
            if (ks == XK_F2) {
                gCount = 0; gScrollTop = 0; gInputLen = 0; gInput[0] = '\0';
                tg_game.reset(); awaitingRestart = 0; playing = 1;
                draw(); break;
            }
            if (ks == XK_F3 && tg_supports_save()) {
                tg_out_puts(tg_save(tg_game.saveFile) ? "Game saved."
                                                      : "Could not save.");
                draw(); break;
            }
            if (ks == XK_F4 && tg_supports_save()) {
                tg_out_puts(tg_restore(tg_game.saveFile) ? "Game restored."
                                                         : "No saved game found.");
                draw(); break;
            }
            if (ks == XK_F5 && tg_campaign_count() > 1) {
                int i;
                char buf[128];
                tg_out_puts("");
                for (i = 0; i < tg_campaign_count(); i++) {
                    sprintf(buf, "  Ctrl+%d%s %s%s", i + 1,
                            i == tg_campaign_current() ? " *" : "  ",
                            tg_campaign_name(i),
                            tg_campaign_available(i) ? "" : "   (data file missing)");
                    tg_out_puts(buf);
                }
                draw(); break;
            }
            if (ks == XK_F9 && tg_testing_enabled()) {
                tg_run_all_tests(); draw(); break;
            }
            if ((ev.xkey.state & ControlMask) && ks >= XK_1 && ks <= XK_9 &&
                tg_campaign_count() > 1) {
                int which = (int)(ks - XK_1);
                char buf[160];
                if (which < tg_campaign_count() && which != tg_campaign_current()) {
                    if (tg_campaign_select(which)) {
                        sprintf(buf, "Campaign: %s", tg_campaign_name(which));
                        tg_out_puts(""); tg_out_puts(buf);
                        playing = 1; awaitingRestart = 0;
                    } else {
                        sprintf(buf, "Could not start %s: %s",
                                tg_campaign_name(which),
                                tg_campaign_error() ? tg_campaign_error()
                                                    : "campaign data unavailable");
                        tg_out_puts(buf);
                    }
                }
                draw(); break;
            }
            if (ks == XK_Return || ks == XK_KP_Enter) {
                if (awaitingRestart) {
                    gCount = 0; gScrollTop = 0; gInputLen = 0; gInput[0] = '\0';
                    tg_game.reset();
                    awaitingRestart = 0; playing = 1;
                } else if (playing) {
                    playing = submit_line();
                    if (!playing) awaitingRestart = 1;
                }
                draw();
                break;
            }
            /* Up and down walk the app's history, if it has one. The
             * recalled line replaces the input buffer, which is what
             * a terminal does. */
            if ((ks == XK_Up || ks == XK_Down) && tg_game.history) {
                const char *h;
                int want = (ks == XK_Up) ? gHistPos + 1 : gHistPos - 1;
                if (want < 0) want = 0;
                if (want == 0) {
                    gHistPos = 0; gInputLen = 0; gInput[0] = '\0';
                    draw(); break;
                }
                h = tg_game.history(want);
                if (h) {
                    gHistPos = want;
                    strncpy(gInput, h, INPUT_MAX);
                    gInput[INPUT_MAX] = '\0';
                    gInputLen = (int)strlen(gInput);
                }
                draw(); break;
            }

            if (ks == XK_BackSpace) {
                if (gInputLen > 0) gInputLen--;
                gInput[gInputLen] = '\0';
                draw();
                break;
            }
            if (n == 1 && buf[0] >= ' ' && buf[0] < 127 && gInputLen < INPUT_MAX) {
                gInput[gInputLen++] = buf[0];
                gInput[gInputLen] = '\0';
                gHistPos = 0;      /* editing starts a fresh line */
                draw();
            }
            break;
        }
        default:
            break;
        }
    }
done:
    XFreeGC(dpy, gc);
    XCloseDisplay(dpy);
    return 0;
}
