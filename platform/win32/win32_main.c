/*
 * win32_main.c -- native Win32 frontend for the text games.
 *
 * Plain Win32 API: no MFC, no .NET, no external toolkit. It uses only
 * calls present in Windows 95/NT4 and later, so the binaries run on
 * Windows XP through 11. Built with mingw-w64; the 32-bit toolchain
 * (i686-w64-mingw32) is the one to use if XP support matters, since
 * 64-bit XP is vanishingly rare.
 *
 * The layout mirrors the Mac and X11 frontends: a scrolling transcript
 * built from a fixed ring of wrapped lines, with a standard scrollbar,
 * over a single-line input field.
 *
 * 32-BIT AND 64-BIT, XP AND LATER
 * -------------------------------
 * Both are built. The APIs used here all date from Windows 95/NT4, so
 * the limiting factor is not the code but the PE header: mingw-w64
 * defaults to a subsystem version that XP refuses to load with "not a
 * valid Win32 application". The toolchain files therefore pin it
 * explicitly --
 *     32-bit  subsystem 5.1  (Windows XP)
 *     64-bit  subsystem 5.2  (Windows XP Professional x64, which is
 *                             built on the Server 2003 kernel and so
 *                             reports 5.2, not 5.1)
 * -- and set _WIN32_WINNT to match. Getting that wrong is the usual
 * reason a mingw binary runs on Windows 7 but not on XP.
 *
 * The int-to-handle casts below go through UINT_PTR so they are
 * correct in both word sizes.
 *
 * ---------------------------------------------------------------
 * NOT COMPILE-VERIFIED. The environment this was written in has no
 * mingw-w64 cross-compiler and no network access to install one, so
 * unlike the console and X11 frontends -- which were built and run --
 * this file has been carefully written but never through a compiler.
 * Treat the first mingw build as a debugging pass, not a formality.
 * ---------------------------------------------------------------
 */

#include "textgame.h"
#include "shcolor.h"
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>

#define MAX_LINES     600
#define MAX_LINE_LEN  256
#define TRIM_BATCH    (MAX_LINES / 5)
#define INPUT_MAX     255
#define ID_INPUT      1001

/* Menu command ids. Campaigns occupy a contiguous block so the handler
 * can map a command straight to an index. */
#define IDM_NEW        2001
#define IDM_SAVE       2002
#define IDM_RESTORE    2003
#define IDM_EXIT       2004
#define IDM_TEST_ALL   2010
#define IDM_TEST_CAMPS 2011
#define IDM_TEST_ONE   2012
#define IDM_CAMPAIGN0  2100

static HWND   gMain, gInput;
static HFONT  gFont;
static int    gLineH = 16, gCharW = 8;
static char   gLines[MAX_LINES][MAX_LINE_LEN];
static int    gCount, gScrollTop;
static int    gPlaying = 1, gAwaitRestart;
static HMENU  gCampaignMenu;
static int    gHistPos;   /* 0 = fresh line, N = N commands back */

/* ---- transcript ---- */

