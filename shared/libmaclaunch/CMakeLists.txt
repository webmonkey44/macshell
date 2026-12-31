# libmaclaunch -- the documents an application was launched with.
#
# Depends on nothing else in this project, like the other layers nano
# links, so the GPL constraint stays satisfied.
add_library(maclaunch STATIC maclaunch.c)
target_include_directories(maclaunch PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
