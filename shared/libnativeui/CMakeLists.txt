# libnativeui -- reusable native-UI widgets for the pure-QuickDraw
# (non-console) frontends: currently just the scrolling transcript
# view (transcript_view.c), which deliberately does NOT use TextEdit
# for its read-only text (see transcript_view.h for why). Linked by
# adventureNative/wumpNative/spirhuntNative -- a bug fixed here is
# fixed for all three at once, same reasoning as the per-game core
# libraries.
#
# Always built STATIC, matching every other internal library in this
# project (see shared/libcommon/CMakeLists.txt for the rationale).
project(NativeUI C)

add_library(nativeui STATIC
    transcript_view.c
)

target_include_directories(nativeui PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    # libcommon, for shcolor.h -- the transcript renders ANSI
    # attributes. Linking maccommon does NOT put its headers on the
    # include path, which is what broke the Mac build: the link was
    # there, the include was not.
    ${CMAKE_SOURCE_DIR}/shared/libcommon
    ${CMAKE_SOURCE_DIR}/shared/compat
)

target_link_libraries(nativeui PUBLIC maccommon)
