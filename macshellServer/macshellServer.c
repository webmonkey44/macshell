/*
 * macshellServer.c -- MacShell with no window: an SSH server and the
 * shell behind it, nothing else.
 *
 * On the Mac it is a background-only application. It stops when told
 * "sshd stop" over SSH, or on a 'quit' Apple event (Shut Down, Restart,
 * `kill` from another shell). Put an alias in
 * Startup Items to have it always running.
 *
 * On Unix it is the test build: the same server and shell, log lines
 * on standard output.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include "shell.h"
#include "sshd.h"
#include "sshd_shell.h"

void sh_out(const char *s)
{
    if (sshd_capturing()) { sshd_puts(s); return; }
#ifndef MAC_PORT
    puts(s);
    fflush(stdout);
#endif
}

void sh_outf(const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (sshd_capturing()) { sshd_write(buf, strlen(buf)); return; }
#ifndef MAC_PORT
    fputs(buf, stdout);
    fflush(stdout);
#endif
}

static void clear_screen(void)
{
    if (sshd_capturing()) sshd_write("\033[H\033[2J", 7);
}

#ifdef MAC_PORT
#include <MacTypes.h>
#include <Events.h>
#include <Quickdraw.h>
#include <Fonts.h>
#include <Windows.h>
#include <Menus.h>
#include <TextEdit.h>
#include <Dialogs.h>
#include <OSUtils.h>
#include "macae.h"

void sshd_app_yield(void)
{
    EventRecord e;
    WaitNextEvent(0, &e, 0, NULL);      /* mask 0: give time, take nothing */
}

int main(void)
{
    EventRecord e;

    MaxApplZone();
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    sh_init();
    sh_set_clear(clear_screen);
    sshd_shell_init(1, 0);
    /* The port may still be held by the copy this one replaces (it is
     * stopping after a remote update): try again for 15 seconds. */
    {
        unsigned long until = TickCount() + 15 * 60;
        while (!sshd_shell_running() && TickCount() < until) {
            WaitNextEvent(0, &e, 60, NULL);
            sshd_shell_init(1, 0);
        }
    }
    if (!sshd_shell_running()) return 1;    /* the log says why */
    mac_ae_init();
    for (;;) {
        if (WaitNextEvent(everyEvent, &e, sshd_connected() ? 1 : 6, NULL) &&
            e.what == kHighLevelEvent)
            mac_ae_event(&e);
        sshd_shell_poll();
        if (!sshd_shell_running()) break;
        if (mac_ae_quit_requested()) {
            sshd_app_log("quit Apple event");
            break;
        }
    }
    sshd_stop();
    return 0;
}

#else

void sshd_app_yield(void) {}

int main(void)
{
    sh_init();
    sh_set_clear(clear_screen);
    sshd_shell_init(1, 1);
    if (!sshd_shell_running()) return 1;
    while (sshd_shell_running())
        sshd_shell_poll();
    return 0;
}

#endif
