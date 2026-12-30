// Host tests that a thermostat's request reaches the heat pump and the heat pump's answer reaches the thermostat.
// Also covers what is answered from the cache, and when no response should be sent. Build and run with test/run.sh.
//
// The frames are captures from an MSZ-FS indoor unit with an MHK2 thermostat.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include "captures.h"
#include "host.h"
#include "itp_heatpump.h"
#include "itp_packets.h"
#include "itp_thermostat.h"

using namespace itp_packet;
using itp_test::FakeUart;
using itp_test::frame;
using itp_test::now_ms;

namespace {

// From the MHK2: asking for the settings, and setting power, mode and an 18 °C target
const char *const SETTINGS_GET_REQUEST = "[FC.42.01.30.10]02.00.00.00.00.00.00.00.00.00.00.00.00.00.00.00 7B";
const char *const SETTINGS_SET_REQUEST = "[FC.41.01.30.10]01.07.00.01.01.0D.FF.00.00.00.00.00.00.00.A4.00 C4";
const char *const SETTINGS_GET_REQUEST_COMPACT = "[FC.42.01.30.01]02 8A";
// From the unit
const char *const SETTINGS_RESPONSE = "[FC.62.01.30.10]02.00.00.01.01.0D.00.00.00.00.00.A4.00.00.00.00 A8";
const char *const SET_RESPONSE = "[FC.61.01.30.10]00.00.00.00.00.00.00.00.00.00.00.00.00.00.00.00 5E";

// A frame's bytes, as the UART keeps what is written to it
std::vector<uint8_t> bytes_of(const RawPacket &packet) {
  return std::vector<uint8_t>(packet.get_bytes(), packet.get_bytes() + packet.get_length());
}
std::vector<uint8_t> bytes_of(const char *text) { return bytes_of(frame(text)); }

// A heat pump on the other end of the UART. It answers a settings request and a set request with the captured
// frames, and anything else (the library's own connect and update requests) with an empty response of the right type.
struct Unit : FakeUart {
  void write_array(const uint8_t *data, size_t len) override {
    FakeUart::write_array(data, len);
    const uint8_t type = data[PACKET_HEADER_INDEX_PACKET_TYPE];
    const uint8_t command = data[PACKET_HEADER_SIZE];
    if (type == static_cast<uint8_t>(PacketType::GET_REQUEST) &&
        command == static_cast<uint8_t>(GetCommand::SETTINGS)) {
      push(frame(SETTINGS_RESPONSE));
    } else if (type == static_cast<uint8_t>(PacketType::SET_REQUEST)) {
      push(frame(SET_RESPONSE));
    } else {
      RawPacket response(static_cast<PacketType>(type + 0x20), 16);
      response.set_payload_byte(0, command);
      push(response);
    }
  }
};

// What the heat pump receives when the thermostat sends this request, with nothing cached or queued
std::vector<uint8_t> forwarded(const RawPacket &request) {
  FakeUart heatpump_uart, thermostat_uart;
  ITPSystemState state;
  Heatpump heatpump(&heatpump_uart, &state);
  Thermostat thermostat(&thermostat_uart, &heatpump, &state);
  thermostat_uart.push(request);
  thermostat.loop();
  heatpump.loop();
  return heatpump_uart.written.empty() ? std::vector<uint8_t>{} : heatpump_uart.written.front();
}

RawPacket get_request(uint8_t command, uint8_t payload_size) {
  return RawPacket(PacketType::GET_REQUEST, payload_size).set_payload_byte(0, command);
}

class ThermostatToHeatpump : public itp_test::ClockTest {
 protected:
  Unit heatpump_uart;
  FakeUart thermostat_uart;
  ITPSystemState state;
  Heatpump heatpump{&heatpump_uart, &state};
  Thermostat thermostat{&thermostat_uart, &heatpump, &state};

  // Lets both sides run until something has been written to the thermostat, or for five seconds of their time
  void run_until_the_thermostat_is_answered() {
    for (now_ms = 0; now_ms < 5000 && thermostat_uart.written.empty(); now_ms += 10) {
      thermostat.loop();
      heatpump.loop();
    }
  }

  void run_for(uint32_t ms) {
    for (const uint32_t end = now_ms + ms; now_ms < end; now_ms += 10) {
      thermostat.loop();
      heatpump.loop();
    }
  }

  bool reached_the_heatpump(const char *text) const {
    const auto &written = heatpump_uart.written;
    return std::find(written.begin(), written.end(), bytes_of(text)) != written.end();
  }
};

}  // namespace

