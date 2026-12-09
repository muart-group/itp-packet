#include "itp_requests.h"

namespace itp_packet {

// Reads bytes into packet_buffer_ and when a whole packet is available, returns it.
// Note: If packet data is incomplete, eventually a second packet will arrive, be read as the (corrupt)
// contents of the first packet and rejected. The remainder of the second packet will be drained
// and packet three should be read as usual
std::optional<RawPacket> ITPPacketReader::check_for_packet() {
  if (buffer_position_ == 0) {
    // If we have no bytes yet, just read bytes until we get a control byte
    packet_buffer_[0] = 0;  // Reset control byte from last packet
    while (byte_provider_.available() >= PACKET_HEADER_SIZE &&
           byte_provider_.read_byte(&packet_buffer_[buffer_position_])) {
      if (packet_buffer_[0] == BYTE_CONTROL) {
        buffer_position_++;
        break;
      }
    }
  }

  if (buffer_position_ == 1) {
    // We waited to have a headers-worth of bytes, so go ahead and read them now (shouldn't need to wait here)
    byte_provider_.read_array(&packet_buffer_[1], PACKET_HEADER_SIZE - 1);
    buffer_position_ += (PACKET_HEADER_SIZE - 1);

    // Check that payload size is not too large
    if (packet_buffer_[PACKET_HEADER_INDEX_PAYLOAD_LENGTH] + PACKET_HEADER_SIZE + 1 > PACKET_MAX_SIZE) {
      // If it's too large, log a warning and drop this packet (it will be consumed by loop looking
      // for next control byte)
      ITP_LOGW(REQUESTS_TAG, "Payload length (%i) is larger than buffer!",
               packet_buffer_[PACKET_HEADER_INDEX_PAYLOAD_LENGTH]);
      buffer_position_ = 0;
      return std::nullopt;
    }
  }

  if (buffer_position_ == PACKET_HEADER_SIZE &&
      byte_provider_.available() >= packet_buffer_[PACKET_HEADER_INDEX_PAYLOAD_LENGTH] + 1) {
    // The rest of the packet has arrived, read it in (plus the checksum)

    if (!byte_provider_.read_array(&packet_buffer_[PACKET_HEADER_SIZE],
                                   packet_buffer_[PACKET_HEADER_INDEX_PAYLOAD_LENGTH] + 1)) {
      // If we were unable to read all of the bytes (*shouldn't* happen because we're checking
      // .available(), but just in case), drop this packet
      ITP_LOGW(REQUESTS_TAG, "Insufficient bytes available!");
      buffer_position_ = 0;
      return std::nullopt;
    }

    auto rp = RawPacket(packet_buffer_, PACKET_HEADER_SIZE + packet_buffer_[PACKET_HEADER_INDEX_PAYLOAD_LENGTH] + 1);
    ITP_LOGV(REQUESTS_TAG, "Received %x packet on %s.", rp.get_packet_type(), log_name_);

    if (rp.is_checksum_valid()) {
      buffer_position_ = 0;  // Reset buffer
      return rp;
    } else {
      ITP_LOGW(REQUESTS_TAG, "Invalid packet checksum for %s", rp.to_string().c_str());
      buffer_position_ = 0;  // Reset buffer
      return std::nullopt;
    }
  }

  return std::nullopt;  // No packet yet
}

size_t ITPPacketReader::discard_pending_bytes() {
  size_t discarded = buffer_position_;
  buffer_position_ = 0;

  uint8_t dropped_byte;
  while (byte_provider_.available() > 0 && byte_provider_.read_byte(&dropped_byte)) {
    discarded++;
  }

  return discarded;
}

}  // namespace itp_packet