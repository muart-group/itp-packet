// Host tests for the thermostat packets. Build and run with test/run.sh.
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "itp_shim.h"
#include "itp_mhk.h"
#include "itp_packets.h"

// The library expects the application to provide these.
namespace itp_packet {
void itp_log_write(LogLevel, const char *, const char *) {}
uint32_t itp_millis() { return 0; }
}  // namespace itp_packet

using namespace itp_packet;

static int failures = 0;

static void expect_byte(const char *what, uint8_t actual, uint8_t expected) {
  if (actual != expected) {
    printf("FAIL  %s: got 0x%02X, expected 0x%02X\n", what, actual, expected);
    failures++;
  } else {
    printf("ok    %s\n", what);
  }
}

// Payload bytes of ThermostatStateDownloadResponsePacket (see packets/thermostat.h)
static const uint8_t PL_HEAT_SETPOINT = 7;
static const uint8_t PL_COOL_SETPOINT = 8;

static void test_state_download_setpoints() {
  ThermostatStateDownloadResponsePacket both;
  both.set_heat_setpoint(18.0f).set_cool_setpoint(24.5f);
  expect_byte("heat setpoint 18.0 C", both.raw_packet().get_payload_byte(PL_HEAT_SETPOINT), 0xA4);
  expect_byte("cool setpoint 24.5 C", both.raw_packet().get_payload_byte(PL_COOL_SETPOINT), 0xB1);
}

// A setpoint that has never been set is NaN and must be sent as 0x00, not as whatever a NaN cast produces.
static void test_state_download_unset_setpoints() {
  ThermostatStateDownloadResponsePacket heat_only;
  heat_only.set_heat_setpoint(18.0f).set_cool_setpoint(NAN);
  expect_byte("heat set, cool unset: heat", heat_only.raw_packet().get_payload_byte(PL_HEAT_SETPOINT), 0xA4);
  expect_byte("heat set, cool unset: cool", heat_only.raw_packet().get_payload_byte(PL_COOL_SETPOINT), 0x00);

  ThermostatStateDownloadResponsePacket cool_only;
  cool_only.set_heat_setpoint(NAN).set_cool_setpoint(24.5f);
  expect_byte("cool set, heat unset: heat", cool_only.raw_packet().get_payload_byte(PL_HEAT_SETPOINT), 0x00);
  expect_byte("cool set, heat unset: cool", cool_only.raw_packet().get_payload_byte(PL_COOL_SETPOINT), 0xB1);
}

static void expect_temp(const char *what, float actual, float expected) {
  if (actual != expected) {
    printf("FAIL  %s: got %.2f, expected %.2f\n", what, actual, expected);
    failures++;
  } else {
    printf("ok    %s\n", what);
  }
}

// The MHK shows whole degrees Fahrenheit from its own table; mhk_temp_from_actual() picks the value that makes it
// show the right one. Setpoints that are not on the half-degree grid must be corrected like their rounded value.
static void test_mhk_fahrenheit_correction() {
  expect_temp("18.0 C is sent as 17.5", mhk_temp_from_actual(18.0f), 17.5f);
  expect_temp("64 F (17.78 C) is sent as 17.5", mhk_temp_from_actual(17.7778f), 17.5f);
  expect_temp("66 F (18.89 C) is sent as 18.5", mhk_temp_from_actual(18.8889f), 18.5f);
  expect_temp("16.0 C needs no correction", mhk_temp_from_actual(16.0f), 16.0f);
  expect_temp("61 F (16.11 C) is sent as 16.0", mhk_temp_from_actual(16.1111f), 16.0f);
  expect_temp("17.5 from the MHK is 18.0", mhk_temp_to_actual(17.5f), 18.0f);
}

// In enhanced mode the MHK keeps sending the setpoint it last uploaded until it adopts a state download.
static void test_mhk_resolve_target_temp() {
  MHKState mhk;
  expect_temp("nothing uploaded yet: passed through", mhk_resolve_target_temp(18.5f, mhk, 17.0f, 23.0f), 18.5f);

  mhk.heat_setpoint = 18.5f;
  mhk.cool_setpoint = 23.0f;
  expect_temp("in sync: passed through", mhk_resolve_target_temp(18.5f, mhk, 18.5f, 23.0f), 18.5f);
  expect_temp("stale heat setpoint is replaced", mhk_resolve_target_temp(18.5f, mhk, 17.0f, 23.0f), 17.0f);
  expect_temp("adapter setpoint off the grid is rounded", mhk_resolve_target_temp(18.5f, mhk, 17.2222f, 23.0f), 17.0f);
  expect_temp("sub-step difference is not a change", mhk_resolve_target_temp(18.5f, mhk, 18.6111f, 23.0f), 18.5f);
  expect_temp("stale cool setpoint is replaced", mhk_resolve_target_temp(23.0f, mhk, 18.5f, 24.0f), 24.0f);
  expect_temp("a new value from the MHK wins", mhk_resolve_target_temp(19.0f, mhk, 17.0f, 23.0f), 19.0f);
  expect_temp("unset adapter setpoint: passed through", mhk_resolve_target_temp(18.5f, mhk, NAN, 23.0f), 18.5f);
}

int main() {
  test_mhk_fahrenheit_correction();
  test_mhk_resolve_target_temp();
  test_state_download_setpoints();
  test_state_download_unset_setpoints();

  if (failures) {
    printf("%d check(s) failed\n", failures);
    return 1;
  }
  printf("all checks passed\n");
  return 0;
}