static int visible_lines(void) {
    RECT rc;
    int h;
    if (!gMain) return 1;
    GetClientRect(gMain, &rc);
    h = (rc.bottom - rc.top - gLineH - 12) / gLineH;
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

/* Wraps on a character count derived from the average character width
 * reported by the font, which is right for the fixed-pitch font we
 * ask for below. */
static void wrap_add(const char *seg) {
    RECT rc;
    int cols, len = 0;
    char line[MAX_LINE_LEN];
    const char *p = seg;

    if (gMain) GetClientRect(gMain, &rc); else { rc.left = 0; rc.right = 640; }
    cols = (rc.right - rc.left - 24) / (gCharW ? gCharW : 8);
    /* Escape bytes are invisible, so a coloured line would otherwise
     * wrap many characters early. Budget by visible length. */
    {
        char probe[MAX_LINE_LEN];
        int vis;
        strncpy(probe, seg, sizeof(probe) - 1);
        probe[sizeof(probe) - 1] = '\0';
        vis = shc_strip(probe);
        if (vis < (int)strlen(seg)) cols += (int)strlen(seg) - vis;
    }
    if (cols < 8) cols = 8;
    if (cols > MAX_LINE_LEN - 1) cols = MAX_LINE_LEN - 1;

    if (!*seg) { add_line(""); return; }
    line[0] = '\0';
    while (*p) {
        const char *ws = p;
        int wl;
        while (*p && *p != ' ') p++;
        while (*p == ' ') p++;
        wl = (int)(p - ws);
        if (wl > cols) wl = cols;
        if (len == 0) {
            memcpy(line, ws, (size_t)wl); len = wl; line[len] = '\0';
        } else if (len + wl <= cols) {
            memcpy(line + len, ws, (size_t)wl); len += wl; line[len] = '\0';
        } else {
            add_line(line);
            memcpy(line, ws, (size_t)wl); len = wl; line[len] = '\0';
        }
    }
    add_line(line);
}

static void scroll_to_bottom(void) {
    gScrollTop = gCount - visible_lines();
    if (gScrollTop < 0) gScrollTop = 0;
}

static void sync_scrollbar(void) {
    SCROLLINFO si;
    if (!gMain) return;
    si.cbSize = sizeof(si);
    si.fMask  = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin   = 0;
    si.nMax   = gCount > 0 ? gCount - 1 : 0;
    si.nPage  = (UINT)visible_lines();
    si.nPos   = gScrollTop;
    SetScrollInfo(gMain, SB_VERT, &si, TRUE);
}

void tg_out_puts(const char *s) {
    char buf[2048], *start, *q;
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
    sync_scrollbar();
    if (gMain) InvalidateRect(gMain, NULL, TRUE);
}

void tg_out_printf(const char *fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsprintf(buf, fmt, ap);
    va_end(ap);
    tg_out_puts(buf);
}

/* ---- input ---- */

static void submit(void) {
    /* echo holds the PROMPT as well as the typed line. The +8 was
     * enough when the prompt was a fixed "> "; macshell's $PS1 can now
     * expand to a path plus colour escapes, so this is sized for one
     * and written with snprintf below. */
    char text[INPUT_MAX + 1], echo[INPUT_MAX + 600];

    if (gAwaitRestart) {
        gCount = 0; gScrollTop = 0;
        SetWindowTextA(gInput, "");
        gAwaitRestart = 0; gPlaying = 1;
        tg_game.reset();
        return;
    }
    if (!gPlaying) return;

    GetWindowTextA(gInput, text, sizeof(text));
    SetWindowTextA(gInput, "");
    gHistPos = 0;
    snprintf(echo, sizeof(echo), "%s%s",
             tg_game.prompt ? tg_game.prompt() : "> ", text);
    tg_out_puts("");
    tg_out_puts(echo);

    if (tg_supports_save() && strcmp(text, "save") == 0) {
        tg_out_puts(tg_save(tg_game.saveFile) ? "Game saved."
                                              : "Could not save.");
        return;
    }
    if (tg_supports_save() && strcmp(text, "restore") == 0) {
        tg_out_puts(tg_restore(tg_game.saveFile) ? "Game restored."
                                                 : "No saved game found.");
        return;
    }

    gPlaying = tg_game.feed(text);
    if (!gPlaying) {
        tg_out_puts("");
        tg_out_puts("--- game over; press Return to play again ---");
        gAwaitRestart = 1;
    }
}

/* Subclass the edit control so Return submits instead of beeping. */
static WNDPROC gOldEditProc;
static LRESULT CALLBACK EditProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_CHAR && w == VK_RETURN) { submit(); return 0; }
    if (m == WM_KEYDOWN && w == VK_RETURN) { submit(); return 0; }
    /* Up and down recall previous input, as a terminal does. The EDIT
     * control would otherwise just beep. */
    if (m == WM_KEYDOWN && (w == VK_UP || w == VK_DOWN) && tg_game.history) {
        int want = (w == VK_UP) ? gHistPos + 1 : gHistPos - 1;
        const char *hist;
        if (want < 0) want = 0;
        if (want == 0) {
            gHistPos = 0;
            SetWindowTextA(h, "");
            return 0;
        }
        hist = tg_game.history(want);
        if (hist) {
            gHistPos = want;
            SetWindowTextA(h, hist);
            SendMessage(h, EM_SETSEL, (WPARAM)strlen(hist), (LPARAM)strlen(hist));
        }
        return 0;
    }
    if (m == WM_CHAR) gHistPos = 0;    /* editing starts a fresh line */
    return CallWindowProc(gOldEditProc, h, m, w, l);
}

/* Ticks the active campaign, the Windows convention for a set of
 * mutually exclusive choices -- the same thing the Mac build does with
 * CheckItem. */
static void sync_campaign_checks(void) {
    int i, n = tg_campaign_count();
    if (!gCampaignMenu) return;
    for (i = 0; i < n; i++)
        CheckMenuItem(gCampaignMenu, IDM_CAMPAIGN0 + i,
                      MF_BYCOMMAND | (i == tg_campaign_current()
                                      ? MF_CHECKED : MF_UNCHECKED));
}

/* Builds the menu bar to match the Mac build: Game always, Campaign
 * only when the game has more than one world, Test only when a file
 * named "testing" sits beside the executable. */
