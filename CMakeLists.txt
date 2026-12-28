cmake_minimum_required(VERSION 3.16)

project(GammaInstaller
    VERSION 0.1.0
    DESCRIPTION "Independent Linux installation framework"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(gamma-installer
    src/main.cpp
    src/runtime/environment.cpp
)

target_include_directories(gamma-installer
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(gamma-installer PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
endif()

enable_testing()

add_test(
    NAME version_check
    COMMAND gamma-installer --version
)
