#pragma once
// Minimal SNTP (RFC 4330) request/response handling. Pure C++, no Arduino,
// so it can be tested on a PC.
#include <stddef.h>
#include <stdint.h>

namespace ntp {

constexpr size_t kPacketSize = 48;

// Builds a client request. `token` goes in the transmit-timestamp field; a
// genuine server copies it back into the originate field, which lets us
// reject stray or spoofed replies.
void buildRequest(uint8_t out[kPacketSize], uint64_t token);

enum class Result {
  Ok,
  TooShort,
  NotServerMode,  // reply isn't mode 4 (server)
  Unsynchronized, // leap indicator 3: server says its own clock isn't set
  BadStratum,     // 0 = "kiss of death" / not usable, >15 invalid
  TokenMismatch,  // originate timestamp doesn't match what we sent
  ZeroTime,
};

// Parses a reply. On success writes Unix seconds (UTC) and microseconds.
// Handles the 2036 NTP era rollover.
Result parseReply(const uint8_t* buf, size_t len, uint64_t token, int64_t& unixSec,
                  uint32_t& micros);

const char* resultName(Result r);

}  // namespace ntp