static void build_menus(HWND h) {
    HMENU bar  = CreateMenu();
    HMENU game = CreatePopupMenu();
    int i, n;

    AppendMenuA(game, MF_STRING, IDM_NEW, "&New Game\tCtrl+N");
    if (tg_supports_save()) {
        AppendMenuA(game, MF_SEPARATOR, 0, NULL);
        AppendMenuA(game, MF_STRING, IDM_SAVE,    "&Save Game\tCtrl+S");
        AppendMenuA(game, MF_STRING, IDM_RESTORE, "&Restore Game\tCtrl+R");
    }
    AppendMenuA(game, MF_SEPARATOR, 0, NULL);
    AppendMenuA(game, MF_STRING, IDM_EXIT, "E&xit");
    AppendMenuA(bar, MF_POPUP, (UINT_PTR)game, "&Game");

    n = tg_campaign_count();
    if (n > 1) {
        gCampaignMenu = CreatePopupMenu();
        for (i = 0; i < n; i++) {
            UINT flags = MF_STRING;
            /* A campaign whose data file is missing is shown greyed
               rather than hidden, so it is obvious that it exists and
               what is missing. */
            if (!tg_campaign_available(i)) flags |= MF_GRAYED;
            AppendMenuA(gCampaignMenu, flags, IDM_CAMPAIGN0 + i,
                        tg_campaign_name(i));
        }
        AppendMenuA(bar, MF_POPUP, (UINT_PTR)gCampaignMenu, "&Campaign");
    }

    if (tg_testing_enabled()) {
        HMENU test = CreatePopupMenu();
        AppendMenuA(test, MF_STRING, IDM_TEST_ALL,   "Run &All Tests");
        AppendMenuA(test, MF_SEPARATOR, 0, NULL);
        AppendMenuA(test, MF_STRING, IDM_TEST_CAMPS, "Validate All &Campaigns");
        AppendMenuA(test, MF_STRING, IDM_TEST_ONE,   "Validate &This Campaign");
        AppendMenuA(bar, MF_POPUP, (UINT_PTR)test, "&Test");
    }

    SetMenu(h, bar);
    sync_campaign_checks();
}

