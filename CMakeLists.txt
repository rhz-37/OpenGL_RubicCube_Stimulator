file(GLOB_RECURSE PACKAGE ./ *.c)

add_library(package ${PACKAGE} )