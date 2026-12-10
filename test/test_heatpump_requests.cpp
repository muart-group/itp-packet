// Host tests for how Heatpump pairs responses with requests, run against a simulated unit.
// Build and run with test/run.sh.
#include <cstdint>
#include <cstdio>
#include <deque>
#include <vector>

#include "itp_shim.h"
#include "itp_packets.h"
#include "itp_heatpump.h"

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

// Payload byte the simulated unit stamps on every response, so each one is distinct (the system state only
// forwards a packet to receivers when it differs from the last one of its type) and can be told apart in a test.
static const uint8_t PL_MARKER = 15;

static RawPacket response_for(uint8_t request_type, uint8_t command, uint8_t marker) {
  RawPacket response(static_cast<PacketType>(request_type + 0x20), 16);
  response.set_payload_byte(0, command);
  response.set_payload_byte(PL_MARKER, marker);
  return response;
}

// A heat pump on the other end of the UART: answers every request after response_delay_ms.
struct SimulatedUnit : ITPByteProvider {
  struct Pending {
    uint32_t due_ms;
    RawPacket response;
  };

  std::deque<uint8_t> rx;        // Bytes that have arrived and are waiting to be read
  std::vector<Pending> pending;  // Responses still "in transit"
  uint32_t response_delay_ms = 20;
  int late_request = -1;  // Number of the one request to answer after the library's 1000 ms timeout
  bool silent = false;    // Unplugged or powered off: requests go unanswered
  bool needs_connect = false;  // Restarted: answers nothing until it has had a connect request
  int requests = 0;
  int connect_requests = 0;
  bool ignore_zone_requests = false;  // Like equipment without zones: that one request never gets an answer
  int ignored = 0;
  uint8_t next_marker = 1;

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
    requests++;
    const bool is_connect = data[PACKET_HEADER_INDEX_PACKET_TYPE] == static_cast<uint8_t>(PacketType::CONNECT_REQUEST);
    if (is_connect)
      connect_requests++;
    if (silent)
      return;
    if (is_connect)
      needs_connect = false;
    else if (needs_connect)
      return;
    if (ignore_zone_requests && data[PACKET_HEADER_INDEX_PACKET_TYPE] == static_cast<uint8_t>(PacketType::GET_REQUEST) &&
        data[PACKET_HEADER_SIZE] == static_cast<uint8_t>(GetCommand::ZONE_STATE)) {
      ignored++;
      return;
    }
    const uint32_t delay = requests == late_request ? 1200 : response_delay_ms;
    if (next_marker == 0xEE)  // Reserved for the stale packet in test_stale_response_while_idle
      next_marker++;
    pending.push_back(
        {now_ms + delay, response_for(data[PACKET_HEADER_INDEX_PACKET_TYPE], data[PACKET_HEADER_SIZE], next_marker++)});
  }

  void push(const RawPacket &packet) {
    rx.insert(rx.end(), packet.get_bytes(), packet.get_bytes() + packet.get_length());
  }
  // Moves responses that are due onto the wire
  void tick() {
    for (auto it = pending.begin(); it != pending.end();) {
      if (it->due_ms <= now_ms) {
        push(it->response);
        it = pending.erase(it);
      } else {
        ++it;
      }
    }
  }
};

// Counts the update packets that make it through to the application
struct CountingReceiver : ITPPacketReceiver {
  int received = 0;
  bool saw_stale_run_state = false;

  void receive_packet(const CurrentTempGetResponsePacket &) override { received++; }
  void receive_packet(const ErrorStateGetResponsePacket &) override { received++; }
  void receive_packet(const SettingsGetResponsePacket &) override { received++; }
  void receive_packet(const StatusGetResponsePacket &) override { received++; }
  void receive_packet(const RunStateGetResponsePacket &packet) override {
    received++;
    // raw_packet() is not const, so look at a copy
    RunStateGetResponsePacket copy = packet;
    if (copy.raw_packet().get_payload_byte(PL_MARKER) == 0xEE)
      saw_stale_run_state = true;
  }
};

static void run(SimulatedUnit &unit, Heatpump &heatpump, uint32_t duration_ms) {
  for (uint32_t end_ms = now_ms + duration_ms; now_ms < end_ms; now_ms += 10) {
    unit.tick();
    heatpump.loop();
  }
}

static void test_is_response_to() {
  RawPacket get_settings(PacketType::GET_REQUEST, 16);
  get_settings.set_payload_byte(0, static_cast<uint8_t>(GetCommand::SETTINGS));
  RawPacket set_settings(PacketType::SET_REQUEST, 16);
  set_settings.set_payload_byte(0, static_cast<uint8_t>(SetCommand::SETTINGS));
  RawPacket connect(PacketType::CONNECT_REQUEST, 2);
  RawPacket unknown(static_cast<PacketType>(0x33), 16);

  const uint8_t settings = static_cast<uint8_t>(GetCommand::SETTINGS);
  const uint8_t status = static_cast<uint8_t>(GetCommand::STATUS);
  const uint8_t get_request = static_cast<uint8_t>(PacketType::GET_REQUEST);
  const uint8_t set_request = static_cast<uint8_t>(PacketType::SET_REQUEST);
  const uint8_t connect_request = static_cast<uint8_t>(PacketType::CONNECT_REQUEST);

  expect("get response for the same command", response_for(get_request, settings, 0).is_response_to(get_settings));
  expect("get response for another command", !response_for(get_request, status, 0).is_response_to(get_settings));
  expect("set response to a get request", !response_for(set_request, 0, 0).is_response_to(get_settings));
  expect("set response to a set request", response_for(set_request, 0, 0).is_response_to(set_settings));
  expect("get response to a set request", !response_for(get_request, settings, 0).is_response_to(set_settings));
  expect("connect response to a connect request", response_for(connect_request, 0, 0).is_response_to(connect));
  expect("get response to a connect request", !response_for(get_request, settings, 0).is_response_to(connect));
  expect("anything to a request of unknown type", response_for(get_request, settings, 0).is_response_to(unknown));
}

