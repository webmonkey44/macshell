#pragma once
void InitFonts(void);
#include <MacTypes.h>
void GetFNum(const unsigned char*, short*);
/* Font constants live HERE in the real Universal Interfaces, not in
 * Quickdraw.h. Putting them in the wrong header made these stubs more
 * PERMISSIVE than the real thing, so transcript_view.c compiled here
 * and failed on the Mac for want of an #include <Fonts.h>. A stub that
 * is more forgiving than reality is worse than no stub. */
#define systemFont 0
#define applFont   1
/* systemFont and applFont are real. The other lowercase names
 * (newYork, geneva, monaco, venice) are NOT defined by Retro68's
 * Universal Interfaces -- they are kFontIDMonaco and friends there --
 * so they are deliberately absent here. Defining them would make this
 * stub more permissive than the real toolchain, which is precisely the
 * mistake that let `TextFont(monaco)` reach a Mac build. */
