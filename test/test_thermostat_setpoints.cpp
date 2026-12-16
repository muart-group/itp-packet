// Host tests for which setpoint reaches the heat pump when an enhanced MHK's settings request and the adapter's
// setpoint disagree. An MHK2 uploads a setpoint changed at the wall about a second before the settings request that
// carries it. Build and run with test/run.sh.
#include <cmath>
#include <cstdint>

#include <gtest/gtest.h>

#include "host.h"
#include "itp_heatpump.h"
#include "itp_packets.h"
#include "itp_thermostat.h"

using namespace itp_packet;
using itp_test::FakeUart;
using itp_test::now_ms;

namespace {

// A heat pump that answers every request with an empty response of the right type
struct Unit : FakeUart {
  void write_array(const uint8_t *data, size_t len) override {
    FakeUart::write_array(data, len);
    RawPacket response(static_cast<PacketType>(data[PACKET_HEADER_INDEX_PACKET_TYPE] + 0x20), 16);
    response.set_payload_byte(0, data[PACKET_HEADER_SIZE]);
    push(response);
  }
};

// Keeps the target of the last settings request sent on to the heat pump
struct TargetReceiver : ITPPacketReceiver {
  using ITPPacketReceiver::receive_packet;
  float target = NAN;
  void receive_packet(const SettingsSetRequestPacket &packet) override { target = packet.get_target_temp(); }
};

uint8_t encoded(float deg_c) { return static_cast<uint8_t>(deg_c * 2 + 128); }

class ThermostatSetpoints : public itp_test::ClockTest {
 protected:
  Unit heatpump_uart;
  FakeUart thermostat_uart;
  ITPSystemState state;
  TargetReceiver receiver;
  Heatpump heatpump{&heatpump_uart, &state};
  Thermostat thermostat{&thermostat_uart, &heatpump, &state};

  void SetUp() override {
    ClockTest::SetUp();
    state.register_receiver(&receiver);
    thermostat.enchanced_mhk(true);
    run(1000);

    // Both sides agree on 19 and 25 °C, and the upload that said so is long past
    upload(19.0f, 25.0f);
    run(60000);
  }

  void run(uint32_t ms) {
    for (const uint32_t end = now_ms + ms; now_ms < end; now_ms += 10) {
      thermostat.loop();
      heatpump.loop();
    }
  }

  // The MHK uploads its setpoints. An MHK2 always sends both, whichever one was changed.
  void upload(float heat, float cool) {
    RawPacket packet(PacketType::SET_REQUEST, 16);
    packet.set_payload_byte(0, static_cast<uint8_t>(SetCommand::THERMOSTAT_STATE_UPLOAD));
    packet.set_payload_byte(1, 0x18);
    packet.set_payload_byte(8, encoded(heat));
    packet.set_payload_byte(9, encoded(cool));
    thermostat_uart.push(packet);
    run(100);
  }

  // The MHK sends a settings request with this target. Returns the target the heat pump is sent.
  float request(float target) {
    SettingsSetRequestPacket packet;
    packet.set_target_temperature(target);
    receiver.target = NAN;
    thermostat_uart.push(packet.raw_packet());
    run(500);
    return receiver.target;
  }
};

}  // namespace

TEST_F(ThermostatSetpoints, ASetpointChangedElsewhereIsNotUndone) {
  thermostat.set_heat_setpoint(17.0f);
  EXPECT_FLOAT_EQ(request(19.0f), 17.0f);
  EXPECT_FLOAT_EQ(request(19.0f), 17.0f) << "the MHK repeats itself until it adopts the new setpoint";
}

TEST_F(ThermostatSetpoints, AChangeAtTheWallIsSent) {
  upload(21.0f, 25.0f);
  run(1000);
  EXPECT_FLOAT_EQ(request(21.0f), 21.0f);
}

// The heat pump reports the setpoint it still has between the upload and the request
TEST_F(ThermostatSetpoints, AReadingBeforeTheRequestDoesNotUndoAHeatSetpointSetAtTheWall) {
  upload(21.0f, 25.0f);
  thermostat.set_heat_setpoint(20.0f);
  run(1000);
  EXPECT_FLOAT_EQ(request(21.0f), 21.0f);
  EXPECT_FLOAT_EQ(thermostat.get_heat_setpoint(), 21.0f) << "the next state download would take the MHK back";
  EXPECT_FLOAT_EQ(thermostat.get_cooldry_setpoint(), 25.0f);
}

TEST_F(ThermostatSetpoints, AReadingBeforeTheRequestDoesNotUndoACoolSetpointSetAtTheWall) {
  upload(19.0f, 23.0f);
  thermostat.set_cooldry_setpoint(24.0f);
  run(1000);
  EXPECT_FLOAT_EQ(request(23.0f), 23.0f);
  EXPECT_FLOAT_EQ(thermostat.get_cooldry_setpoint(), 23.0f);
  EXPECT_FLOAT_EQ(thermostat.get_heat_setpoint(), 19.0f);
}

// Only the request that follows the upload is the one from the wall
TEST_F(ThermostatSetpoints, AChangeElsewhereRightAfterTheRequestIsNotUndone) {
  upload(21.0f, 25.0f);
  run(1000);
  EXPECT_FLOAT_EQ(request(21.0f), 21.0f);
  thermostat.set_heat_setpoint(18.0f);
  EXPECT_FLOAT_EQ(request(21.0f), 18.0f);
}

TEST_F(ThermostatSetpoints, AnUploadWithNoRequestIsNotTrustedForLong) {
  upload(21.0f, 25.0f);
  thermostat.set_heat_setpoint(18.0f);
  run(10000);
  EXPECT_FLOAT_EQ(request(21.0f), 18.0f);
}

TEST_F(ThermostatSetpoints, ARequestForSomethingElseAfterAnUploadIsSentAsItIs) {
  upload(21.0f, 25.0f);
  run(1000);
  EXPECT_FLOAT_EQ(request(22.0f), 22.0f);
  EXPECT_FLOAT_EQ(thermostat.get_heat_setpoint(), 21.0f);
  EXPECT_FLOAT_EQ(thermostat.get_cooldry_setpoint(), 25.0f);
}