// One response that arrives after its request timed out must cost that one request, not every request after it.
static void test_late_response() {
  now_ms = 0;
  SimulatedUnit unit;
  ITPSystemState state;
  CountingReceiver receiver;
  state.register_receiver(&receiver);
  Heatpump heatpump(&unit, &state);

  run(unit, heatpump, 20000);  // Connect and settle into regular updates
  expect("updates are received before the late response", receiver.received > 0);

  unit.late_request = unit.requests + 1;
  const int requests_before = unit.requests;
  const int received_before = receiver.received;
  run(unit, heatpump, 60000);

  const int requests = unit.requests - requests_before;
  const int lost = requests - (receiver.received - received_before);
  printf("      %d requests after the late response, %d without a usable response\n", requests, lost);
  expect("requests keep being sent", requests >= 20);
  // The late one itself, plus at most one still in flight when the run ends
  expect("only the late request is lost", lost <= 2);
}

// A packet that turns up while nothing is being requested must not be taken as the answer to the next request,
// even when it is of the right type.
static void test_stale_response_while_idle() {
  now_ms = 0;
  SimulatedUnit unit;
  ITPSystemState state;
  CountingReceiver receiver;
  state.register_receiver(&receiver);
  Heatpump heatpump(&unit, &state);

  run(unit, heatpump, 20000);
  // Wait for the gap between updates
  while (!unit.pending.empty() || !unit.rx.empty())
    run(unit, heatpump, 10);
  run(unit, heatpump, 500);

  // Run state is the first request of each update
  unit.push(response_for(static_cast<uint8_t>(PacketType::GET_REQUEST), static_cast<uint8_t>(GetCommand::RUN_STATE),
                         0xEE));
  const int received_before = receiver.received;
  run(unit, heatpump, 20000);

  expect("updates continue after the stale packet", receiver.received > received_before);
  expect("the stale packet is not used", !receiver.saw_stale_run_state);
}

// A unit that stops answering must be noticed, reported as disconnected, and sent the connect handshake again.
static void test_reconnect_after_silence() {
  now_ms = 0;
  SimulatedUnit unit;
  ITPSystemState state;
  CountingReceiver receiver;
  state.register_receiver(&receiver);
  Heatpump heatpump(&unit, &state);

  run(unit, heatpump, 20000);
  expect("connected after start", state.is_connected());
  expect("one connect request at start", unit.connect_requests == 1);

  // The unit loses power: nothing is answered
  unit.silent = true;
  const uint32_t silent_from = now_ms;
  while (state.is_connected() && now_ms - silent_from < 300000)
    run(unit, heatpump, 10);
  printf("      reported disconnected after %u s of silence\n", (unsigned) ((now_ms - silent_from) / 1000));
  expect("a silent unit is reported as disconnected", !state.is_connected());
  expect("not before MAX_CONSECUTIVE_TIMEOUTS requests have timed out",
         now_ms - silent_from >= MAX_CONSECUTIVE_TIMEOUTS * 1000u);

  run(unit, heatpump, 30000);
  expect("connect requests are retried while it is silent", unit.connect_requests > 2);
  expect("still disconnected while it is silent", !state.is_connected());

  // Power returns: like a real unit after a restart, it answers nothing until it gets a connect request
  unit.silent = false;
  unit.needs_connect = true;
  const int received_before = receiver.received;
  run(unit, heatpump, 30000);
  expect("reconnected once the unit answers again", state.is_connected());
  expect("updates resume after reconnecting", receiver.received > received_before);
}

// A unit that never answers one kind of request (zones, on most equipment) must not be taken for a dead one.
static void test_unanswered_request_type_stays_connected() {
  now_ms = 0;
  SimulatedUnit unit;
  ITPSystemState state;
  Heatpump heatpump(&unit, &state);
  heatpump.enable_zones(true);
  unit.ignore_zone_requests = true;

  run(unit, heatpump, 600000);
  expect("zone requests went unanswered", unit.ignored > MAX_CONSECUTIVE_TIMEOUTS);
  expect("still connected with one request type never answered", state.is_connected());
  expect("no reconnect attempts", unit.connect_requests == 1);
}

int main() {
  test_is_response_to();
  test_late_response();
  test_stale_response_while_idle();
  test_reconnect_after_silence();
  test_unanswered_request_type_stays_connected();

  if (failures) {
    printf("%d check(s) failed\n", failures);
    return 1;
  }
  printf("all checks passed\n");
  return 0;
}