static void layout(void) {
    RECT rc;
    if (!gMain || !gInput) return;
    GetClientRect(gMain, &rc);
    MoveWindow(gInput, 4, rc.bottom - gLineH - 8,
               rc.right - 8, gLineH + 4, TRUE);
    scroll_to_bottom();
    sync_scrollbar();
    InvalidateRect(gMain, NULL, TRUE);
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE: {
        HDC dc;
        TEXTMETRIC tm;
        /* A fixed-pitch face keeps the wrap arithmetic honest. */
        gFont = CreateFontA(-13, 0, 0, 0, FW_NORMAL, 0, 0, 0,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                            CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                            FIXED_PITCH | FF_MODERN, "Courier New");
        dc = GetDC(h);
        SelectObject(dc, gFont);
        GetTextMetrics(dc, &tm);
        gLineH = tm.tmHeight + 2;
        gCharW = tm.tmAveCharWidth;
        ReleaseDC(h, dc);

        gInput = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
                                 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                 0, 0, 10, 10, h, (HMENU)(UINT_PTR)ID_INPUT,
                                 GetModuleHandle(NULL), NULL);
        SendMessage(gInput, WM_SETFONT, (WPARAM)gFont, TRUE);
        gOldEditProc = (WNDPROC)SetWindowLongPtr(gInput, GWLP_WNDPROC,
                                                 (LONG_PTR)EditProc);
        SetFocus(gInput);
        build_menus(h);
        return 0;
    }
    case WM_SIZE:
        layout();
        return 0;
    case WM_COMMAND: {
        int id = LOWORD(w);
        if (id >= IDM_CAMPAIGN0 &&
            id < IDM_CAMPAIGN0 + tg_campaign_count()) {
            int which = id - IDM_CAMPAIGN0;
            if (which != tg_campaign_current()) {
                if (tg_campaign_select(which)) {
                    sync_campaign_checks();
                    tg_out_printf("\nCampaign: %s\n", tg_campaign_name(which));
                    gPlaying = 1; gAwaitRestart = 0;
                } else {
                    tg_out_printf("\nCould not start %s: %s\n",
                                  tg_campaign_name(which),
                                  tg_campaign_error() ? tg_campaign_error()
                                                      : "campaign data unavailable");
                }
            }
            return 0;
        }
        switch (id) {
        case IDM_NEW:
            gCount = 0; gScrollTop = 0;
            SetWindowTextA(gInput, "");
            gPlaying = 1; gAwaitRestart = 0;
            tg_game.reset();
            InvalidateRect(h, NULL, TRUE);
            return 0;
        case IDM_SAVE:
            tg_out_puts(tg_save(tg_game.saveFile) ? "Game saved."
                                                  : "Could not save.");
            return 0;
        case IDM_RESTORE:
            tg_out_puts(tg_restore(tg_game.saveFile) ? "Game restored."
                                                     : "No saved game found.");
            sync_campaign_checks();   /* a save records its campaign */
            return 0;
        case IDM_TEST_ALL:   tg_run_all_tests();             return 0;
        case IDM_TEST_CAMPS: tg_validate_all_campaigns();    return 0;
        case IDM_TEST_ONE:   tg_validate_current_campaign(); return 0;
        case IDM_EXIT:
            PostQuitMessage(0);
            return 0;
        default:
            break;
        }
        return 0;
    }
    case WM_VSCROLL: {
        int vis = visible_lines(), maxTop = gCount - vis;
        if (maxTop < 0) maxTop = 0;
        switch (LOWORD(w)) {
        case SB_LINEUP:   gScrollTop--; break;
        case SB_LINEDOWN: gScrollTop++; break;
        case SB_PAGEUP:   gScrollTop -= vis; break;
        case SB_PAGEDOWN: gScrollTop += vis; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: gScrollTop = HIWORD(w); break;
        default: break;
        }
        if (gScrollTop < 0) gScrollTop = 0;
        if (gScrollTop > maxTop) gScrollTop = maxTop;
        sync_scrollbar();
        InvalidateRect(h, NULL, TRUE);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        int delta = GET_WHEEL_DELTA_WPARAM(w) > 0 ? -3 : 3;
        int vis = visible_lines(), maxTop = gCount - vis;
        if (maxTop < 0) maxTop = 0;
        gScrollTop += delta;
        if (gScrollTop < 0) gScrollTop = 0;
        if (gScrollTop > maxTop) gScrollTop = maxTop;
        sync_scrollbar();
        InvalidateRect(h, NULL, TRUE);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        int i, vis = visible_lines();
        HFONT old = (HFONT)SelectObject(dc, gFont);
        SetBkMode(dc, TRANSPARENT);
        for (i = 0; i < vis; i++) {
            int idx = gScrollTop + i;
            const char *p, *run;
            int sgr = SHC_RESET, len, x = 6;
            SIZE ext;
            if (idx >= gCount) break;
            /* Draw the line as coloured runs. Unrecognised codes fall
             * back to black, so a stray sequence can never make text
             * invisible. */
            p = gLines[idx];
            while ((run = shc_next_run(&p, &sgr, &len)) != NULL) {
                COLORREF c = RGB(0, 0, 0);
                switch (sgr) {
                    case SHC_RED:     c = RGB(192, 0, 0);   break;
                    case SHC_GREEN:   c = RGB(0, 128, 0);   break;
                    case SHC_YELLOW:  c = RGB(160, 128, 0); break;
                    case SHC_BLUE:    c = RGB(0, 0, 192);   break;
                    case SHC_MAGENTA: c = RGB(160, 0, 160); break;
                    case SHC_CYAN:    c = RGB(0, 128, 160); break;
                    default: break;
                }
                SetTextColor(dc, c);
                TextOutA(dc, x, 4 + i * gLineH, run, len);
                GetTextExtentPoint32A(dc, run, len, &ext);
                x += ext.cx;
            }
        }
        SelectObject(dc, old);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_SETFOCUS:
        SetFocus(gInput);
        return 0;
    case WM_DESTROY:
        if (gFont) DeleteObject(gFont);
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProc(h, m, w, l);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show) {
    WNDCLASSA wc;
    MSG msg;

    (void)prev; (void)cmd;
    srand((unsigned)time(NULL));

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = inst;
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(UINT_PTR)(COLOR_WINDOW + 1);
    wc.lpszClassName = "BSDGamesTextWindow";
    if (!RegisterClassA(&wc)) return 1;

    gMain = CreateWindowA("BSDGamesTextWindow", tg_game.name,
                          WS_OVERLAPPEDWINDOW | WS_VSCROLL,
                          CW_USEDEFAULT, CW_USEDEFAULT, 720, 480,
                          NULL, NULL, inst, NULL);
    if (!gMain) return 1;
    ShowWindow(gMain, show);
    UpdateWindow(gMain);

    tg_game.reset();
    /* Shown once the window is up: a GUI player has not seen a command
     * line, so list the campaigns and the vocabulary here. The menus
     * offer the same actions; this makes them discoverable. */
    tg_print_intro(
        "Menus: Game (new / save / restore)"
        "   Campaign (switch world)");
    layout();

    while (GetMessage(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return 0;
}
