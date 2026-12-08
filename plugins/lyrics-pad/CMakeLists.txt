cmake_minimum_required(VERSION 3.20)
project(LyricsPad CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(LyricsPad SHARED src/main.cpp)

target_include_directories(LyricsPad PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/clap/include
)

target_link_libraries(LyricsPad PRIVATE
    user32 gdi32 imm32 ole32 shell32 uxtheme
)

target_compile_definitions(LyricsPad PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32
    UNICODE
    _UNICODE
    _WIN32_WINNT=0x0A00
)

if (MSVC)
    target_compile_options(LyricsPad PRIVATE /utf-8 /W3)
endif()

set_target_properties(LyricsPad PROPERTIES
    PREFIX ""
    OUTPUT_NAME "LyricsPad"
    SUFFIX ".clap"
)
