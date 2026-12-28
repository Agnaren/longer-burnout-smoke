cmake_minimum_required(VERSION 3.21)
project(LongerBurnoutSmoke CXX RC)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "The game is x64 only")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")  # needs nothing installed

# The mod: a plain .dll. It needs no script hook.
add_library(LongerBurnoutSmoke SHARED src/main.cpp src/version.rc)
target_compile_definitions(LongerBurnoutSmoke PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(LongerBurnoutSmoke PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4 /WX /utf-8>)

add_executable(smoke_tests tests/tests.cpp)
target_include_directories(smoke_tests PRIVATE src)
target_compile_definitions(smoke_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(smoke_tests PRIVATE /W4 /WX /utf-8)
