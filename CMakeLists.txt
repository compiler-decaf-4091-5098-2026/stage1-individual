cmake_minimum_required(VERSION 3.16)
project(decaf LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

foreach(configuration Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${configuration}" configuration_upper)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${configuration_upper} "${CMAKE_BINARY_DIR}/bin")
endforeach()

function(decaf_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

add_library(decaf_core STATIC src/lexer.cpp src/parser.cpp)
target_include_directories(decaf_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
decaf_enable_warnings(decaf_core)

add_executable(decaf src/main.cpp)
target_link_libraries(decaf PRIVATE decaf_core)
decaf_enable_warnings(decaf)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
