// Shared by the host tests: the clock that stands in for the device's, and a base for tests that use it.
#pragma once

#include <cstdint>

#include <gtest/gtest.h>

namespace itp_test {

// What itp_millis() returns. Tests move it forward themselves, so nothing waits on real time.
extern uint32_t now_ms;

// Base for tests that depend on the clock: each one starts at 0 ms.
class ClockTest : public ::testing::Test {
 protected:
  void SetUp() override { now_ms = 0; }
};

}  // namespace itp_test
