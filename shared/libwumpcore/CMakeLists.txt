# libwumpcore -- Hunt the Wumpus's cave generation, movement, and
# arrow-shooting logic, shared by both wump/ (console) and wumpNative/
# (pure native window). Always built STATIC, matching every other
# internal library in this project (see shared/libcommon/CMakeLists.txt
# for the rationale).
project(WumpCore C)

add_library(wumpcore STATIC
    wump_core.c
)

target_include_directories(wumpcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(wumpcore PUBLIC maccommon)
