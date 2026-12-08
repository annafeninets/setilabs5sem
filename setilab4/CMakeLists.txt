cmake_minimum_required(VERSION 3.16)
project(snakes_lab4 CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(MSVC)
  add_compile_options(/W4 /utf-8)
else()
  add_compile_options(-Wall -Wextra)
endif()

find_package(Threads REQUIRED)

# --- curses: PDCurses (Windows) или ncursesw (Linux/WSL/macOS) ---
if(WIN32 AND NOT DEFINED ENV{WSL_DISTRO_NAME})
  # Нативный Windows: укажите путь к PDCurses или задайте PDCURSES_ROOT
  if(NOT DEFINED PDCURSES_ROOT)
    set(PDCURSES_ROOT "C:/dev/PDCurses" CACHE PATH "PDCurses root")
  endif()
  set(CURSES_INCLUDE_DIRS "${PDCURSES_ROOT}")
  set(CURSES_LIBRARIES pdcurses)
  link_directories("${PDCURSES_ROOT}/wincon")
else()
  set(CURSES_NEED_WIDE TRUE)
  find_package(Curses REQUIRED)
  set(CURSES_LIBRARIES ncursesw)
endif()

file(GLOB_RECURSE CORE_SOURCES
  src/core/*.cpp src/proto/*.cpp src/model/*.cpp
  src/net/*.cpp src/discovery/*.cpp src/session/*.cpp)
add_library(snakes_core STATIC ${CORE_SOURCES})
target_include_directories(snakes_core PUBLIC src)
target_link_libraries(snakes_core PUBLIC Threads::Threads)

file(GLOB UI_SOURCES src/ui/*.cpp)
add_executable(snakes src/main.cpp ${UI_SOURCES})
target_include_directories(snakes PRIVATE ${CURSES_INCLUDE_DIRS})
target_link_libraries(snakes PRIVATE snakes_core ${CURSES_LIBRARIES})

enable_testing()
add_executable(snakes_tests tests/main_tests.cpp tests/TestKit.cpp)
target_include_directories(snakes_tests PRIVATE tests)
target_link_libraries(snakes_tests PRIVATE snakes_core)
add_test(NAME snakes_tests COMMAND snakes_tests)
