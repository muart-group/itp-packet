// Host tests for values the library can't assume are well-formed: bytes off the wire that index name tables,
// NaN temperatures, and a thermostat request relayed to the heat pump. Build and run with test/run.sh.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <string>
#include <vector>

#include "itp_shim.h"
#include "itp_packets.h"
#include "itp_heatpump.h"
#include "itp_thermostat.h"

static uint32_t now_ms = 0;

// The library expects the application to provide these.
namespace itp_packet {
void itp_log_write(LogLevel, const char *, const char *) {}
uint32_t itp_millis() { return now_ms; }
}  // namespace itp_packet

using namespace itp_packet;

static int failures = 0;

static void expect(const char *what, bool ok) {
  if (!ok) {
    printf("FAIL  %s\n", what);
    failures++;
  } else {
    printf("ok    %s\n", what);
  }
}

// Payload bytes (see packets/get.h and packets/thermostat.h)
static const uint8_t PL_RUN_STATE_ACTUAL_FAN = 4;
static const uint8_t PL_SENSOR_STATUS_BATTERY = 6;
static const uint8_t PL_STATE_UPLOAD_TIMESTAMP = 2;

static void test_name_lookups() {
  expect("known actual fan speed", actual_fan_speed_name(2) == "Low");
  expect("unknown actual fan speed", actual_fan_speed_name(9) == "Unknown");
  expect("known battery state", thermostat_battery_state_name(1) == "Low");
  expect("unknown battery state", thermostat_battery_state_name(7) == "Unknown");

  RawPacket run_state(PacketType::GET_RESPONSE, 16);
  run_state.set_payload_byte(0, static_cast<uint8_t>(GetCommand::RUN_STATE));
  run_state.set_payload_byte(PL_RUN_STATE_ACTUAL_FAN, 0x09);
  expect("run state with unknown fan speed prints",
         RunStateGetResponsePacket(std::move(run_state)).to_string().find("ActualFan:Unknown (9)") !=
             std::string::npos);

  RawPacket sensor_status(PacketType::SET_REQUEST, 16);
  sensor_status.set_payload_byte(0, static_cast<uint8_t>(SetCommand::THERMOSTAT_SENSOR_STATUS));
  sensor_status.set_payload_byte(PL_SENSOR_STATUS_BATTERY, 0x07);
  expect("sensor status with unknown battery state prints",
         ThermostatSensorStatusPacket(std::move(sensor_status)).to_string().find("MHK Battery: Unknown(7)") !=
             std::string::npos);
}

static void test_nan_temperatures() {
  expect("scale A: NaN encodes as 0x00", ITPUtils::deg_c_to_temp_scale_a(NAN) == 0x00);
  expect("scale A: 21.0 C still encodes as 0xAA", ITPUtils::deg_c_to_temp_scale_a(21.0f) == 0xAA);

  SettingsGetResponsePacket settings;
  settings.set_target_temperature(21.0f);
  SettingsGetResponsePacket settings_before = settings;
  settings.set_target_temperature(NAN);
  expect("settings response: NaN target leaves the packet unchanged", settings == settings_before);
  expect("settings response: target still 21.0 C", settings.get_target_temp() == 21.0f);

  CurrentTempGetResponsePacket current;
  current.set_current_temperature(19.5f);
  CurrentTempGetResponsePacket current_before = current;
  current.set_current_temperature(NAN);
  expect("current temp response: NaN leaves the packet unchanged", current == current_before);
  expect("current temp response: still 19.5 C", current.get_current_temp() == 19.5f);
}

static void test_state_upload_timestamp() {
  // 2026-12-09 08:29:39, packed the way the thermostat sends it (big-endian)
  const uint32_t encoded = ((126u - 117u) << 26) | (12u << 22) | (9u << 17) | (8u << 12) | (29u << 6) | 39u;
  RawPacket upload(PacketType::SET_REQUEST, 16);
  upload.set_payload_byte(0, static_cast<uint8_t>(SetCommand::THERMOSTAT_STATE_UPLOAD));
  for (uint8_t i = 0; i < 4; i++) {
    upload.set_payload_byte(PL_STATE_UPLOAD_TIMESTAMP + i, (encoded >> (24 - 8 * i)) & 0xFF);
  }
  struct tm ts = ThermostatStateUploadPacket(std::move(upload)).get_thermostat_timestamp();
  expect("state upload timestamp: date", ts.tm_year == 126 && ts.tm_mon == 11 && ts.tm_mday == 9);
  expect("state upload timestamp: time", ts.tm_hour == 8 && ts.tm_min == 29 && ts.tm_sec == 39);
  expect("state upload timestamp: other fields are zeroed", ts.tm_wday == 0 && ts.tm_yday == 0 && ts.tm_isdst == 0);
}

// A UART stand-in: bytes pushed to rx are what the library reads; everything it writes is kept in written.
struct FakeUart : ITPByteProvider {
  std::deque<uint8_t> rx;
  std::vector<std::vector<uint8_t>> written;
  bool echo_as_response = false;  // Act as a unit that answers every request with a response of the same command

  size_t available() override { return rx.size(); }
  bool read_byte(uint8_t *data) override { return read_array(data, 1); }
  bool read_array(uint8_t *data, size_t len) override {
    if (rx.size() < len)
      return false;
    for (size_t i = 0; i < len; i++) {
      data[i] = rx.front();
      rx.pop_front();
    }
    return true;
  }
  void write_array(const uint8_t *data, size_t len) override {
    written.emplace_back(data, data + len);
    if (echo_as_response) {
      RawPacket response(static_cast<PacketType>(data[PACKET_HEADER_INDEX_PACKET_TYPE] + 0x20), 16);
      response.set_payload_byte(0, data[PACKET_HEADER_SIZE]);
      push(response);
    }
  }
  void push(const RawPacket &packet) {
    rx.insert(rx.end(), packet.get_bytes(), packet.get_bytes() + packet.get_length());
  }
};

// Without enhanced_mhk, a thermostat's 0xAB request goes to the heat pump and the 0xAB response must come back.
static void test_thermostat_ab_request_is_relayed() {
  FakeUart heatpump_uart, thermostat_uart;
  heatpump_uart.echo_as_response = true;
  ITPSystemState state;
  Heatpump heatpump(&heatpump_uart, &state);
  Thermostat thermostat(&thermostat_uart, &heatpump, &state);

  RawPacket request(PacketType::GET_REQUEST, 16);
  request.set_payload_byte(0, static_cast<uint8_t>(GetCommand::THERMOSTAT_GET_AB));
  thermostat_uart.push(request);

  for (now_ms = 0; now_ms < 5000 && thermostat_uart.written.empty(); now_ms += 10) {
    thermostat.loop();
    heatpump.loop();
  }

  bool relayed = !thermostat_uart.written.empty();
  expect("0xAB request gets a response back to the thermostat", relayed);
  if (relayed) {
    const std::vector<uint8_t> &response = thermostat_uart.written.front();
    expect("0xAB response is a get response for 0xAB",
           response[PACKET_HEADER_INDEX_PACKET_TYPE] == static_cast<uint8_t>(PacketType::GET_RESPONSE) &&
               response[PACKET_HEADER_SIZE] == static_cast<uint8_t>(GetCommand::THERMOSTAT_GET_AB));
  }
}

int main() {
  test_name_lookups();
  test_nan_temperatures();
  test_state_upload_timestamp();
  test_thermostat_ab_request_is_relayed();

  if (failures) {
    printf("%d check(s) failed\n", failures);
    return 1;
  }
  printf("all checks passed\n");
  return 0;
}
