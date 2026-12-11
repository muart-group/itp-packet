# Host tests for itp-packet: builds the library and the tests with your machine's compiler and runs them with
# GoogleTest. Nothing here is used when the library is built for a device. Run with test/run.sh.
cmake_minimum_required(VERSION 3.20)
project(itp_packet_tests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# GoogleTest is downloaded at configure time, so there is nothing to install.
include(FetchContent)
FetchContent_Declare(
  googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG v1.18.0
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)  # Windows: use the same runtime as the tests
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

# The library, built once and shared by every test file.
set(ITP_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../src")
file(GLOB ITP_SOURCES CONFIGURE_DEPENDS "${ITP_SRC_DIR}/*.cpp" "${ITP_SRC_DIR}/packets/*.cpp")
add_library(itp_packet STATIC ${ITP_SOURCES})
target_include_directories(itp_packet PUBLIC "${ITP_SRC_DIR}")

# Every test_*.cpp in this directory is picked up; host.cpp provides the clock and logger the library expects.
file(GLOB ITP_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/test_*.cpp")
add_executable(itp_packet_tests host.cpp ${ITP_TEST_SOURCES})
target_link_libraries(itp_packet_tests PRIVATE itp_packet GTest::gtest_main)

enable_testing()
include(GoogleTest)
gtest_discover_tests(itp_packet_tests)
