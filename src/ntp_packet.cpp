#include "ntp_packet.h"

#include <string.h>

namespace ntp {

namespace {

constexpr int64_t kNtpToUnix = 2208988800LL;  // seconds from 1900 to 1970
constexpr int64_t kEra = 4294967296LL;         // 2^32 seconds

uint32_t be32(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}

uint64_t be64(const uint8_t* p) { return (uint64_t(be32(p)) << 32) | be32(p + 4); }

void putBe64(uint8_t* p, uint64_t v) {
  for (int i = 7; i >= 0; --i) {
    p[i] = uint8_t(v & 0xFF);
    v >>= 8;
  }
}

}  // namespace

void buildRequest(uint8_t out[kPacketSize], uint64_t token) {
  memset(out, 0, kPacketSize);
  out[0] = (0 << 6) | (4 << 3) | 3;  // LI = 0, version 4, mode 3 (client)
  putBe64(out + 40, token);          // transmit timestamp
}

Result parseReply(const uint8_t* buf, size_t len, uint64_t token, int64_t& unixSec,
                  uint32_t& micros) {
  if (len < kPacketSize) return Result::TooShort;
  const uint8_t li = buf[0] >> 6;
  const uint8_t mode = buf[0] & 0x07;
  const uint8_t stratum = buf[1];
  if (mode != 4) return Result::NotServerMode;
  if (li == 3) return Result::Unsynchronized;
  if (stratum == 0 || stratum > 15) return Result::BadStratum;
  if (be64(buf + 24) != token) return Result::TokenMismatch;

  const uint32_t secs = be32(buf + 40);  // server transmit timestamp
  const uint32_t frac = be32(buf + 44);
  if (secs == 0 && frac == 0) return Result::ZeroTime;

  // Era 0 ends in Feb 2036. Values below 2^31 are taken as era 1 (2036-2104).
  int64_t ntpSec = secs;
  if (secs < 0x80000000u) ntpSec += kEra;
  unixSec = ntpSec - kNtpToUnix;
  micros = uint32_t((uint64_t(frac) * 1000000ULL) >> 32);
  return Result::Ok;
}

const char* resultName(Result r) {
  switch (r) {
    case Result::Ok: return "ok";
    case Result::TooShort: return "reply too short";
    case Result::NotServerMode: return "not a server reply";
    case Result::Unsynchronized: return "server not synchronized";
    case Result::BadStratum: return "bad stratum";
    case Result::TokenMismatch: return "reply doesn't match request";
    case Result::ZeroTime: return "zero timestamp";
  }
  return "?";
}

}  // namespace ntp
