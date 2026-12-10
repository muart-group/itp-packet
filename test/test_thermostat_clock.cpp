// Host tests for the time an enhanced MHK is given in the state download response. An MHK2 adopts any time it is
// sent, so without a time source the timestamp has to stay zeroed. Build and run with test/run.sh.
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <deque>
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

// Payload bytes of the state download response (see packets/thermostat.h)
static const uint8_t PL_TIMESTAMP = 1;
static const uint8_t PL_HEAT_SETPOINT = 7;
static const uint8_t PL_FLAGS = 10;

// A UART stand-in: bytes pushed to rx are what the library reads; everything it writes is kept in written.
struct FakeUart : ITPByteProvider {
  std::deque<uint8_t> rx;
  std::vector<std::vector<uint8_t>> written;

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
  void write_array(const uint8_t *data, size_t len) override { written.emplace_back(data, data + len); }
  void push(const RawPacket &packet) {
    rx.insert(rx.end(), packet.get_bytes(), packet.get_bytes() + packet.get_length());
  }
};

// Asks an enhanced thermostat for a state download and returns the response's payload (empty if none came).
static std::vector<uint8_t> state_download(Thermostat &thermostat, FakeUart &thermostat_uart) {
  thermostat_uart.written.clear();
  RawPacket request(PacketType::GET_REQUEST, 16);
  request.set_payload_byte(0, static_cast<uint8_t>(GetCommand::THERMOSTAT_STATE_DOWNLOAD));
  thermostat_uart.push(request);

  for (uint32_t end = now_ms + 2000; now_ms < end && thermostat_uart.written.empty(); now_ms += 10) {
    thermostat.loop();
  }
  if (thermostat_uart.written.empty())
    return {};
  const std::vector<uint8_t> &response = thermostat_uart.written.front();
  return std::vector<uint8_t>(response.begin() + PACKET_HEADER_SIZE, response.end() - 1);
}

// Sends the thermostat's periodic clock upload (flags 0x01) with the given packed timestamp.
static void clock_upload(Thermostat &thermostat, FakeUart &thermostat_uart, uint32_t packed) {
  RawPacket upload(PacketType::SET_REQUEST, 16);
  upload.set_payload_byte(0, static_cast<uint8_t>(SetCommand::THERMOSTAT_STATE_UPLOAD));
  upload.set_payload_byte(1, 0x01);
  for (uint8_t i = 0; i < 4; i++) {
    upload.set_payload_byte(2 + i, (packed >> (24 - 8 * i)) & 0xFF);
  }
  thermostat_uart.written.clear();
  thermostat_uart.push(upload);
  for (uint32_t end = now_ms + 2000; now_ms < end && thermostat_uart.written.empty(); now_ms += 10) {
    thermostat.loop();
  }
}

static uint32_t sent_timestamp(const std::vector<uint8_t> &payload) {
  return ((uint32_t) payload[PL_TIMESTAMP] << 24) | ((uint32_t) payload[PL_TIMESTAMP + 1] << 16) |
         ((uint32_t) payload[PL_TIMESTAMP + 2] << 8) | payload[PL_TIMESTAMP + 3];
}

static bool timestamp_is_zero(const std::vector<uint8_t> &payload) {
  return payload[PL_TIMESTAMP] == 0 && payload[PL_TIMESTAMP + 1] == 0 && payload[PL_TIMESTAMP + 2] == 0 &&
         payload[PL_TIMESTAMP + 3] == 0;
}

static void test_no_time_source() {
  FakeUart heatpump_uart, thermostat_uart;
  ITPSystemState state;
  Heatpump heatpump(&heatpump_uart, &state);
  Thermostat thermostat(&thermostat_uart, &heatpump, &state);
  thermostat.enchanced_mhk(true);
  thermostat.set_heat_setpoint(17.0f);

  const std::vector<uint8_t> payload = state_download(thermostat, thermostat_uart);
  expect("no time source: state download is answered", payload.size() == 16);
  if (payload.size() != 16)
    return;
  expect("no time source: timestamp is left zeroed", timestamp_is_zero(payload));
  expect("no time source: timestamp flags are not set", payload[PL_FLAGS] == 0x00);
  expect("no time source: setpoint is still sent", payload[PL_HEAT_SETPOINT] != 0x00);
}

