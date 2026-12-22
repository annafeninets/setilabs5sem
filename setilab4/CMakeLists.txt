cmake_minimum_required(VERSION 3.16)
project(snakes_lab4 CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
add_compile_options(-Wall -Wextra)

find_package(Threads REQUIRED)
set(CURSES_NEED_WIDE TRUE)
find_package(Curses REQUIRED)

file(GLOB_RECURSE CORE_SOURCES src/core/*.cpp src/proto/*.cpp src/model/*.cpp src/net/*.cpp
     src/discovery/*.cpp src/session/*.cpp)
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
