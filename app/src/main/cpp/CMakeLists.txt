cmake_minimum_required(VERSION 3.22.1)
project("mywinlator" LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/mybox64
    ${CMAKE_CURRENT_SOURCE_DIR}/mywine
    ${CMAKE_CURRENT_SOURCE_DIR}/graphics
)

set(MYBOX64_SOURCES
    mybox64/registers.c
    mybox64/memory.c
    mybox64/decoder.c
    mybox64/translator.c
    mybox64/executor.c
    mybox64/cpu.c
)

set(MYWINE_SOURCES
    mywine/pe_loader.c
    mywine/dll.c
    mywine/process.c
    mywine/kernel32.c
    mywine/winapi.c
)

set(GRAPHICS_SOURCES
    graphics/window.cpp
    graphics/renderer.cpp
)

set(BRIDGE_SOURCES
    bridge/native_bridge.cpp
)

add_library(mywinlator SHARED
    ${MYBOX64_SOURCES}
    ${MYWINE_SOURCES}
    ${GRAPHICS_SOURCES}
    ${BRIDGE_SOURCES}
)

find_library(log-lib log)
find_library(android-lib android)

target_link_libraries(mywinlator
    ${log-lib}
    ${android-lib}
)
