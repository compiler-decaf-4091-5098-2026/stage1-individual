cmake_minimum_required(VERSION 3.15)
project(decaf CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if (MSVC)
    add_compile_options(/W4 /EHsc /permissive-)
else()
    add_compile_options(-Wall -Wextra)
endif()

add_executable(decaf
    main.cpp
    lexer.cpp
    parser.cpp
    ir.cpp
    sema.cpp
    cfg.cpp
    opt.cpp
    codegen.cpp
)

if (WIN32)
    set_target_properties(decaf PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endif()
