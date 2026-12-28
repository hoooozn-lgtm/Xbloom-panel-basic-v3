#include "xbloom_protocol.h"

#include <assert.h>
#include <limits>

int main() {
  xb::Recipe r;
  r.n_pours = 1;
  r.cup_type = 3;
  r.dose_g = 15;
  r.pours[0].volume_ml = 75;
  r.pours[0].temp_c = 92;
  r.pours[0].flow = 3.0;
  r.pours[0].pattern = xb::PAT_CENTERED;
  assert(xb::validate(r) == nullptr);

  r.dose_g = std::numeric_limits<double>::quiet_NaN();
  assert(xb::validate(r) != nullptr);
  r.dose_g = 15;
  r.pours[0].volume_ml = std::numeric_limits<double>::infinity();
  assert(xb::validate(r) != nullptr);
  r.pours[0].volume_ml = 75;
  r.pours[0].temp_c = std::numeric_limits<double>::quiet_NaN();
  assert(xb::validate(r) != nullptr);
  r.pours[0].temp_c = 92;
  r.pours[0].flow = std::numeric_limits<double>::infinity();
  assert(xb::validate(r) != nullptr);

  assert(xb::refusal_reason(0) == nullptr);
  assert(xb::refusal_reason(0x01000000) != nullptr);

  const uint32_t payload = 0x12345678;
  xb::Bytes frame = xb::build_frame(20501, &payload, 1);
  // Convert the command-shaped test frame into the machine notification header.
  frame[1] = 0x02;
  frame[2] = 0x07;
  const uint16_t crc = xb::crc16(frame.data(), frame.size() - 2);
  frame[frame.size() - 2] = static_cast<uint8_t>(crc & 0xFF);
  frame[frame.size() - 1] = static_cast<uint8_t>(crc >> 8);
  xb::Assembler assembler;
  int received = 0;
  auto collect = [&](const xb::Bytes &) { ++received; };

  assembler.feed(frame.data(), 4, collect);
  assert(received == 0);
  assembler.feed(frame.data() + 4, frame.size() - 4, collect);
  assert(received == 1);

  frame.back() ^= 0x80;
  assembler.reset();
  received = 0;
  assembler.feed(frame.data(), frame.size(), collect);
  assert(received == 0);
  return 0;
}
