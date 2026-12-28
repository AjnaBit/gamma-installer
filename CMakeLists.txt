cmake_minimum_required(VERSION 3.16)

project(GammaInstaller
    VERSION 0.2.0
    DESCRIPTION "Independent Linux installation framework"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(gamma-runtime
    src/runtime/environment.cpp
    src/runtime/detector.cpp
)

target_include_directories(gamma-runtime
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

add_executable(gamma-installer
    src/main.cpp
)

target_link_libraries(gamma-installer PRIVATE gamma-runtime)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(gamma-runtime PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(gamma-installer PRIVATE -Wall -Wextra -Wpedantic)
endif()

enable_testing()

add_executable(runtime-detection-tests
    tests/runtime_detection.cpp
)
target_link_libraries(runtime-detection-tests PRIVATE gamma-runtime)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(runtime-detection-tests PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_test(NAME version_check COMMAND gamma-installer --version)
add_test(NAME runtime_detection COMMAND runtime-detection-tests)