TEST_F(ThermostatToHeatpump, GetRequestReachesTheHeatpumpAndItsResponseComesBack) {
  thermostat_uart.push(frame(SETTINGS_GET_REQUEST));
  run_until_the_thermostat_is_answered();

  EXPECT_TRUE(reached_the_heatpump(SETTINGS_GET_REQUEST_COMPACT));
  ASSERT_FALSE(thermostat_uart.written.empty()) << "nothing was sent back to the thermostat";
  EXPECT_EQ(thermostat_uart.written.front(), bytes_of(SETTINGS_RESPONSE));
}

TEST_F(ThermostatToHeatpump, GetRequestIsForwardedUnchangedWhenNotCompacting) {
  thermostat.compact_requests(false);
  thermostat_uart.push(frame(SETTINGS_GET_REQUEST));
  run_until_the_thermostat_is_answered();

  EXPECT_TRUE(reached_the_heatpump(SETTINGS_GET_REQUEST));
  ASSERT_FALSE(thermostat_uart.written.empty()) << "nothing was sent back to the thermostat";
  EXPECT_EQ(thermostat_uart.written.front(), bytes_of(SETTINGS_RESPONSE));
}

TEST_F(ThermostatToHeatpump, SetRequestReachesTheHeatpumpAndItsResponseComesBack) {
  thermostat_uart.push(frame(SETTINGS_SET_REQUEST));
  run_until_the_thermostat_is_answered();

  EXPECT_TRUE(reached_the_heatpump(SETTINGS_SET_REQUEST));
  ASSERT_FALSE(thermostat_uart.written.empty()) << "nothing was sent back to the thermostat";
  EXPECT_EQ(thermostat_uart.written.front(), bytes_of(SET_RESPONSE));
}

TEST_F(ThermostatToHeatpump, SetRequestIsAnsweredBeforeTheHeatpumpReceivesIt) {
  thermostat_uart.push(frame(SETTINGS_SET_REQUEST));
  thermostat.loop();

  EXPECT_TRUE(heatpump_uart.written.empty());
  ASSERT_EQ(thermostat_uart.written.size(), 1U);
  EXPECT_EQ(thermostat_uart.written.front(), bytes_of(SET_RESPONSE));
}

TEST_F(ThermostatToHeatpump, SetRequestsReachTheHeatpumpOnceAndInOrder) {
  RawPacket second = frame(SETTINGS_SET_REQUEST);
  second.set_payload_byte(3, 0);  // Power off
  thermostat_uart.push(frame(SETTINGS_SET_REQUEST));
  thermostat.loop();
  thermostat_uart.push(second);
  run_for(500);

  std::vector<std::vector<uint8_t>> sets;
  for (const auto &bytes : heatpump_uart.written) {
    if (bytes[PACKET_HEADER_INDEX_PACKET_TYPE] == static_cast<uint8_t>(PacketType::SET_REQUEST))
      sets.push_back(bytes);
  }
  EXPECT_EQ(sets, (std::vector<std::vector<uint8_t>>{bytes_of(SETTINGS_SET_REQUEST), bytes_of(second)}));
  EXPECT_EQ(thermostat_uart.written.size(), 2U);
}

TEST_F(ThermostatToHeatpump, SetRequestIsForwardedWhenTheCommandQueueIsFull) {
  for (size_t i = 0; i < MAX_INFLIGHT_COMMANDS; i++)
    ASSERT_TRUE(heatpump.send_command(ClimateCommand().power(false)));
  thermostat_uart.push(frame(SETTINGS_SET_REQUEST));
  run_for(500);

  EXPECT_TRUE(reached_the_heatpump(SETTINGS_SET_REQUEST));
}

TEST_F(ThermostatToHeatpump, GetRequestsWithOnlyPaddingAreCompacted) {
  for (const uint8_t command : {0x02, 0x03, 0x04, 0x06, 0x09, 0x15}) {
    EXPECT_EQ(forwarded(get_request(command, 16)), bytes_of(get_request(command, 1)));
  }
}

TEST_F(ThermostatToHeatpump, GetRequestsWithAnythingElseAreForwardedUnchanged) {
  for (uint8_t i = 1; i < 16; i++) {
    const RawPacket with_parameter = get_request(0x02, 16).set_payload_byte(i, 1);
    EXPECT_EQ(forwarded(with_parameter), bytes_of(with_parameter)) << "payload byte " << +i;
  }

  const RawPacket other_header = frame("[FC.42.01.31.10]02.00.00.00.00.00.00.00.00.00.00.00.00.00.00.00 7A");
  EXPECT_EQ(forwarded(other_header), bytes_of(other_header));
  const RawPacket other_length = get_request(0x02, 15);
  EXPECT_EQ(forwarded(other_length), bytes_of(other_length));
}

