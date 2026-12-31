/*
 * stubimpl.c -- do-nothing implementations of every Toolbox routine the
 * stub headers declare.
 *
 * WHY: syntax-checking with -fsyntax-only proves a call COMPILES. It
 * cannot prove the symbol RESOLVES. Three undefined references reached
 * a real Mac build that way -- HiWord, LoWord, OpenDeskAcc and debugOn
 * -- because nothing here ever ran the linker.
 *
 * Linking against these stubs closes that gap. The functions do
 * nothing and return zero; the point is not to run the result, only to
 * prove every symbol an app references has somewhere to come from.
 */

#include <MacTypes.h>
#include <Quickdraw.h>
#include <Windows.h>
#include <Menus.h>
#include <Events.h>
#include <Fonts.h>
#include <TextEdit.h>
#include <Controls.h>
#include <Dialogs.h>
#include <OSUtils.h>
#include <Memory.h>
#include <Gestalt.h>
#include <Files.h>
#include <SegLoad.h>

QDGlobals qd;

void InitGraf(void *p) { (void)p; }
void SetPort(GrafPtr p) { (void)p; }
void MoveTo(short a, short b) { (void)a; (void)b; }
void DrawString(const unsigned char *s) { (void)s; }
void EraseRect(const Rect *r) { (void)r; }
void FrameRect(const Rect *r) { (void)r; }
void InsetRect(Rect *r, short a, short b) { (void)r; (void)a; (void)b; }
void SetRect(Rect *r, short a, short b, short c, short d) { (void)r;(void)a;(void)b;(void)c;(void)d; }
Boolean PtInRect(Point p, const Rect *r) { (void)p; (void)r; return 0; }
void GlobalToLocal(Point *p) { (void)p; }
void InitCursor(void) {}
void TextFont(short n) { (void)n; }
void TextSize(short n) { (void)n; }
void TextFace(short n) { (void)n; }
void ForeColor(long c) { (void)c; }
void BackColor(long c) { (void)c; }
void TextMode(short m) { (void)m; }
short StringWidth(const unsigned char *s) { (void)s; return 0; }
void GetFontInfo(FontInfo *fi) { (void)fi; }
void ScrollRect(const Rect *r, short a, short b, Handle h) { (void)r;(void)a;(void)b;(void)h; }
void InvalRect(const Rect *r) { (void)r; }
RgnHandle NewRgn(void) { return 0; }
void DisposeRgn(RgnHandle r) { (void)r; }
GDHandle GetMainDevice(void) { return 0; }

WindowPtr NewWindow(void *a, const Rect *b, const unsigned char *c, Boolean d,
                    short e, WindowPtr f, Boolean g, long h) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h; return 0;
}
void InitWindows(void) {}
void DrawControls(WindowPtr w) { (void)w; }
short FindWindow(Point p, WindowPtr *w) { (void)p; (void)w; return 0; }
void DragWindow(WindowPtr w, Point p, const Rect *r) { (void)w;(void)p;(void)r; }
Boolean TrackGoAway(WindowPtr w, Point p) { (void)w; (void)p; return 0; }
void BeginUpdate(WindowPtr w) { (void)w; }
void EndUpdate(WindowPtr w) { (void)w; }
void SystemClick(const void *e, WindowPtr w) { (void)e; (void)w; }

Handle GetNewMBar(short id) { (void)id; return 0; }
void SetMenuBar(Handle h) { (void)h; }
MenuHandle GetMenuHandle(short id) { (void)id; return 0; }
void AppendResMenu(MenuHandle m, OSType t) { (void)m; (void)t; }
void DrawMenuBar(void) {}
void InitMenus(void) {}
long MenuSelect(Point p) { (void)p; return 0; }
long MenuKey(short c) { (void)c; return 0; }
void HiliteMenu(short n) { (void)n; }
void GetMenuItemText(MenuHandle m, short i, unsigned char *s) { (void)m;(void)i;(void)s; }
void CheckItem(MenuHandle m, short i, Boolean b) { (void)m;(void)i;(void)b; }

Boolean WaitNextEvent(short m, EventRecord *e, long s, Handle r) { (void)m;(void)e;(void)s;(void)r; return 0; }
long TickCount(void) { return 0; }

void TEInit(void) {}
TEHandle TENew(const Rect *a, const Rect *b) { (void)a; (void)b; return 0; }
void TESetText(Ptr p, long n, TEHandle h) { (void)p;(void)n;(void)h; }
CharsHandle TEGetText(TEHandle h) { (void)h; return 0; }
void TESetSelect(long a, long b, TEHandle h) { (void)a;(void)b;(void)h; }
void TEUpdate(const Rect *r, TEHandle h) { (void)r; (void)h; }
void TEKey(short c, TEHandle h) { (void)c; (void)h; }
void TEClick(Point p, Boolean b, TEHandle h) { (void)p;(void)b;(void)h; }
void TEActivate(TEHandle h) { (void)h; }
void TEDeactivate(TEHandle h) { (void)h; }
void TEIdle(TEHandle h) { (void)h; }

ControlHandle NewControl(WindowPtr w, const Rect *r, const unsigned char *t, Boolean v,
                         short a, short b, short c, short d, long e) {
    (void)w;(void)r;(void)t;(void)v;(void)a;(void)b;(void)c;(void)d;(void)e; return 0;
}
void InitDialogs(void *p) { (void)p; }
short Alert(short id, void *f) { (void)id; (void)f; return 0; }
void ParamText(const unsigned char *a, const unsigned char *b,
               const unsigned char *c, const unsigned char *d) { (void)a;(void)b;(void)c;(void)d; }
