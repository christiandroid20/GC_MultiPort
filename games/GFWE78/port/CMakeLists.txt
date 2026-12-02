cmake_minimum_required(VERSION 3.20)
project(FairlyOddParents LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(GCRECOMP "${ROOT}/references/gcrecomp")
set(RECOMP_DIR "${ROOT}/games/GFWE78/run_20261202_064901/generated/recompiled")
set(RUNTIME_LIB "${ROOT}/build/gcrecomp-windows-x64/libgcrecomp_runtime.a")

if(NOT EXISTS "${RUNTIME_LIB}")
    message(FATAL_ERROR "Windows GCRECOMP runtime library not found: ${RUNTIME_LIB}")
endif()

if(NOT EXISTS "${RECOMP_DIR}/recomp_register.cpp")
    message(FATAL_ERROR "recomp_register.cpp not found")
endif()

file(GLOB RECOMP_SOURCES CONFIGURE_DEPENDS
    "${RECOMP_DIR}/recomp_*.cpp"
)

list(LENGTH RECOMP_SOURCES RECOMP_COUNT)
message(STATUS "Generated source files: ${RECOMP_COUNT}")

if(RECOMP_COUNT LESS 2)
    message(FATAL_ERROR "Generated source set is incomplete")
endif()

add_executable(FairlyOddParents
    main.cpp
    ${RECOMP_SOURCES}
)

target_include_directories(FairlyOddParents PRIVATE
    "${GCRECOMP}/include"
    "${RECOMP_DIR}"
)

target_link_libraries(FairlyOddParents PRIVATE
    "${RUNTIME_LIB}"
)

if(MINGW)
    target_compile_options(FairlyOddParents PRIVATE -O0 -g0 -w)
    target_link_options(FairlyOddParents PRIVATE
        -static-libgcc
        -static-libstdc++
    )
endif()

set_target_properties(FairlyOddParents PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/dist"
)
