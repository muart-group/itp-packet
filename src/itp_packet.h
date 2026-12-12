#pragma once

#include "itp_rawpacket.h"
#include "itp_utils.h"
#include <array>
#include <cstring>
#include <optional>
#include <sstream>
#include <string>

namespace itp_packet {
static constexpr char PACKETS_TAG[] = "mitsubishi_itp.packets";

#define CONSOLE_COLOR_NONE "\033[0m"
#define CONSOLE_COLOR_GRAY "\033[0;30m"
#define CONSOLE_COLOR_GREEN "\033[0;32m"
#define CONSOLE_COLOR_PURPLE "\033[0;35m"
#define CONSOLE_COLOR_CYAN "\033[0;36m"
#define CONSOLE_COLOR_CYAN_BOLD "\033[1;36m"
#define CONSOLE_COLOR_WHITE "\033[0;37m"

// Defined as constant for use as a Custom Fan Mode
inline const char *FAN_MODE_VERYHIGH = "Very High";

// These are named to match with set fan speeds where possible.  "Very Low" is a special speed
// for e.g. preheating or thermal off.
const std::array<std::string, 7> ACTUAL_FAN_SPEED_NAMES = {"Off",  "Very Low",        "Low",  "Medium",
                                                           "High", FAN_MODE_VERYHIGH, "Quiet"};

const std::array<std::string, 5> THERMOSTAT_BATTERY_STATE_NAMES = {"OK", "Low", "Critical", "Replace", "Unknown"};

// Bounds-checked lookups for the tables above. The index comes straight off the wire, so a value this library
// doesn't know about must not be used to index the arrays directly.
inline const std::string &actual_fan_speed_name(uint8_t actual_fan_speed) {
  static const std::string unknown = "Unknown";
  return actual_fan_speed < ACTUAL_FAN_SPEED_NAMES.size() ? ACTUAL_FAN_SPEED_NAMES[actual_fan_speed] : unknown;
}

inline const std::string &thermostat_battery_state_name(uint8_t battery_state) {
  return THERMOSTAT_BATTERY_STATE_NAMES[battery_state < THERMOSTAT_BATTERY_STATE_NAMES.size()
                                            ? battery_state
                                            : THERMOSTAT_BATTERY_STATE_NAMES.size() - 1];
}

class PacketProcessor;

// Generic Base Packet wrapper over RawPacket
class Packet {
 public:
  // TODO: Can I hide these in favor of from_rawpacket?
  Packet(RawPacket &&pkt) : pkt_(std::move(pkt)) {};
  Packet();  // For optional<> construction

  // Only compares inner raw packet (ignoring extras like sequence_num and response_expected which should probably be
  // implemented elsewhere anyway)
  bool operator==(const Packet &other) const { return pkt_ == other.pkt_; }

  // Returns a (more) human-readable string of the packet
  virtual std::string to_string() const;

  // static bool validate_type(RawPacket &pkt) { return false; };  // No packet can be a generic packet, just return
  // false

  template<class PType> static std::optional<PType> try_from_raw(RawPacket &&pkt) {
    if (PType::validate_type(pkt))
      return PType(std::move(pkt));
    return std::nullopt;
  }

  // Is a response packet expected when this packet is sent.  Defaults to true since
  // most requests receive a response.
  // TODO: This should probably be inherent to the packet type rather than set dynamically
  // As far as we know ALL supported packets expect a response, and a lack of response is just a lack of support
  bool is_response_expected() const { return response_expected_; };
  void set_response_expected(bool expect_response) { response_expected_ = expect_response; };

  // Passthrough methods to RawPacket
  RawPacket &raw_packet() { return pkt_; };
  uint8_t get_packet_type() const { return pkt_.get_packet_type(); }
  bool is_checksum_valid() const { return pkt_.is_checksum_valid(); };

  // Returns flags (ONLY APPLICABLE FOR SOME COMMANDS)
  // TODO: Probably combine these a bit?
  uint8_t get_flags() const { return pkt_.get_payload_byte(PLINDEX_FLAGS); }
  uint8_t get_flags_2() const { return pkt_.get_payload_byte(PLINDEX_FLAGS2); }
  // Sets flags (ONLY APPLICABLE FOR SOME COMMANDS)
  void set_flags(uint8_t flag_value);
  // Adds a flag (ONLY APPLICABLE FOR SOME COMMANDS)
  void add_flag(uint8_t flag_to_add);
  // Adds a flag2 (ONLY APPLICABLE FOR SOME COMMANDS)
  void add_flag2(uint8_t flag2_to_add);

  void set_sequence(const uint8_t seq) { sequence_num_ = seq; }
  uint8_t get_sequence() const { return sequence_num_; }

 protected:
  static const int PLINDEX_FLAGS = 1;
  static const int PLINDEX_FLAGS2 = 2;

  RawPacket pkt_;
  static inline uint8_t next_seq_ = 0;
  uint8_t sequence_num_ = next_seq_++;  // Assign a new sequencenumber (not guaranteed contiguous)

 private:
  bool response_expected_ = true;
};

// Concrete class for unknown packets so that validate_type will return true.
class UnknownPacket : public Packet {
 public:
  using Packet::Packet;
  std::string to_string() const override { return Packet::to_string(); };
  static bool validate_type(const RawPacket &pkt) { return true; }
};

}  // namespace itp_packet
