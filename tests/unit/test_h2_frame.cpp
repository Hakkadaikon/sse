extern "C" {
#include "http2/h2_frame.h"
}
#undef value
#include <gtest/gtest.h>
#include <cstring>

class H2FrameTest : public ::testing::Test {
protected:
  uint8_t buffer[1024];

  void SetUp() override {
    std::memset(buffer, 0, sizeof(buffer));
  }
};

// --- Frame Header Encode/Decode ---

// 1. Encode a frame header and verify exactly 9 bytes are written
TEST_F(H2FrameTest, EncodeHeaderWritesNineBytes) {
  H2FrameHeader header = {};
  header.length    = 0;
  header.type      = H2_FRAME_DATA;
  header.flags     = H2_FLAG_NONE;
  header.stream_id = 1;

  size_t written = h2_frame_encode_header(&header, buffer, sizeof(buffer));

  EXPECT_EQ(written, static_cast<size_t>(H2_FRAME_HEADER_SIZE));
}

// 2. Encode length=16384, type=DATA, flags=0, stream_id=1
//    and verify the 9 bytes match RFC 7540 big-endian wire format:
//    Length (24-bit): 0x004000
//    Type (8-bit):    0x00
//    Flags (8-bit):   0x00
//    Stream ID (32-bit, R bit cleared): 0x00000001
TEST_F(H2FrameTest, EncodeHeaderBigEndian) {
  H2FrameHeader header = {};
  header.length    = 16384;
  header.type      = H2_FRAME_DATA;
  header.flags     = H2_FLAG_NONE;
  header.stream_id = 1;

  h2_frame_encode_header(&header, buffer, sizeof(buffer));

  // Length: 16384 = 0x004000 (3 bytes big-endian)
  EXPECT_EQ(buffer[0], 0x00);
  EXPECT_EQ(buffer[1], 0x40);
  EXPECT_EQ(buffer[2], 0x00);
  // Type: DATA = 0x00
  EXPECT_EQ(buffer[3], 0x00);
  // Flags: NONE = 0x00
  EXPECT_EQ(buffer[4], 0x00);
  // Stream ID: 1 = 0x00000001 (4 bytes big-endian, R bit = 0)
  EXPECT_EQ(buffer[5], 0x00);
  EXPECT_EQ(buffer[6], 0x00);
  EXPECT_EQ(buffer[7], 0x00);
  EXPECT_EQ(buffer[8], 0x01);
}

// 3. Encode then decode round-trip: all fields must match
TEST_F(H2FrameTest, DecodeHeaderRoundTrip) {
  H2FrameHeader original = {};
  original.length    = 256;
  original.type      = H2_FRAME_HEADERS;
  original.flags     = H2_FLAG_END_HEADERS;
  original.stream_id = 42;

  h2_frame_encode_header(&original, buffer, sizeof(buffer));

  H2FrameHeader decoded = {};
  bool result = h2_frame_decode_header(buffer, H2_FRAME_HEADER_SIZE, &decoded);

  EXPECT_TRUE(result);
  EXPECT_EQ(decoded.length, original.length);
  EXPECT_EQ(decoded.type, original.type);
  EXPECT_EQ(decoded.flags, original.flags);
  EXPECT_EQ(decoded.stream_id, original.stream_id);
}

// 4. Decode from hand-crafted RFC bytes:
//    Length=8, Type=PING(0x06), Flags=ACK(0x01), Stream=0
TEST_F(H2FrameTest, DecodeHeaderFromRFCBytes) {
  uint8_t raw[9] = {
    0x00, 0x00, 0x08,  // Length: 8
    0x06,              // Type: PING
    0x01,              // Flags: ACK
    0x00, 0x00, 0x00, 0x00  // Stream ID: 0
  };

  H2FrameHeader decoded = {};
  bool result = h2_frame_decode_header(raw, 9, &decoded);

  EXPECT_TRUE(result);
  EXPECT_EQ(decoded.length, 8u);
  EXPECT_EQ(decoded.type, H2_FRAME_PING);
  EXPECT_EQ(decoded.flags, H2_FLAG_ACK);
  EXPECT_EQ(decoded.stream_id, 0u);
}

