// Host tests for how Heatpump pairs responses with requests, run against a simulated unit.
// Build and run with test/run.sh.
#include <cstdint>
#include <deque>
#include <vector>

#include <gtest/gtest.h>

#include "host.h"
#include "itp_shim.h"
#include "itp_packets.h"
#include "itp_heatpump.h"

using namespace itp_packet;
using itp_test::now_ms;

namespace {

// Payload byte the simulated unit stamps on every response, so each one is distinct (the system state only
// forwards a packet to receivers when it differs from the last one of its type) and can be told apart in a test.
const uint8_t PL_MARKER = 15;

RawPacket response_for(uint8_t request_type, uint8_t command, uint8_t marker) {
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
  int late_request = -1;       // Number of the one request to answer after the library's 1000 ms timeout
  bool silent = false;         // Unplugged or powered off: requests go unanswered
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
    if (ignore_zone_requests &&
        data[PACKET_HEADER_INDEX_PACKET_TYPE] == static_cast<uint8_t>(PacketType::GET_REQUEST) &&
        data[PACKET_HEADER_SIZE] == static_cast<uint8_t>(GetCommand::ZONE_STATE)) {
      ignored++;
      return;
    }
    const uint32_t delay = requests == late_request ? 1200 : response_delay_ms;
    if (next_marker == 0xEE)  // Reserved for the stale packet in IgnoresStaleResponseWhileIdle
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

void run(SimulatedUnit &unit, Heatpump &heatpump, uint32_t duration_ms) {
  for (uint32_t end_ms = now_ms + duration_ms; now_ms < end_ms; now_ms += 10) {
    unit.tick();
    heatpump.loop();
  }
}

TEST(RawPacket, IsResponseTo) {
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

  EXPECT_TRUE(response_for(get_request, settings, 0).is_response_to(get_settings)) << "get response, same command";
  EXPECT_FALSE(response_for(get_request, status, 0).is_response_to(get_settings)) << "get response, other command";
  EXPECT_FALSE(response_for(set_request, 0, 0).is_response_to(get_settings)) << "set response to a get request";
  EXPECT_TRUE(response_for(set_request, 0, 0).is_response_to(set_settings)) << "set response to a set request";
  EXPECT_FALSE(response_for(get_request, settings, 0).is_response_to(set_settings)) << "get response to a set request";
  EXPECT_TRUE(response_for(connect_request, 0, 0).is_response_to(connect)) << "connect response to a connect request";
  EXPECT_FALSE(response_for(get_request, settings, 0).is_response_to(connect)) << "get response to a connect request";
  EXPECT_TRUE(response_for(get_request, settings, 0).is_response_to(unknown)) << "anything to an unknown request type";
}

// A simulated unit, the system state with a receiver counting what gets through, and the Heatpump under test.
class HeatpumpRequests : public itp_test::ClockTest {
 protected:
  void SetUp() override {
    ClockTest::SetUp();
    state.register_receiver(&receiver);
  }
  void run_for(uint32_t duration_ms) { run(unit, heatpump, duration_ms); }

  SimulatedUnit unit;
  ITPSystemState state;
  CountingReceiver receiver;
  Heatpump heatpump{&unit, &state};
};

// One response that arrives after its request timed out must cost that one request, not every request after it.
TEST_F(HeatpumpRequests, LateResponseCostsOnlyItsOwnRequest) {
  run_for(20000);  // Connect and settle into regular updates
  ASSERT_GT(receiver.received, 0) << "no updates before the late response";

  unit.late_request = unit.requests + 1;
  const int requests_before = unit.requests;
  const int received_before = receiver.received;
  run_for(60000);

  const int requests = unit.requests - requests_before;
  const int lost = requests - (receiver.received - received_before);
  EXPECT_GE(requests, 20) << "requests stopped being sent";
  // The late one itself, plus at most one still in flight when the run ends
  EXPECT_LE(lost, 2) << "of " << requests << " requests after the late response";
}

// A packet that turns up while nothing is being requested must not be taken as the answer to the next request,
// even when it is of the right type.
TEST_F(HeatpumpRequests, IgnoresStaleResponseWhileIdle) {
  run_for(20000);
  // Wait for the gap between updates
  while (!unit.pending.empty() || !unit.rx.empty())
    run_for(10);
  run_for(500);

  // Run state is the first request of each update
  unit.push(
      response_for(static_cast<uint8_t>(PacketType::GET_REQUEST), static_cast<uint8_t>(GetCommand::RUN_STATE), 0xEE));
  const int received_before = receiver.received;
  run_for(20000);

  EXPECT_GT(receiver.received, received_before) << "updates stopped after the stale packet";
  EXPECT_FALSE(receiver.saw_stale_run_state) << "the stale packet was used";
}

// A unit that stops answering must be noticed, reported as disconnected, and sent the connect handshake again.
TEST_F(HeatpumpRequests, ReconnectsAfterSilence) {
  run_for(20000);
  ASSERT_TRUE(state.is_connected());
  EXPECT_EQ(unit.connect_requests, 1);

  // The unit loses power: nothing is answered
  unit.silent = true;
  const uint32_t silent_from = now_ms;
  while (state.is_connected() && now_ms - silent_from < 300000)
    run_for(10);
  EXPECT_FALSE(state.is_connected()) << "a silent unit was not reported as disconnected";
  EXPECT_GE(now_ms - silent_from, MAX_CONSECUTIVE_TIMEOUTS * 1000u)
      << "disconnected before MAX_CONSECUTIVE_TIMEOUTS requests had timed out";

  run_for(30000);
  EXPECT_GT(unit.connect_requests, 2) << "connect requests were not retried while it was silent";
  EXPECT_FALSE(state.is_connected());

  // Power returns: like a real unit after a restart, it answers nothing until it gets a connect request
  unit.silent = false;
  unit.needs_connect = true;
  const int received_before = receiver.received;
  run_for(30000);
  EXPECT_TRUE(state.is_connected()) << "did not reconnect once the unit answered again";
  EXPECT_GT(receiver.received, received_before) << "updates did not resume after reconnecting";
}

// A unit that never answers one kind of request (zones, on most equipment) must not be taken for a dead one.
TEST_F(HeatpumpRequests, UnansweredRequestTypeStaysConnected) {
  heatpump.enable_zones(true);
  unit.ignore_zone_requests = true;

  run_for(600000);
  EXPECT_GT(unit.ignored, MAX_CONSECUTIVE_TIMEOUTS) << "zone requests should have gone unanswered";
  EXPECT_TRUE(state.is_connected());
  EXPECT_EQ(unit.connect_requests, 1) << "it tried to reconnect";
}

}  // namespace