static void test_time_source() {
  FakeUart heatpump_uart, thermostat_uart;
  ITPSystemState state;
  Heatpump heatpump(&heatpump_uart, &state);
  Thermostat thermostat(&thermostat_uart, &heatpump, &state);
  thermostat.enchanced_mhk(true);
  thermostat.set_heat_setpoint(17.0f);

  // First without a source, then with one: the time appears as soon as it is available
  std::vector<uint8_t> payload = state_download(thermostat, thermostat_uart);
  expect("before the time source is set: timestamp is zeroed", payload.size() == 16 && timestamp_is_zero(payload));

  thermostat.set_timestruct_source([]() {
    struct tm t {};
    t.tm_year = 126;  // 2026-12-10 09:40:35
    t.tm_mon = 11;
    t.tm_mday = 10;
    t.tm_hour = 9;
    t.tm_min = 40;
    t.tm_sec = 35;
    return t;
  });
  payload = state_download(thermostat, thermostat_uart);
  expect("time source: state download is answered", payload.size() == 16);
  if (payload.size() != 16)
    return;

  const uint32_t expected = ((126u - 117u) << 26) | (12u << 22) | (10u << 17) | (9u << 12) | (40u << 6) | 35u;
  const uint32_t sent = ((uint32_t) payload[PL_TIMESTAMP] << 24) | ((uint32_t) payload[PL_TIMESTAMP + 1] << 16) |
                        ((uint32_t) payload[PL_TIMESTAMP + 2] << 8) | payload[PL_TIMESTAMP + 3];
  expect("time source: timestamp is the source's time", sent == expected);
  expect("time source: flags unchanged from before", payload[PL_FLAGS] == 0x07);
}

// An MHK2 shows WAIT while the state downloads carry no time. Without a time source it is sent a clock started
// from the first time it reports after connecting, or from the placeholder if it reports none.
static void send_packet(Thermostat &thermostat, FakeUart &thermostat_uart, const RawPacket &packet) {
  thermostat_uart.written.clear();
  thermostat_uart.push(packet);
  for (uint32_t end = now_ms + 2000; now_ms < end && thermostat_uart.written.empty(); now_ms += 10) {
    thermostat.loop();
  }
}

static RawPacket hello() {
  RawPacket packet(PacketType::SET_REQUEST, 16);
  packet.set_payload_byte(0, static_cast<uint8_t>(SetCommand::THERMOSTAT_HELLO));
  return packet;
}

static uint32_t pack(uint32_t year, uint32_t mon, uint32_t day, uint32_t hour, uint32_t min, uint32_t sec) {
  return ((year - 2017) << 26) | (mon << 22) | (day << 17) | (hour << 12) | (min << 6) | sec;
}

