/*
 * consolemenu.h -- menus for programs that use the Retro68 console.
 *
 * While the console waits for input it runs its own event loop. Menu
 * bar clicks and Cmd-keys go to the handler given here, as the long
 * that MenuSelect()/MenuKey() return. Console builds only: it uses a
 * symbol in libRetroConsole.
 */
#ifndef LIBCOMMON_CONSOLEMENU_H
#define LIBCOMMON_CONSOLEMENU_H

#ifdef __cplusplus
extern "C" {
#endif

void console_menus_install(void (*handler)(long menuChoice));

#ifdef __cplusplus
}
#endif

#endif