void InitFonts(void) {}
void GetFNum(const unsigned char *n, short *num) { (void)n; if (num) *num = 0; }

long NGetTrapAddress(short t, TrapType tt) { (void)t; (void)tt; return 0; }
void MaxApplZone(void) {}
void HLock(Handle h) { (void)h; }
void HUnlock(Handle h) { (void)h; }
long FreeMem(void) { return 0; }
long MaxBlock(void) { return 0; }
short Gestalt(long sel, long *r) { (void)sel; (void)r; return -1; }

short PBGetCatInfoSync(CInfoPBRec *p) { (void)p; return -1; }
short PBHGetVInfoSync(HParamBlockRec *p) { (void)p; return -1; }
short PBDirCreateSync(HParamBlockRec *p) { (void)p; return -1; }
short PBHDeleteSync(HParamBlockRec *p) { (void)p; return -1; }
short PBHRenameSync(HParamBlockRec *p) { (void)p; return -1; }
short PBHCreateSync(HParamBlockRec *p) { (void)p; return -1; }

void SetControlMaximum(ControlHandle c, short v) { (void)c; (void)v; }
void SetControlValue(ControlHandle c, short v) { (void)c; (void)v; }
short GetControlValue(ControlHandle c) { (void)c; return 0; }
short GetControlMaximum(ControlHandle c) { (void)c; return 0; }
void Draw1Control(ControlHandle c) { (void)c; }
short TrackControl(ControlHandle c, Point p, void *a) { (void)c;(void)p;(void)a; return 0; }
short TestControl(ControlHandle c, Point p) { (void)c; (void)p; return 0; }
void HideControl(ControlHandle c) { (void)c; }
void ShowControl(ControlHandle c) { (void)c; }
void SizeControl(ControlHandle c, short a, short b) { (void)c;(void)a;(void)b; }
void MoveControl(ControlHandle c, short a, short b) { (void)c;(void)a;(void)b; }
void GetClip(RgnHandle r) { (void)r; }
void SetClip(RgnHandle r) { (void)r; }
void ClipRect(const Rect *r) { (void)r; }
void PaintRect(const Rect *r) { (void)r; }
void InvertRect(const Rect *r) { (void)r; }
void PenNormal(void) {}
void LineTo(short a, short b) { (void)a; (void)b; }

DialogPtr GetNewDialog(short id, void *s, WindowPtr b) { (void)id;(void)s;(void)b; return 0; }
void DisposeDialog(DialogPtr d) { (void)d; }
void ModalDialog(void *f, short *i) { (void)f; (void)i; }
MenuHandle GetMenu(short id) { (void)id; return 0; }
void InsertMenu(MenuHandle m, short b) { (void)m; (void)b; }
void DeleteMenu(short id) { (void)id; }
void DisableItem(MenuHandle m, short i) { (void)m; (void)i; }
void EnableItem(MenuHandle m, short i) { (void)m; (void)i; }
void SetMenuItemText(MenuHandle m, short i, const unsigned char *s) { (void)m;(void)i;(void)s; }
void AppendMenu(MenuHandle m, const unsigned char *s) { (void)m; (void)s; }
void DisposeHandle(Handle h) { (void)h; }
Handle NewHandle(long n) { (void)n; return 0; }
long GetHandleSize(Handle h) { (void)h; return 0; }
void FlushEvents(short a, short b) { (void)a; (void)b; }
void ExitToShell(void) {}
void SysBeep(short n) { (void)n; }

void MoveWindow(WindowPtr w, short a, short b, Boolean f) { (void)w;(void)a;(void)b;(void)f; }
void SizeWindow(WindowPtr w, short a, short b, Boolean f) { (void)w;(void)a;(void)b;(void)f; }
void DisposeWindow(WindowPtr w) { (void)w; }
void SetWTitle(WindowPtr w, const unsigned char *s) { (void)w; (void)s; }
void ShowWindow(WindowPtr w) { (void)w; }
void SelectWindow(WindowPtr w) { (void)w; }
short GrowWindow(WindowPtr w, Point p, const Rect *r) { (void)w;(void)p;(void)r; return 0; }
void HiliteControl(ControlHandle c, short h) { (void)c; (void)h; }
void DisposeControl(ControlHandle c) { (void)c; }
void TEDelete(TEHandle h) { (void)h; }
void TEDispose(TEHandle h) { (void)h; }
void TEInsert(Ptr p, long n, TEHandle h) { (void)p;(void)n;(void)h; }
void TECalText(TEHandle h) { (void)h; }
void TEScroll(short a, short b, TEHandle h) { (void)a;(void)b;(void)h; }

short PBHSetVolSync(WDPBPtr p) { (void)p; return -1; }

short PBHOpenRFSync(HParamBlockRec *p) { (void)p; return -1; }

short FSRead(short r, long *c, void *b) { (void)r;(void)b; if(c)*c=0; return -1; }
short FSClose(short r) { (void)r; return 0; }
short FSWrite(short r, long *c, const void *b) { (void)r;(void)b; if(c)*c=0; return -1; }

void DrawText(const void *p, short o, short n) { (void)p;(void)o;(void)n; }

void CountAppFiles(short *m, short *c) { if(m)*m=0; if(c)*c=0; }
void GetAppFiles(short i, AppFile *f) { (void)i; if(f) f->fName[0]=0; }
void ClrAppFiles(short i) { (void)i; }
short PBGetWDInfoSync(void *p) { (void)p; return -1; }
