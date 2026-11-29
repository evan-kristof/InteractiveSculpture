# Host unit tests for the InteractiveTruss library.
#
#   cmake -S tests -B build/tests
#   cmake --build build/tests
#   ctest --test-dir build/tests --output-on-failure
#
# The library is plain C++11 with no Arduino dependencies outside src/itruss/arduino, so the
# very same sources that run on the boards are compiled here and exercised on the desktop.

cmake_minimum_required(VERSION 3.13)
project(itruss_tests CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ITRUSS_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" ON)

get_filename_component(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
file(GLOB_RECURSE LIBRARY_SOURCES CONFIGURE_DEPENDS "${REPO_ROOT}/src/itruss/*.cpp")
file(GLOB TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")

# The library is built with the strictest warnings we can hold it to ...
set(LIBRARY_WARNINGS
  -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wdouble-promotion -Wfloat-conversion
  -Wcast-align -Wundef -Werror)
add_library(itruss STATIC ${LIBRARY_SOURCES})
target_include_directories(itruss PUBLIC "${REPO_ROOT}/src")
target_compile_options(itruss PRIVATE ${LIBRARY_WARNINGS})

# ... the tests with ordinary ones.
add_executable(itruss_tests ${TEST_SOURCES})
target_link_libraries(itruss_tests PRIVATE itruss)
target_compile_options(itruss_tests PRIVATE -Wall -Wextra)
# The tests are written in C++14 for convenience; the library itself stays C++11.
set_target_properties(itruss_tests PROPERTIES CXX_STANDARD 14)

# The solver as the boards with 2 KB of RAM build it: without pivoting (TrussSolver.h).
add_library(itruss_small STATIC ${LIBRARY_SOURCES})
target_include_directories(itruss_small PUBLIC "${REPO_ROOT}/src")
target_compile_definitions(itruss_small PUBLIC ITRUSS_SOLVER_PIVOTING=0)
target_compile_options(itruss_small PRIVATE ${LIBRARY_WARNINGS})
add_executable(itruss_tests_small "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp"
                                  "${CMAKE_CURRENT_SOURCE_DIR}/test_truss.cpp")
target_link_libraries(itruss_tests_small PRIVATE itruss_small)
set_target_properties(itruss_tests_small PROPERTIES CXX_STANDARD 14)

if(ITRUSS_SANITIZE)
  foreach(target itruss itruss_tests itruss_small itruss_tests_small)
    target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
    target_link_options(${target} PRIVATE -fsanitize=address,undefined)
  endforeach()
endif()

enable_testing()
add_test(NAME itruss_tests COMMAND itruss_tests)
add_test(NAME itruss_tests_small COMMAND itruss_tests_small)