// 5. Decode with NULL buffer returns false
TEST_F(H2FrameTest, DecodeHeaderNullReturnsError) {
  H2FrameHeader decoded = {};
  bool result = h2_frame_decode_header(NULL, 9, &decoded);

  EXPECT_FALSE(result);
}

// 6. Decode with buffer smaller than 9 bytes returns false
TEST_F(H2FrameTest, DecodeHeaderTooSmallBuffer) {
  uint8_t small[4] = {0x00, 0x00, 0x00, 0x00};
  H2FrameHeader decoded = {};

  bool result = h2_frame_decode_header(small, 4, &decoded);

  EXPECT_FALSE(result);
}

// --- Frame Encode (header + payload) ---

// 7. Full frame encoding includes header bytes followed by payload bytes
TEST_F(H2FrameTest, EncodeFrameIncludesPayload) {
  H2Frame frame = {};
  frame.header.length    = 5;
  frame.header.type      = H2_FRAME_DATA;
  frame.header.flags     = H2_FLAG_NONE;
  frame.header.stream_id = 1;
  frame.payload_length   = 5;
  std::memcpy(frame.payload, "hello", 5);

  size_t written = h2_frame_encode(&frame, buffer, sizeof(buffer));

  EXPECT_EQ(written, static_cast<size_t>(H2_FRAME_HEADER_SIZE + 5));
  // Verify payload appears after the 9-byte header
  EXPECT_EQ(std::memcmp(buffer + H2_FRAME_HEADER_SIZE, "hello", 5), 0);
}

// 8. Frame encode with buffer too small returns 0
TEST_F(H2FrameTest, EncodeFrameOverflowReturnsZero) {
  H2Frame frame = {};
  frame.header.length    = 5;
  frame.header.type      = H2_FRAME_DATA;
  frame.header.flags     = H2_FLAG_NONE;
  frame.header.stream_id = 1;
  frame.payload_length   = 5;
  std::memcpy(frame.payload, "hello", 5);

  uint8_t tiny[10] = {};  // 9 header + 5 payload = 14 needed, only 10 available
  size_t written = h2_frame_encode(&frame, tiny, sizeof(tiny));

  EXPECT_EQ(written, static_cast<size_t>(0));
}

// --- SETTINGS Frame ---

// 9. Build SETTINGS with 0 entries: 9-byte header, length=0, type=SETTINGS
TEST_F(H2FrameTest, BuildSettingsEmptyEntries) {
  H2Settings settings = {};
  settings.count = 0;

  size_t written = h2_frame_build_settings(&settings, buffer, sizeof(buffer));

  EXPECT_EQ(written, static_cast<size_t>(H2_FRAME_HEADER_SIZE));

  // Decode the header to verify fields
  H2FrameHeader decoded = {};
  h2_frame_decode_header(buffer, H2_FRAME_HEADER_SIZE, &decoded);

  EXPECT_EQ(decoded.length, 0u);
  EXPECT_EQ(decoded.type, H2_FRAME_SETTINGS);
  EXPECT_EQ(decoded.flags, H2_FLAG_NONE);
  EXPECT_EQ(decoded.stream_id, 0u);
}

// 10. Build SETTINGS with 2 entries: length=12, payload has correct id/value pairs
TEST_F(H2FrameTest, BuildSettingsWithEntries) {
  H2Settings settings = {};
  settings.count = 2;
  settings.entries[0].id    = H2_SETTINGS_MAX_CONCURRENT_STREAMS;
  settings.entries[0].value = 100;
  settings.entries[1].id    = H2_SETTINGS_INITIAL_WINDOW_SIZE;
  settings.entries[1].value = 65535;

  size_t written = h2_frame_build_settings(&settings, buffer, sizeof(buffer));

  // 9 header + 2*6 = 21 bytes total
  EXPECT_EQ(written, static_cast<size_t>(H2_FRAME_HEADER_SIZE + 12));

  // Decode header
  H2FrameHeader decoded = {};
  h2_frame_decode_header(buffer, H2_FRAME_HEADER_SIZE, &decoded);
  EXPECT_EQ(decoded.length, 12u);
  EXPECT_EQ(decoded.type, H2_FRAME_SETTINGS);

  // Verify first entry in payload (big-endian):
  // ID (2 bytes): 0x0003 = MAX_CONCURRENT_STREAMS
  // Value (4 bytes): 0x00000064 = 100
  const uint8_t* p = buffer + H2_FRAME_HEADER_SIZE;
  EXPECT_EQ(p[0], 0x00);
  EXPECT_EQ(p[1], 0x03);
  EXPECT_EQ(p[2], 0x00);
  EXPECT_EQ(p[3], 0x00);
  EXPECT_EQ(p[4], 0x00);
  EXPECT_EQ(p[5], 0x64);

  // Verify second entry:
  // ID (2 bytes): 0x0004 = INITIAL_WINDOW_SIZE
  // Value (4 bytes): 0x0000FFFF = 65535
  EXPECT_EQ(p[6], 0x00);
  EXPECT_EQ(p[7], 0x04);
  EXPECT_EQ(p[8], 0x00);
  EXPECT_EQ(p[9], 0x00);
  EXPECT_EQ(p[10], 0xFF);
  EXPECT_EQ(p[11], 0xFF);
}

