#pragma once

#include "../itp_packet.h"

namespace itp_packet {

// Number of zone bytes in packet
static const uint8_t ZONE_BYTE_COUNT = 8;
static const int PLINDEX_ZONE_OFFSET = 3;

class ZoneGetResponsePacket : public Packet {
  using Packet::Packet;

 public:
  bool get_zone_active(uint8_t zone) const { return pkt_.get_payload_byte(PLINDEX_ZONE_OFFSET + zone) != 0; }

  std::string to_string() const override;
  static bool validate_type(const RawPacket &pkt) {
    return pkt.get_packet_type() == static_cast<uint8_t>(PacketType::GET_RESPONSE) &&
           pkt.get_command() == static_cast<uint8_t>(GetCommand::ZONE_STATE);
  }
};

class ZoneSetRequestPacket : public Packet {
  static const int PLINDEX_ZONE_MASK = 1;

 public:
  ZoneSetRequestPacket() : Packet(RawPacket(PacketType::SET_REQUEST, 16)) {
    pkt_.set_payload_byte(0, static_cast<uint8_t>(SetCommand::ZONE_STATE));
  }
  using Packet::Packet;

  // A request names one zone, as the stock wall controller does: it switches zones one at a time. The mask is
  // replaced, not added to, so a second call on the same packet leaves only the last zone named. Build a new packet
  // for each zone. Whether a unit would accept several zones in one request is not known.
  ZoneSetRequestPacket &set_zone_active(uint8_t zone, bool active);

  std::string to_string() const override;
};

}  // namespace itp_packet
