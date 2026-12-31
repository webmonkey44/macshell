/* consolemenu.c -- see consolemenu.h. */
#include "consolemenu.h"

#ifdef MAC_PORT
#include <MacTypes.h>
#include <Events.h>
#include <Menus.h>
#include <Windows.h>

extern int (*retro_console_event_hook)(EventRecord *event);

static void (*gHandler)(long);

static int console_event(EventRecord *e)
{
	WindowPtr w;
	if (!gHandler) return 0;
	if (e->what == mouseDown && FindWindow(e->where, &w) == inMenuBar) {
		gHandler(MenuSelect(e->where));
		return 1;
	}
	if ((e->what == keyDown || e->what == autoKey) && (e->modifiers & cmdKey)) {
		gHandler(MenuKey((char)(e->message & charCodeMask)));
		return 1;
	}
	return 0;
}

void console_menus_install(void (*handler)(long))
{
	gHandler = handler;
	retro_console_event_hook = console_event;
}

#else

void console_menus_install(void (*handler)(long)) { (void)handler; }

#endif
