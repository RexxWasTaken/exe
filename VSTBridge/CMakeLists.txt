cmake_minimum_required(VERSION 3.20)
project(VSTBridge LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT MSVC)
    message(FATAL_ERROR "VSTBridge must be built with the MSVC-compatible Windows toolchain and its Windows SDK.")
endif()

set(_vstbridge_default_host ON)
set(_vstbridge_default_proxy OFF)
string(TOUPPER "${CMAKE_GENERATOR_PLATFORM};${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}" _vstbridge_configured_arch)
if(_vstbridge_configured_arch MATCHES "ARM64")
    set(_vstbridge_default_host OFF)
    set(_vstbridge_default_proxy ON)
endif()
option(VSTBRIDGE_BUILD_HOST "Build the x64 VST host executable" ${_vstbridge_default_host})
option(VSTBRIDGE_BUILD_PROXY "Build the ARM64 VST2 proxy DLL" ${_vstbridge_default_proxy})

if(VSTBRIDGE_BUILD_HOST AND VSTBRIDGE_BUILD_PROXY)
    message(FATAL_ERROR "The x64 host and ARM64 proxy require separate CMake configurations.")
elseif(NOT VSTBRIDGE_BUILD_HOST AND NOT VSTBRIDGE_BUILD_PROXY)
    message(FATAL_ERROR "Enable exactly one of VSTBRIDGE_BUILD_HOST or VSTBRIDGE_BUILD_PROXY.")
endif()

if(CMAKE_GENERATOR_PLATFORM)
    set(_vstbridge_target_arch "${CMAKE_GENERATOR_PLATFORM}")
else()
    set(_vstbridge_target_arch "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}")
endif()
string(TOUPPER "${_vstbridge_target_arch}" _vstbridge_target_arch)

if(VSTBRIDGE_BUILD_HOST AND NOT _vstbridge_target_arch MATCHES "^(X64|AMD64)$")
    message(FATAL_ERROR "The host must be configured with the x64 target platform (got '${_vstbridge_target_arch}').")
elseif(VSTBRIDGE_BUILD_PROXY AND NOT _vstbridge_target_arch STREQUAL "ARM64")
    message(FATAL_ERROR "The proxy must be configured with the ARM64 target platform (got '${_vstbridge_target_arch}').")
endif()

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/src)

if(VSTBRIDGE_BUILD_HOST)
    add_executable(VstBridgeHost
        src/host_main.cpp
        src/vst2_min.h
        src/bridge_protocol.h
    )
    target_compile_definitions(VstBridgeHost PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE=0 _UNICODE=0)
    target_compile_options(VstBridgeHost PRIVATE /W3 /O2 /MT /EHsc)
    target_link_options(VstBridgeHost PRIVATE /MACHINE:X64)
    set_target_properties(VstBridgeHost PROPERTIES OUTPUT_NAME "VstBridgeHost_x64")
    target_link_libraries(VstBridgeHost PRIVATE kernel32 user32)
endif()

if(VSTBRIDGE_BUILD_PROXY)
    add_library(VstBridgeProxy SHARED
        src/proxy_vst2.cpp
        src/vst2_min.h
        src/bridge_protocol.h
        proxy.def
    )
    target_compile_definitions(VstBridgeProxy PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE=0 _UNICODE=0)
    target_compile_options(VstBridgeProxy PRIVATE /W3 /O2 /MT /EHsc)
    target_link_options(VstBridgeProxy PRIVATE /MACHINE:ARM64)
    set_target_properties(VstBridgeProxy PROPERTIES OUTPUT_NAME "VstBridgeProxy_ARM64")
    target_link_libraries(VstBridgeProxy PRIVATE kernel32 user32)
endif()
