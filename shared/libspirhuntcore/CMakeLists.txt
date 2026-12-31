# libspirhuntcore -- SpiRHunt's (BSD Trek) galaxy/sector generation,
# scanning, and combat logic, shared by both spirhunt/ (console) and
# spirhuntNative/ (pure native window). Always built STATIC, matching
# every other internal library in this project (see
# shared/libcommon/CMakeLists.txt for the rationale).
project(SpirhuntCore C)

add_library(spirhuntcore STATIC
    spirhunt_core.c
)

target_include_directories(spirhuntcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(spirhuntcore PUBLIC maccommon)
