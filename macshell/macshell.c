/*
 * macshell.c -- console frontend for the shell on Classic Mac OS.
 *
 * Uses RetroConsole's stdio, so it is the same few lines as the
 * console frontends for the games. The windowed build lives in
 * macshellNative/.
 *
 * The SSH server can run beside it ("sshd start", or "autostart on"
 * in MacShell SSH Settings): it is polled while the console waits for
 * a key, and remote lines run through the same shell with their own
 * working folder. Remote output goes to the client, not this window.
 */
#include "boottrace.h"
#include "consolemenu.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include "shell.h"
#include "sshd.h"
#include "sshd_shell.h"

/* RetroConsole draws plain text and cannot act on ANSI escapes, so
 * they are stripped here rather than printed as gibberish. The
 * windowed Mac build can render them where the machine has Color
 * QuickDraw; this one never can. */
#include "shcolor.h"

void sh_out(const char *s) {
    char buf[1024];
    if (sshd_capturing()) { sshd_puts(s); return; }   /* colour and all */
    strncpy(buf, s, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    shc_strip(buf);
    puts(buf);
}

void sh_outf(const char *fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsprintf(buf, fmt, ap);
    va_end(ap);
    if (sshd_capturing()) { sshd_write(buf, strlen(buf)); return; }
    shc_strip(buf);
    fputs(buf, stdout);
}

#ifdef MAC_PORT
#include <MacTypes.h>
#include <Quickdraw.h>
#include <Fonts.h>
#include <Windows.h>
#include <Menus.h>
#include <TextEdit.h>
#include <Dialogs.h>
#include <Devices.h>
#include <Events.h>

static MenuHandle gAppleMenu;

/* Retro68's console calls this while it waits for a key. */
extern void (*retro_console_idle_hook)(void);

void sshd_app_yield(void)
{
    EventRecord e;
    WaitNextEvent(0, &e, 0, NULL);      /* mask 0: give time, take no keys */
}

static void do_menu(long choice)
{
    short id = (short)(choice >> 16), item = (short)choice;

    if (id == 128) {
        if (item == 1) {
            /* In the window, like the windowed build: no dialog needed. */
            sh_out("");
            sh_out("MacShell -- a shell for Classic Mac OS.");
            sh_out("Type 'help' for commands, or 'man' for the manual.");
        } else {
            Str255 name;
            GetMenuItemText(gAppleMenu, item, name);
            OpenDeskAcc(name);
        }
    } else if (id == 129 && item == 1) {
        fflush(stdout);
        exit(0);
    } else if (id == 130) {
        SystemEdit(item - 1);       /* for a desk accessory in front */
    }
    HiliteMenu(0);
}

/* The Toolbox is set up here, before the console's first output, so the
 * menu bar exists; RetroConsole then skips its own InitGraf..InitMenus. */
static void setup_menus(void)
{
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    SetMenuBar(GetNewMBar(128));
    gAppleMenu = GetMenuHandle(128);
    if (gAppleMenu)
        AppendResMenu(gAppleMenu, 'DRVR');
    DrawMenuBar();
    console_menus_install(do_menu);
}
#endif

int main(void) {
    /* Startup trace ("<name> startup log" beside the program) and the
     * whole heap up front, so FreeMem() and MaxBlock() tell the truth. */
    bt_start("MacShell");
#ifdef MAC_PORT
    MaxApplZone();
    bt_mark("MaxApplZone");
    setup_menus();
    bt_mark("menus");
#endif
    char line[SH_MAX_LINE + 2];
    sh_init();
    bt_mark("shell up");
#ifdef MAC_PORT
    sshd_shell_init(0, 0);
    retro_console_idle_hook = sshd_shell_poll;
    if (sshd_shell_running())
        printf("sshd: listening (\"sshd\" for details)\n");
#endif
    for (;;) {
        printf("%s", sh_prompt());
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin)) break;
        if (!strpbrk(line, "\r\n") && !feof(stdin)) {
            /* Longer than the buffer: the rest would come back as a
             * second command. Drop the whole line instead. */
            int ch;
            while ((ch = getchar()) != EOF && ch != '\n' && ch != '\r')
                ;
            printf("sh: line too long (at most %d characters)\n", SH_MAX_LINE);
            continue;
        }
        line[strcspn(line, "\r\n")] = '\0';
        if (sh_run_line(line)) break;
    }
    return 0;
}
