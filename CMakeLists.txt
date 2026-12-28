cmake_minimum_required(VERSION 3.16)

project(GammaInstaller VERSION 0.4.0 DESCRIPTION "Independent Linux installation framework" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(gamma-runtime src/runtime/environment.cpp src/runtime/detector.cpp)
target_include_directories(gamma-runtime PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

add_library(gamma-source src/source/source.cpp)
target_include_directories(gamma-source PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

add_library(gamma-distro src/distro/adapter.cpp)\ntarget_include_directories(gamma-distro PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)\n\nadd_executable(gamma-installer src/main.cpp)
target_link_libraries(gamma-installer PRIVATE gamma-runtime gamma-source gamma-distro)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  foreach(target gamma-runtime gamma-source gamma-distro gamma-installer)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  endforeach()
endif()

enable_testing()
add_executable(runtime-detection-tests tests/runtime_detection.cpp)
target_link_libraries(runtime-detection-tests PRIVATE gamma-runtime)
add_executable(source-engine-tests tests/source_engine.cpp)
target_link_libraries(source-engine-tests PRIVATE gamma-source)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(runtime-detection-tests PRIVATE -Wall -Wextra -Wpedantic)
  target_compile_options(source-engine-tests PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_test(NAME version_check COMMAND gamma-installer --version)
add_test(NAME runtime_detection COMMAND runtime-detection-tests)
add_test(NAME source_engine COMMAND source-engine-tests)\n\nadd_executable(distro-adapter-tests tests/distro_adapters.cpp)\ntarget_link_libraries(distro-adapter-tests PRIVATE gamma-distro)\nif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")\n  target_compile_options(distro-adapter-tests PRIVATE -Wall -Wextra -Wpedantic)\nendif()\nadd_test(NAME distro_adapters COMMAND distro-adapter-tests)
