cmake_minimum_required(VERSION 3.20)
project(zsim LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CIRCT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/tools/circt"
    CACHE PATH "Path to prebuilt CIRCT installation")

find_package(CIRCT REQUIRED CONFIG HINTS "${CIRCT_ROOT}/lib/cmake/circt")
find_package(MLIR REQUIRED CONFIG HINTS "${CIRCT_ROOT}/lib/cmake/mlir")
find_package(LLVM REQUIRED CONFIG HINTS "${CIRCT_ROOT}/lib/cmake/llvm")

add_executable(zsim
  src/main.cpp
)

target_include_directories(zsim PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_include_directories(zsim SYSTEM PRIVATE
  ${CIRCT_INCLUDE_DIRS}
  ${MLIR_INCLUDE_DIRS}
  ${LLVM_INCLUDE_DIRS}
)

separate_arguments(LLVM_DEFINITIONS_LIST NATIVE_COMMAND "${LLVM_DEFINITIONS}")
target_compile_definitions(zsim PRIVATE ${LLVM_DEFINITIONS_LIST})
target_compile_options(zsim PRIVATE -Wall -Wextra -fno-rtti -fno-exceptions)
target_link_libraries(zsim PRIVATE
  CIRCTHW
  CIRCTComb
  CIRCTSeq
  MLIRParser
  MLIRIR
  MLIRSupport
  LLVMSupport
)

set_target_properties(zsim PROPERTIES
  BUILD_RPATH "${CIRCT_LIBRARY_DIRS};${LLVM_LIBRARY_DIRS}"
)

enable_testing()
add_test(NAME smoke_top COMMAND zsim "${CMAKE_CURRENT_SOURCE_DIR}/test/top.mlir")

file(GLOB ZSIM_CPP_FILES
  "${CMAKE_CURRENT_SOURCE_DIR}/include/zsim/*.h"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

find_program(CLANG_FORMAT_EXE clang-format)
if(CLANG_FORMAT_EXE)
  add_custom_target(format
    COMMAND "${CLANG_FORMAT_EXE}" -i ${ZSIM_CPP_FILES}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  )
  add_custom_target(format-check
    COMMAND "${CLANG_FORMAT_EXE}" --dry-run --Werror ${ZSIM_CPP_FILES}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  )
endif()

find_program(CLANG_TIDY_EXE clang-tidy)
if(CLANG_TIDY_EXE)
  add_custom_target(tidy
    COMMAND "${CLANG_TIDY_EXE}" -p "${CMAKE_BINARY_DIR}"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  )
endif()
