/*
 * sshd_shell.h -- the SSH server inside MacShell.
 */
#ifndef SSHD_SHELL_H
#define SSHD_SHELL_H

#include "shell.h"

/* always: start even if the settings say "autostart off" (MacShell
 * Server). echo_log: also print log lines with sh_outf. */
void sshd_shell_init(int always, int echo_log);
void sshd_shell_poll(void);
int  sshd_shell_running(void);
/* The program's own line reader, put back after each remote line. */
void sshd_shell_set_reader(ShReadFn fn);

#endif
