# SDL2 for sQLux via pkg-config. Ubuntu's own sdl2-config.cmake checks that /usr EXISTS, and CMake 4
# counts a directory without read permission (hardened /usr) as missing - so setup-linux.sh passes
# -DSDL2_DIR=tools/cmake and this file takes its place.
find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED sdl2)
set(SDL2_FOUND TRUE)
