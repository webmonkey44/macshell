#pragma once
#include <MacTypes.h>
typedef Handle MenuHandle;
Handle GetNewMBar(short); void SetMenuBar(Handle); MenuHandle GetMenuHandle(short);
void AppendResMenu(MenuHandle, OSType); void DrawMenuBar(void); void InitMenus(void);
long MenuSelect(Point); long MenuKey(short); void HiliteMenu(short);
void GetMenuItemText(MenuHandle, short, unsigned char*);
void CheckItem(MenuHandle, short, Boolean);
MenuHandle GetMenu(short);
void InsertMenu(MenuHandle, short);
void DeleteMenu(short);
void DisableItem(MenuHandle, short);
void EnableItem(MenuHandle, short);
void SetMenuItemText(MenuHandle, short, const unsigned char*);
void AppendMenu(MenuHandle, const unsigned char*);