TEST_F(ThermostatToHeatpump, OtherGetRequestsAreForwardedUnchanged) {
  for (const uint8_t command : {0x20, 0x22, 0xa9, 0xab, 0xff}) {
    EXPECT_EQ(forwarded(get_request(command, 16)), bytes_of(get_request(command, 16)));
  }
}

TEST_F(ThermostatToHeatpump, NoResponseIsSentOnceTheNextRequestHasStarted) {
  thermostat_uart.push(frame(SETTINGS_GET_REQUEST));
  thermostat.loop();

  // The first byte of the next request arrives before the heat pump's response to the last one
  const RawPacket next = get_request(static_cast<uint8_t>(GetCommand::CURRENT_TEMP), 16);
  thermostat_uart.push(next.get_bytes(), 1);
  heatpump.loop();
  heatpump.loop();
  EXPECT_TRUE(state.check_heatpump_cache<SettingsGetResponsePacket>()) << "the response should still be cached";
  EXPECT_TRUE(thermostat_uart.written.empty());

  thermostat_uart.push(next.get_bytes() + 1, next.get_length() - 1);
  run_for(500);
  ASSERT_EQ(thermostat_uart.written.size(), 1U);
  EXPECT_EQ(thermostat_uart.written.front()[PACKET_HEADER_SIZE], next.get_command());
}

TEST_F(ThermostatToHeatpump, OnlyTheLastWaitingRequestIsAnswered) {
  state.cache_heatpump_packet(SettingsGetResponsePacket(frame(SETTINGS_RESPONSE)));
  thermostat_uart.push(frame(SETTINGS_GET_REQUEST));
  thermostat_uart.push(frame(SETTINGS_SET_REQUEST));
  thermostat_uart.push(frame(SETTINGS_GET_REQUEST));
  run_for(500);

  EXPECT_TRUE(reached_the_heatpump(SETTINGS_SET_REQUEST));
  ASSERT_EQ(thermostat_uart.written.size(), 1U);
  EXPECT_EQ(thermostat_uart.written.front(), bytes_of(SETTINGS_RESPONSE));
}

TEST_F(ThermostatToHeatpump, GetRequestIsAnsweredFromTheCacheUntilItIsTooOld) {
  state.cache_heatpump_packet(SettingsGetResponsePacket(frame(SETTINGS_RESPONSE)));

  // Answering from the cache must not make the cached value any newer
  for (const uint32_t age : {5000U, THERMOSTAT_MAX_CACHE_AGE}) {
    now_ms = age;
    thermostat_uart.written.clear();
    thermostat_uart.push(frame(SETTINGS_GET_REQUEST));
    thermostat.loop();
    ASSERT_EQ(thermostat_uart.written.size(), 1U) << "at " << age << " ms";
    EXPECT_EQ(thermostat_uart.written.front(), bytes_of(SETTINGS_RESPONSE));
  }

  now_ms = THERMOSTAT_MAX_CACHE_AGE + 1;
  thermostat_uart.written.clear();
  thermostat_uart.push(frame(SETTINGS_GET_REQUEST));
  thermostat.loop();
  EXPECT_TRUE(thermostat_uart.written.empty());
  heatpump.loop();
  EXPECT_TRUE(reached_the_heatpump(SETTINGS_GET_REQUEST_COMPACT));
}

TEST_F(ThermostatToHeatpump, MhkAdjustmentsDoNotChangeTheCache) {
  state.cache_heatpump_packet(SettingsGetResponsePacket(frame(SETTINGS_RESPONSE)));
  thermostat.enchanced_mhk(true);
  thermostat.set_auto_mode(1);
  thermostat.mhk_fahrenheit_correction(true);
  thermostat_uart.push(frame(SETTINGS_GET_REQUEST));
  thermostat.loop();

  SettingsGetResponsePacket adjusted(frame(SETTINGS_RESPONSE));
  adjusted.set_mode(SettingsSetRequestPacket::MODE_BYTE_AUTO);
  adjusted.set_target_temperature(mhk_temp_from_actual(18));
  ASSERT_EQ(thermostat_uart.written.size(), 1U);
  EXPECT_EQ(thermostat_uart.written.front(), bytes_of(adjusted.raw_packet()));

  auto cached = state.check_heatpump_cache<SettingsGetResponsePacket>();
  ASSERT_TRUE(cached);
  EXPECT_EQ(bytes_of(cached->raw_packet()), bytes_of(SETTINGS_RESPONSE));
}

