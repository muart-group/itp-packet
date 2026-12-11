// Host tests for the thermostat packets and the MHK temperature helpers. Build and run with test/run.sh.
#include <cmath>
#include <cstdint>

#include <gtest/gtest.h>

#include "itp_shim.h"
#include "itp_mhk.h"
#include "itp_packets.h"

using namespace itp_packet;

namespace {

// Payload bytes of ThermostatStateDownloadResponsePacket (see packets/thermostat.h)
const uint8_t PL_HEAT_SETPOINT = 7;
const uint8_t PL_COOL_SETPOINT = 8;

// As an int, so a failure prints a number and not a character
int payload_byte(ThermostatStateDownloadResponsePacket &packet, uint8_t index) {
  return packet.raw_packet().get_payload_byte(index);
}

TEST(StateDownload, EncodesSetpoints) {
  ThermostatStateDownloadResponsePacket both;
  both.set_heat_setpoint(18.0f).set_cool_setpoint(24.5f);
  EXPECT_EQ(payload_byte(both, PL_HEAT_SETPOINT), 0xA4) << "heat setpoint 18.0 C";
  EXPECT_EQ(payload_byte(both, PL_COOL_SETPOINT), 0xB1) << "cool setpoint 24.5 C";
}

// A setpoint that has never been set is NaN and must be sent as 0x00, not as whatever a NaN cast produces.
TEST(StateDownload, UnsetSetpointIsSentAsZero) {
  ThermostatStateDownloadResponsePacket heat_only;
  heat_only.set_heat_setpoint(18.0f).set_cool_setpoint(NAN);
  EXPECT_EQ(payload_byte(heat_only, PL_HEAT_SETPOINT), 0xA4);
  EXPECT_EQ(payload_byte(heat_only, PL_COOL_SETPOINT), 0x00);

  ThermostatStateDownloadResponsePacket cool_only;
  cool_only.set_heat_setpoint(NAN).set_cool_setpoint(24.5f);
  EXPECT_EQ(payload_byte(cool_only, PL_HEAT_SETPOINT), 0x00);
  EXPECT_EQ(payload_byte(cool_only, PL_COOL_SETPOINT), 0xB1);
}

// The MHK shows whole degrees Fahrenheit from its own table; mhk_temp_from_actual() picks the value that makes it
// show the right one. Setpoints that are not on the half-degree grid must be corrected like their rounded value.
TEST(MhkFahrenheit, CorrectsSetpointsSentToTheMhk) {
  EXPECT_FLOAT_EQ(mhk_temp_from_actual(18.0f), 17.5f) << "18.0 C";
  EXPECT_FLOAT_EQ(mhk_temp_from_actual(17.7778f), 17.5f) << "64 F (17.78 C)";
  EXPECT_FLOAT_EQ(mhk_temp_from_actual(18.8889f), 18.5f) << "66 F (18.89 C)";
  EXPECT_FLOAT_EQ(mhk_temp_from_actual(16.0f), 16.0f) << "16.0 C needs no correction";
  EXPECT_FLOAT_EQ(mhk_temp_from_actual(16.1111f), 16.0f) << "61 F (16.11 C)";
}

TEST(MhkFahrenheit, CorrectsSetpointsReceivedFromTheMhk) { EXPECT_FLOAT_EQ(mhk_temp_to_actual(17.5f), 18.0f); }

// In enhanced mode the MHK keeps sending the setpoint it last uploaded until it adopts a state download.
TEST(MhkResolveTargetTemp, PassesThroughBeforeAnyUpload) {
  MHKState mhk;
  EXPECT_FLOAT_EQ(mhk_resolve_target_temp(18.5f, mhk, 17.0f, 23.0f), 18.5f);
}

class MhkResolveTargetTempAfterUpload : public ::testing::Test {
 protected:
  void SetUp() override {
    mhk.heat_setpoint = 18.5f;
    mhk.cool_setpoint = 23.0f;
  }
  MHKState mhk;
};

TEST_F(MhkResolveTargetTempAfterUpload, PassesThroughWhenInSync) {
  EXPECT_FLOAT_EQ(mhk_resolve_target_temp(18.5f, mhk, 18.5f, 23.0f), 18.5f);
}

TEST_F(MhkResolveTargetTempAfterUpload, ReplacesStaleHeatSetpoint) {
  EXPECT_FLOAT_EQ(mhk_resolve_target_temp(18.5f, mhk, 17.0f, 23.0f), 17.0f);
}

TEST_F(MhkResolveTargetTempAfterUpload, ReplacesStaleCoolSetpoint) {
  EXPECT_FLOAT_EQ(mhk_resolve_target_temp(23.0f, mhk, 18.5f, 24.0f), 24.0f);
}

TEST_F(MhkResolveTargetTempAfterUpload, RoundsAdapterSetpointOffTheGrid) {
  EXPECT_FLOAT_EQ(mhk_resolve_target_temp(18.5f, mhk, 17.2222f, 23.0f), 17.0f);
}

TEST_F(MhkResolveTargetTempAfterUpload, IgnoresSubStepDifference) {
  EXPECT_FLOAT_EQ(mhk_resolve_target_temp(18.5f, mhk, 18.6111f, 23.0f), 18.5f);
}

TEST_F(MhkResolveTargetTempAfterUpload, NewValueFromTheMhkWins) {
  EXPECT_FLOAT_EQ(mhk_resolve_target_temp(19.0f, mhk, 17.0f, 23.0f), 19.0f);
}

TEST_F(MhkResolveTargetTempAfterUpload, PassesThroughWhenAdapterSetpointIsUnset) {
  EXPECT_FLOAT_EQ(mhk_resolve_target_temp(18.5f, mhk, NAN, 23.0f), 18.5f);
}

}  // namespace
