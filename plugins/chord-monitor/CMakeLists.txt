cmake_minimum_required(VERSION 3.20)
project(ChordMonitor CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(ChordMonitor SHARED
    src/main.cpp
    src/theory.cpp
)

target_include_directories(ChordMonitor PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/clap/include
)

target_link_libraries(ChordMonitor PRIVATE
    gdiplus user32 gdi32 ole32 shell32 version
)

target_compile_definitions(ChordMonitor PRIVATE
    _CRT_SECURE_NO_WARNINGS
    WIN32
    UNICODE
    _UNICODE
    _WIN32_WINNT=0x0A00
)

if (MSVC)
    target_compile_options(ChordMonitor PRIVATE /utf-8 /W3)
endif()

# CLAP 插件就是一个按约定命名的动态库
set_target_properties(ChordMonitor PROPERTIES
    PREFIX ""
    OUTPUT_NAME "ChordMonitor"
    SUFFIX ".clap"
)