static void test_fallback_clock() {
  FakeUart heatpump_uart, thermostat_uart;
  ITPSystemState state;
  Heatpump heatpump(&heatpump_uart, &state);
  Thermostat thermostat(&thermostat_uart, &heatpump, &state);
  thermostat.enchanced_mhk(true);

  // Before the MHK has reported anything there is nothing to send
  std::vector<uint8_t> payload = state_download(thermostat, thermostat_uart);
  expect("nothing reported yet: no time sent", payload.size() == 16 && timestamp_is_zero(payload));

  // It reports a running clock: every download from then on carries that clock, moved on by the time since
  uint32_t start = now_ms;
  clock_upload(thermostat, thermostat_uart, pack(2026, 12, 10, 11, 21, 39));
  now_ms = start + 5000;
  payload = state_download(thermostat, thermostat_uart);
  expect(
      "MHK with a clock: its clock is sent back, 5 s on",
      payload.size() == 16 && sent_timestamp(payload) == pack(2026, 12, 10, 11, 21, 44) && payload[PL_FLAGS] == 0x07);

  // Its later reports (which now follow the fallback clock) don't restart it
  clock_upload(thermostat, thermostat_uart, pack(2026, 12, 10, 11, 21, 40));
  now_ms = start + 65000;
  payload = state_download(thermostat, thermostat_uart);
  expect("fallback clock keeps running on its own",
         payload.size() == 16 && sent_timestamp(payload) == pack(2026, 12, 10, 11, 22, 44));

  // Through midnight, a month end and a year end
  now_ms = start + 65000 + 21u * 86400u * 1000u + 13u * 3600u * 1000u;  // + 21 days 13 hours
  payload = state_download(thermostat, thermostat_uart);
  expect("fallback clock rolls over the date",
         payload.size() == 16 && sent_timestamp(payload) == pack(2027, 1, 1, 0, 22, 44));

  // It reconnects (Hello) with no clock: nothing until it reports, then the placeholder, running
  send_packet(thermostat, thermostat_uart, hello());
  payload = state_download(thermostat, thermostat_uart);
  expect("after a Hello, before a new report: no time sent", payload.size() == 16 && timestamp_is_zero(payload));
  start = now_ms;
  clock_upload(thermostat, thermostat_uart, 0);
  now_ms = start + 9000;
  payload = state_download(thermostat, thermostat_uart);
  expect("MHK without a clock: placeholder sent, running",
         payload.size() == 16 && sent_timestamp(payload) == pack(2024, 1, 1, 0, 0, 9) && payload[PL_FLAGS] == 0x07);

  // Leap day
  send_packet(thermostat, thermostat_uart, hello());
  start = now_ms;
  clock_upload(thermostat, thermostat_uart, pack(2028, 2, 28, 23, 59, 58));
  now_ms = start + 4000;
  payload = state_download(thermostat, thermostat_uart);
  expect("fallback clock knows leap years",
         payload.size() == 16 && sent_timestamp(payload) == pack(2028, 2, 29, 0, 0, 2));

  // A real time always wins
  thermostat.set_timestruct_source([]() {
    struct tm t {};
    t.tm_year = 126;
    t.tm_mon = 11;
    t.tm_mday = 10;
    t.tm_hour = 11;
    t.tm_min = 14;
    return t;
  });
  payload = state_download(thermostat, thermostat_uart);
  expect("time source set: real time sent",
         payload.size() == 16 && sent_timestamp(payload) == pack(2026, 12, 10, 11, 14, 0));
}

// The MHK normally reports its clock within seconds of connecting. If it never does, it must not be left on WAIT.
static void test_fallback_clock_timeout() {
  FakeUart heatpump_uart, thermostat_uart;
  ITPSystemState state;
  Heatpump heatpump(&heatpump_uart, &state);
  Thermostat thermostat(&thermostat_uart, &heatpump, &state);
  thermostat.enchanced_mhk(true);

  // The wait runs from the first download that had no time to send
  uint32_t start = now_ms;
  std::vector<uint8_t> payload = state_download(thermostat, thermostat_uart);
  now_ms = start + 25000;
  payload = state_download(thermostat, thermostat_uart);
  expect("no report for 25 s: still no time sent", payload.size() == 16 && timestamp_is_zero(payload));

  now_ms = start + 35000;
  payload = state_download(thermostat, thermostat_uart);
  expect("no report for 30 s: placeholder sent",
         payload.size() == 16 && sent_timestamp(payload) == pack(2024, 1, 1, 0, 0, 0) && payload[PL_FLAGS] == 0x07);
  now_ms = start + 35000 + 20000;
  payload = state_download(thermostat, thermostat_uart);
  expect("placeholder keeps running", payload.size() == 16 && sent_timestamp(payload) == pack(2024, 1, 1, 0, 0, 20));

  // A Hello starts the wait again, and a report inside it is used as before
  send_packet(thermostat, thermostat_uart, hello());
  start = now_ms;
  payload = state_download(thermostat, thermostat_uart);
  expect("after a Hello: waiting for the MHK again", payload.size() == 16 && timestamp_is_zero(payload));
  now_ms = start + 20000;
  payload = state_download(thermostat, thermostat_uart);
  expect("20 s after the Hello: still waiting", payload.size() == 16 && timestamp_is_zero(payload));
  clock_upload(thermostat, thermostat_uart, pack(2026, 12, 10, 14, 30, 0));
  now_ms = start + 200000;
  payload = state_download(thermostat, thermostat_uart);
  expect("a report inside the wait: the MHK's clock is used, not the placeholder",
         payload.size() == 16 && (sent_timestamp(payload) >> 17) == (pack(2026, 12, 10, 0, 0, 0) >> 17));
}

int main() {
  test_no_time_source();
  test_time_source();
  test_fallback_clock();
  test_fallback_clock_timeout();

  if (failures) {
    printf("%d check(s) failed\n", failures);
    return 1;
  }
  printf("all checks passed\n");
  return 0;
}