// 11. Build SETTINGS ACK: 9 bytes, length=0, type=SETTINGS, flags=ACK
TEST_F(H2FrameTest, BuildSettingsAck) {
  size_t written = h2_frame_build_settings_ack(buffer, sizeof(buffer));

  EXPECT_EQ(written, static_cast<size_t>(H2_FRAME_HEADER_SIZE));

  H2FrameHeader decoded = {};
  h2_frame_decode_header(buffer, H2_FRAME_HEADER_SIZE, &decoded);

  EXPECT_EQ(decoded.length, 0u);
  EXPECT_EQ(decoded.type, H2_FRAME_SETTINGS);
  EXPECT_EQ(decoded.flags, H2_FLAG_ACK);
  EXPECT_EQ(decoded.stream_id, 0u);
}

// 12. Parse SETTINGS payload: 2 entries (12 bytes), verify id/value pairs
TEST_F(H2FrameTest, ParseSettingsPayload) {
  // Construct a 12-byte SETTINGS payload (2 entries, each 6 bytes)
  uint8_t payload[12] = {
    // Entry 1: HEADER_TABLE_SIZE (0x0001) = 4096 (0x00001000)
    0x00, 0x01, 0x00, 0x00, 0x10, 0x00,
    // Entry 2: ENABLE_PUSH (0x0002) = 0 (0x00000000)
    0x00, 0x02, 0x00, 0x00, 0x00, 0x00
  };

  H2Settings settings = {};
  bool result = h2_frame_parse_settings(payload, 12, &settings);

  EXPECT_TRUE(result);
  EXPECT_EQ(settings.count, 2u);
  EXPECT_EQ(settings.entries[0].id, H2_SETTINGS_HEADER_TABLE_SIZE);
  EXPECT_EQ(settings.entries[0].value, 4096u);
  EXPECT_EQ(settings.entries[1].id, H2_SETTINGS_ENABLE_PUSH);
  EXPECT_EQ(settings.entries[1].value, 0u);
}

// --- WINDOW_UPDATE Frame ---

// 13. Build WINDOW_UPDATE: correct stream_id, type, 4-byte payload with increment
TEST_F(H2FrameTest, BuildWindowUpdate) {
  size_t written = h2_frame_build_window_update(3, 32768, buffer, sizeof(buffer));

  // 9 header + 4 payload = 13 bytes
  EXPECT_EQ(written, static_cast<size_t>(H2_FRAME_HEADER_SIZE + 4));

  H2FrameHeader decoded = {};
  h2_frame_decode_header(buffer, H2_FRAME_HEADER_SIZE, &decoded);

  EXPECT_EQ(decoded.type, H2_FRAME_WINDOW_UPDATE);
  EXPECT_EQ(decoded.length, 4u);
  EXPECT_EQ(decoded.stream_id, 3u);

  // Verify payload: increment=32768=0x00008000 (big-endian, R bit=0)
  const uint8_t* p = buffer + H2_FRAME_HEADER_SIZE;
  EXPECT_EQ(p[0], 0x00);
  EXPECT_EQ(p[1], 0x00);
  EXPECT_EQ(p[2], 0x80);
  EXPECT_EQ(p[3], 0x00);
}

// --- PING ACK Frame ---

