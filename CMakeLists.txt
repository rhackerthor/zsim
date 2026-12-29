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

separate_arguments(LLVM_DEFINITIONS_LIST NATIVE_COMMAND "${LLVM_DEFINITIONS}")

add_library(zsim_core STATIC
  lib/CircuitGraph.cpp
  lib/Interpreter.cpp
  lib/MLIRParser.cpp
)
target_include_directories(zsim_core PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_include_directories(zsim_core SYSTEM PUBLIC
  ${LLVM_INCLUDE_DIRS}
)
target_include_directories(zsim_core SYSTEM PRIVATE
  ${CIRCT_INCLUDE_DIRS}
  ${MLIR_INCLUDE_DIRS}
)
target_compile_definitions(zsim_core PRIVATE ${LLVM_DEFINITIONS_LIST})
target_compile_options(zsim_core PRIVATE -Wall -Wextra -fno-rtti -fno-exceptions)
target_link_libraries(zsim_core
  PUBLIC
    LLVMSupport
  PRIVATE
    CIRCTHW
    CIRCTComb
    CIRCTSeq
    MLIRParser
    MLIRIR
    MLIRSupport
)

add_executable(zsim src/main.cpp)
target_compile_options(zsim PRIVATE -Wall -Wextra -fno-rtti -fno-exceptions)
target_link_libraries(zsim PRIVATE zsim_core)
set_target_properties(zsim PROPERTIES
  BUILD_RPATH "${CIRCT_LIBRARY_DIRS};${LLVM_LIBRARY_DIRS}"
)

enable_testing()
add_test(NAME cli_smoke_top
  COMMAND zsim "${CMAKE_CURRENT_SOURCE_DIR}/test/Comb/top.mlir" --set a=1 --set b=0
)
set_tests_properties(cli_smoke_top PROPERTIES PASS_REGULAR_EXPRESSION "f=1")

option(ZSIM_BUILD_TESTS "Build GoogleTest unit and difftest suites" ON)
if(ZSIM_BUILD_TESTS)
  find_package(GTest QUIET)
  if(NOT GTest_FOUND)
    include(FetchContent)
    set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_Declare(
      googletest
      URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(googletest)
  endif()
  include(GoogleTest)

  find_program(CIRCT_VERILOG_EXE circt-verilog HINTS "${CIRCT_ROOT}/bin")
  set(ZSIM_RTL_DUTS light light_async multi_clk)
  set(GENERATED_MLIR_DIR "${CMAKE_BINARY_DIR}/generated_mlir")
  file(MAKE_DIRECTORY "${GENERATED_MLIR_DIR}")
  set(GENERATED_RTL_MLIRS "")
  if(CIRCT_VERILOG_EXE)
    foreach(dut ${ZSIM_RTL_DUTS})
      set(out_mlir "${GENERATED_MLIR_DIR}/${dut}.mlir")
      add_custom_command(
        OUTPUT "${out_mlir}"
        COMMAND "${CIRCT_VERILOG_EXE}" --ir-hw
                "${CMAKE_CURRENT_SOURCE_DIR}/integration_test/rtl/${dut}.v"
                -o "${out_mlir}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/integration_test/rtl/${dut}.v"
        COMMENT "Lowering integration_test/rtl/${dut}.v to CIRCT HW MLIR"
      )
      list(APPEND GENERATED_RTL_MLIRS "${out_mlir}")
    endforeach()
  endif()

  add_executable(zsim_unittests
    unittests/ZSimTest.cpp
    ${GENERATED_RTL_MLIRS}
  )
  target_compile_options(zsim_unittests PRIVATE
    -Wall -Wextra -fno-rtti -fno-exceptions
  )
  target_compile_definitions(zsim_unittests PRIVATE
    GTEST_HAS_RTTI=0
    GTEST_HAS_EXCEPTIONS=0
    ZSIM_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/test"
    ZSIM_GENERATED_MLIR_DIR="${GENERATED_MLIR_DIR}"
  )
  target_link_libraries(zsim_unittests PRIVATE zsim_core GTest::gtest_main)
  set_target_properties(zsim_unittests PROPERTIES
    BUILD_RPATH "${CIRCT_LIBRARY_DIRS};${LLVM_LIBRARY_DIRS}"
  )
  gtest_discover_tests(zsim_unittests)

  find_package(verilator QUIET)
  if(verilator_FOUND AND CIRCT_VERILOG_EXE)
    add_executable(zsim_difftest
      integration_test/difftest/RtlDifftest.cpp
      ${GENERATED_RTL_MLIRS}
    )
    target_compile_definitions(zsim_difftest PRIVATE
      ZSIM_GENERATED_MLIR_DIR="${GENERATED_MLIR_DIR}"
    )
    target_link_libraries(zsim_difftest PRIVATE zsim_core GTest::gtest_main)
    set_target_properties(zsim_difftest PROPERTIES
      BUILD_RPATH "${CIRCT_LIBRARY_DIRS};${LLVM_LIBRARY_DIRS}"
    )

    foreach(dut ${ZSIM_RTL_DUTS})
      verilate(zsim_difftest
        SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/integration_test/rtl/${dut}.v"
        PREFIX "V${dut}"
        DIRECTORY "${CMAKE_BINARY_DIR}/verilated/V${dut}"
        VERILATOR_ARGS --x-initial 0 -Wno-WIDTHEXPAND
      )
    endforeach()

    gtest_discover_tests(zsim_difftest)
  endif()
endif()

set(ZSIM_CPP_FILES
  "${CMAKE_CURRENT_SOURCE_DIR}/include/zsim/CircuitGraph.h"
  "${CMAKE_CURRENT_SOURCE_DIR}/include/zsim/Interpreter.h"
  "${CMAKE_CURRENT_SOURCE_DIR}/include/zsim/MLIRParser.h"
  "${CMAKE_CURRENT_SOURCE_DIR}/lib/CircuitGraph.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/lib/Interpreter.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/lib/MLIRParser.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/unittests/ZSimTest.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/integration_test/difftest/RtlDifftest.cpp"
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
  set(ZSIM_TIDY_FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/lib/CircuitGraph.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/lib/Interpreter.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/lib/MLIRParser.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp"
  )
  if(TARGET zsim_unittests)
    list(APPEND ZSIM_TIDY_FILES
      "${CMAKE_CURRENT_SOURCE_DIR}/unittests/ZSimTest.cpp"
    )
  endif()
  if(TARGET zsim_difftest)
    list(APPEND ZSIM_TIDY_FILES
      "${CMAKE_CURRENT_SOURCE_DIR}/integration_test/difftest/RtlDifftest.cpp"
    )
  endif()
  add_custom_target(tidy
    COMMAND "${CLANG_TIDY_EXE}" -p "${CMAKE_BINARY_DIR}" ${ZSIM_TIDY_FILES}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  )
endif()

find_package(Doxygen OPTIONAL_COMPONENTS dot)
if(DOXYGEN_FOUND)
  if(DOXYGEN_DOT_FOUND)
    set(DOXYGEN_HAVE_DOT YES)
  else()
    set(DOXYGEN_HAVE_DOT NO)
  endif()
  configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/Doxyfile.in"
    "${CMAKE_BINARY_DIR}/Doxyfile"
    @ONLY
  )
  add_custom_target(docs
    COMMAND "${DOXYGEN_EXECUTABLE}" "${CMAKE_BINARY_DIR}/Doxyfile"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "Generating Doxygen HTML documentation"
  )
endif()
