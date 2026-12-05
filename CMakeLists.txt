cmake_minimum_required(VERSION 3.25)

set(PROJECT_BRAND "CoreBalancer" CACHE STRING "Brand name for CoreBalancer artifacts")
project(${PROJECT_BRAND} VERSION 1.0.0 LANGUAGES CXX)

if(NOT MSVC)
    message(FATAL_ERROR "MSVC is required")
endif()

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(CB_ARCH_DIR "x64")
    enable_language(ASM_MASM)
else()
    set(CB_ARCH_DIR "x86")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_SOURCE_DIR}/out/${CB_ARCH_DIR}")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_SOURCE_DIR}/out/${CB_ARCH_DIR}")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_SOURCE_DIR}/out/${CB_ARCH_DIR}")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_SOURCE_DIR}/out/${CB_ARCH_DIR}/debug")

add_compile_definitions(
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    CB_BRAND_A="${PROJECT_BRAND}"
    CB_BRAND_W=L"${PROJECT_BRAND}"
)

add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/W4> $<$<COMPILE_LANGUAGE:CXX>:/utf-8> $<$<COMPILE_LANGUAGE:CXX>:/EHsc>)

# 1. CoreBalancerCore static library
add_library(CoreBalancerCore STATIC
    src/core/Config.cpp
    src/core/Config.h
    src/core/Defaults.h
    src/core/Log.cpp
    src/core/Log.h
    src/core/Topology.cpp
    src/core/Topology.h
    src/core/Scanner.cpp
    src/core/Scanner.h
    src/core/Policy.cpp
    src/core/Policy.h
    src/core/Apply.cpp
    src/core/Apply.h
    src/core/Entry.cpp
    src/core/Entry.h
)
target_include_directories(CoreBalancerCore PUBLIC "${CMAKE_SOURCE_DIR}/src/core")

# 2. CoreBalancer.asi
add_library(CoreBalancer_asi SHARED
    src/frontends/asi/entry_asi.cpp
    src/frontends/asi/asi.def
)
set_target_properties(CoreBalancer_asi PROPERTIES
    OUTPUT_NAME "${PROJECT_BRAND}"
    SUFFIX ".asi"
)
target_link_libraries(CoreBalancer_asi PRIVATE CoreBalancerCore)

# 3. version.dll proxy
set(PROXY_VERSION_SOURCES
    src/frontends/proxy_version/proxy_version.cpp
    src/frontends/proxy_version/version.def
)
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    list(APPEND PROXY_VERSION_SOURCES src/frontends/proxy_version/thunk_x64.asm)
endif()
add_library(ProxyVersion SHARED ${PROXY_VERSION_SOURCES})
set_target_properties(ProxyVersion PROPERTIES OUTPUT_NAME "version")
target_link_libraries(ProxyVersion PRIVATE CoreBalancerCore)

# 4. dinput8.dll proxy
set(PROXY_DINPUT8_SOURCES
    src/frontends/proxy_dinput8/proxy_dinput8.cpp
    src/frontends/proxy_dinput8/dinput8.def
)
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    list(APPEND PROXY_DINPUT8_SOURCES src/frontends/proxy_dinput8/thunk_x64.asm)
endif()
add_library(ProxyDinput8 SHARED ${PROXY_DINPUT8_SOURCES})
set_target_properties(ProxyDinput8 PROPERTIES OUTPUT_NAME "dinput8")
target_link_libraries(ProxyDinput8 PRIVATE CoreBalancerCore)
target_link_options(ProxyDinput8 PRIVATE "/IGNORE:4222")

# 5. FakeGame test harness
add_executable(FakeGame tools/FakeGame/main.cpp)
target_link_libraries(FakeGame PRIVATE version.lib)

# 6. CoreBalancerTests
enable_testing()
add_executable(CoreBalancerTests tests/main.cpp)
target_link_libraries(CoreBalancerTests PRIVATE CoreBalancerCore)
add_test(NAME CoreBalancerTests COMMAND CoreBalancerTests)