// 14. Build PING ACK: type=PING, flags=ACK, 8-byte opaque data preserved
TEST_F(H2FrameTest, BuildPingAck) {
  uint8_t opaque[8] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};

  size_t written = h2_frame_build_ping_ack(opaque, buffer, sizeof(buffer));

  // 9 header + 8 payload = 17 bytes
  EXPECT_EQ(written, static_cast<size_t>(H2_FRAME_HEADER_SIZE + 8));

  H2FrameHeader decoded = {};
  h2_frame_decode_header(buffer, H2_FRAME_HEADER_SIZE, &decoded);

  EXPECT_EQ(decoded.type, H2_FRAME_PING);
  EXPECT_EQ(decoded.flags, H2_FLAG_ACK);
  EXPECT_EQ(decoded.length, 8u);
  EXPECT_EQ(decoded.stream_id, 0u);

  // Verify opaque data is preserved in payload
  EXPECT_EQ(std::memcmp(buffer + H2_FRAME_HEADER_SIZE, opaque, 8), 0);
}

// --- GOAWAY Frame ---

// 15. Build GOAWAY: type=GOAWAY, stream_id=0, last_stream_id + error_code in payload
TEST_F(H2FrameTest, BuildGoaway) {
  H2GoawayPayload goaway = {};
  goaway.last_stream_id = 7;
  goaway.error_code     = H2_NO_ERROR;
  goaway.debug_length   = 0;

  size_t written = h2_frame_build_goaway(&goaway, buffer, sizeof(buffer));

  // 9 header + 8 payload (4 last_stream_id + 4 error_code) = 17 bytes minimum
  EXPECT_GE(written, static_cast<size_t>(H2_FRAME_HEADER_SIZE + 8));

  H2FrameHeader decoded = {};
  h2_frame_decode_header(buffer, H2_FRAME_HEADER_SIZE, &decoded);

  EXPECT_EQ(decoded.type, H2_FRAME_GOAWAY);
  EXPECT_EQ(decoded.stream_id, 0u);

  // Verify last_stream_id (4 bytes, big-endian, R bit=0)
  const uint8_t* p = buffer + H2_FRAME_HEADER_SIZE;
  EXPECT_EQ(p[0], 0x00);
  EXPECT_EQ(p[1], 0x00);
  EXPECT_EQ(p[2], 0x00);
  EXPECT_EQ(p[3], 0x07);
  // Verify error_code (4 bytes, big-endian): NO_ERROR = 0
  EXPECT_EQ(p[4], 0x00);
  EXPECT_EQ(p[5], 0x00);
  EXPECT_EQ(p[6], 0x00);
  EXPECT_EQ(p[7], 0x00);
}

// 16. Parse GOAWAY payload: verify last_stream_id, error_code, debug_data
TEST_F(H2FrameTest, ParseGoaway) {
  // Construct a GOAWAY payload:
  // last_stream_id=5, error_code=PROTOCOL_ERROR(0x01), debug_data="bad"
  uint8_t payload[11] = {
    // Last-Stream-ID: 5 (big-endian)
    0x00, 0x00, 0x00, 0x05,
    // Error Code: PROTOCOL_ERROR = 1 (big-endian)
    0x00, 0x00, 0x00, 0x01,
    // Debug Data: "bad"
    'b', 'a', 'd'
  };

  H2GoawayPayload goaway = {};
  bool result = h2_frame_parse_goaway(payload, 11, &goaway);

  EXPECT_TRUE(result);
  EXPECT_EQ(goaway.last_stream_id, 5u);
  EXPECT_EQ(goaway.error_code, static_cast<uint32_t>(H2_PROTOCOL_ERROR));
  EXPECT_EQ(goaway.debug_length, 3u);
  EXPECT_EQ(std::memcmp(goaway.debug_data, "bad", 3), 0);
}

// --- RST_STREAM Frame ---