// A unit that remembers its target temperature, so a stale answer can be told from a fresh one
struct UnitWithSettings : FakeUart {
  float target = 18;
  bool ignore_sets = false;

  void write_array(const uint8_t *data, size_t len) override {
    FakeUart::write_array(data, len);
    RawPacket request(data, len);
    const uint8_t type = request.get_packet_type();
    if (type == static_cast<uint8_t>(PacketType::SET_REQUEST)) {
      if (ignore_sets)
        return;
      target = SettingsSetRequestPacket(std::move(request)).get_target_temp();
      push(frame(SET_RESPONSE));
    } else if (type == static_cast<uint8_t>(PacketType::GET_REQUEST) &&
               request.get_command() == static_cast<uint8_t>(GetCommand::SETTINGS)) {
      SettingsGetResponsePacket response(frame(SETTINGS_RESPONSE));
      response.set_target_temperature(target);
      push(response.raw_packet());
    } else {
      RawPacket response(static_cast<PacketType>(type + 0x20), 16);
      response.set_payload_byte(0, request.get_command());
      push(response);
    }
  }
};

class SettingsAfterASet : public itp_test::ClockTest {
 protected:
  UnitWithSettings heatpump_uart;
  FakeUart thermostat_uart;
  ITPSystemState state;
  Heatpump heatpump{&heatpump_uart, &state};
  Thermostat thermostat{&thermostat_uart, &heatpump, &state};

  void run_for(uint32_t ms) {
    for (const uint32_t end = now_ms + ms; now_ms < end; now_ms += 10) {
      thermostat.loop();
      heatpump.loop();
    }
  }

  // Stops with a settings poll sent to the unit and its answer not yet read
  void run_until_a_settings_poll_is_in_flight() {
    const auto poll = bytes_of(SETTINGS_GET_REQUEST_COMPACT);
    for (now_ms = 0; now_ms < 30000; now_ms += 10) {
      heatpump.loop();
      if (!heatpump_uart.written.empty() && heatpump_uart.written.back() == poll)
        return;
    }
    FAIL() << "the heat pump was never polled for its settings";
  }

  void thermostat_sets_target(float degC) {
    SettingsSetRequestPacket request;
    request.set_target_temperature(degC);
    thermostat_uart.push(request.raw_packet());
  }

  // What the thermostat is told when it asks for the settings
  float target_the_thermostat_sees() {
    thermostat_uart.written.clear();
    thermostat_uart.push(frame(SETTINGS_GET_REQUEST));
    run_for(500);
    if (thermostat_uart.written.empty())
      return NAN;
    const auto &bytes = thermostat_uart.written.front();
    return SettingsGetResponsePacket(RawPacket(bytes.data(), bytes.size())).get_target_temp();
  }
};

TEST_F(SettingsAfterASet, AreNotAnsweredFromBeforeTheSet) {
  run_until_a_settings_poll_is_in_flight();
  run_for(200);  // The answer is cached
  thermostat_sets_target(25);
  run_for(200);

  EXPECT_FLOAT_EQ(target_the_thermostat_sees(), 25);
}

TEST_F(SettingsAfterASet, AreNotAnsweredByAPollThatWasInFlight) {
  run_until_a_settings_poll_is_in_flight();
  thermostat_sets_target(25);  // Queued behind the poll, whose answer still says 18
  run_for(200);

  EXPECT_FLOAT_EQ(target_the_thermostat_sees(), 25);
}

// The same, but for a set that doesn't come from the thermostat (e.g. from Home Assistant)
TEST_F(SettingsAfterASet, AreNotAnsweredFromBeforeACommand) {
  run_until_a_settings_poll_is_in_flight();
  ASSERT_TRUE(heatpump.send_command(ClimateCommand().target_temperature_degC(25)));
  run_for(200);

  EXPECT_FLOAT_EQ(target_the_thermostat_sees(), 25);
}

TEST_F(SettingsAfterASet, ShowTheOldTargetIfTheUnitNeverTookTheSet) {
  run_until_a_settings_poll_is_in_flight();
  run_for(200);
  heatpump_uart.ignore_sets = true;
  thermostat_sets_target(25);
  run_for(1500);  // Past the request timeout

  const size_t before = heatpump_uart.written.size();
  EXPECT_FLOAT_EQ(target_the_thermostat_sees(), 18);
  EXPECT_GT(heatpump_uart.written.size(), before) << "answered without asking the unit";
}
