# libmaccurses -- a curses subset over libmacscreen.
#
# Like libmacscreen, it depends on nothing else in this project so that
# GPL code may link it. See tools/reference/editors/LICENCE-COMPATIBILITY.md.
add_library(maccurses STATIC curses.c)
target_link_libraries(maccurses macscreen)
target_include_directories(maccurses PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