// 17. Build RST_STREAM: type=RST_STREAM, 4-byte error code in payload
TEST_F(H2FrameTest, BuildRstStream) {
  size_t written = h2_frame_build_rst_stream(3, H2_CANCEL, buffer, sizeof(buffer));

  // 9 header + 4 payload = 13 bytes
  EXPECT_EQ(written, static_cast<size_t>(H2_FRAME_HEADER_SIZE + 4));

  H2FrameHeader decoded = {};
  h2_frame_decode_header(buffer, H2_FRAME_HEADER_SIZE, &decoded);

  EXPECT_EQ(decoded.type, H2_FRAME_RST_STREAM);
  EXPECT_EQ(decoded.length, 4u);
  EXPECT_EQ(decoded.stream_id, 3u);

  // Verify error code: CANCEL = 0x08 (big-endian)
  const uint8_t* p = buffer + H2_FRAME_HEADER_SIZE;
  EXPECT_EQ(p[0], 0x00);
  EXPECT_EQ(p[1], 0x00);
  EXPECT_EQ(p[2], 0x00);
  EXPECT_EQ(p[3], 0x08);
}

// --- DATA Frame ---

// 18. Build DATA frame: type=DATA, stream_id set, payload content preserved
TEST_F(H2FrameTest, BuildDataFrame) {
  const uint8_t payload[] = "hello world";
  uint32_t payload_len = 11;

  size_t written = h2_frame_build_data(
    1, payload, payload_len, H2_FLAG_NONE, buffer, sizeof(buffer));

  EXPECT_EQ(written, static_cast<size_t>(H2_FRAME_HEADER_SIZE + payload_len));

  H2FrameHeader decoded = {};
  h2_frame_decode_header(buffer, H2_FRAME_HEADER_SIZE, &decoded);

  EXPECT_EQ(decoded.type, H2_FRAME_DATA);
  EXPECT_EQ(decoded.length, payload_len);
  EXPECT_EQ(decoded.stream_id, 1u);
  EXPECT_EQ(decoded.flags, H2_FLAG_NONE);

  // Verify payload content
  EXPECT_EQ(std::memcmp(buffer + H2_FRAME_HEADER_SIZE, "hello world", 11), 0);
}

// 19. Build DATA frame with END_STREAM flag set
TEST_F(H2FrameTest, BuildDataFrameWithEndStream) {
  const uint8_t payload[] = "fin";
  uint32_t payload_len = 3;

  size_t written = h2_frame_build_data(
    5, payload, payload_len, H2_FLAG_END_STREAM, buffer, sizeof(buffer));

  EXPECT_GT(written, static_cast<size_t>(0));

  H2FrameHeader decoded = {};
  h2_frame_decode_header(buffer, H2_FRAME_HEADER_SIZE, &decoded);

  EXPECT_EQ(decoded.type, H2_FRAME_DATA);
  EXPECT_EQ(decoded.flags, H2_FLAG_END_STREAM);
  EXPECT_EQ(decoded.stream_id, 5u);
}

// --- Validation ---

// 20. SETTINGS on non-zero stream returns PROTOCOL_ERROR
TEST_F(H2FrameTest, ValidateSettingsOnNonZeroStream) {
  H2FrameHeader header = {};
  header.length    = 0;
  header.type      = H2_FRAME_SETTINGS;
  header.flags     = H2_FLAG_NONE;
  header.stream_id = 1;  // SETTINGS must be on stream 0

  uint32_t error = h2_frame_validate(&header);

  EXPECT_EQ(error, static_cast<uint32_t>(H2_PROTOCOL_ERROR));
}

// 21. PING with length != 8 returns FRAME_SIZE_ERROR
TEST_F(H2FrameTest, ValidatePingWithBadLength) {
  H2FrameHeader header = {};
  header.length    = 4;  // PING must have exactly 8 bytes
  header.type      = H2_FRAME_PING;
  header.flags     = H2_FLAG_NONE;
  header.stream_id = 0;

  uint32_t error = h2_frame_validate(&header);

  EXPECT_EQ(error, static_cast<uint32_t>(H2_FRAME_SIZE_ERROR));
}

// 22. Valid frame returns H2_NO_ERROR
TEST_F(H2FrameTest, ValidateValidFrame) {
  H2FrameHeader header = {};
  header.length    = 8;
  header.type      = H2_FRAME_PING;
  header.flags     = H2_FLAG_NONE;
  header.stream_id = 0;

  uint32_t error = h2_frame_validate(&header);

  EXPECT_EQ(error, static_cast<uint32_t>(H2_NO_ERROR));
}
