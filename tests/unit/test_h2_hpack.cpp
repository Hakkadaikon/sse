extern "C" {
#include "http2/h2_hpack.h"
}
#undef value
#include <gtest/gtest.h>
#include <cstring>

// =============================================================================
// Static Table Lookup Tests
// =============================================================================

class H2HpackStaticTableTest : public ::testing::Test {
protected:
};

// 1. Index 1 is ":authority" with empty value (RFC 7541 Appendix A)
TEST_F(H2HpackStaticTableTest, StaticLookupIndex1_ReturnsAuthority) {
  const H2HpackStaticEntry* entry = h2_hpack_static_lookup(1);

  ASSERT_NE(entry, nullptr);
  EXPECT_STREQ(entry->name, ":authority");
  EXPECT_STREQ(entry->value, "");
}

// 2. Index 2 is ":method" with value "GET" (RFC 7541 Appendix A)
TEST_F(H2HpackStaticTableTest, StaticLookupIndex2_ReturnsMethodGet) {
  const H2HpackStaticEntry* entry = h2_hpack_static_lookup(2);

  ASSERT_NE(entry, nullptr);
  EXPECT_STREQ(entry->name, ":method");
  EXPECT_STREQ(entry->value, "GET");
}

// 3. Index 8 is ":status" with value "200" (RFC 7541 Appendix A)
TEST_F(H2HpackStaticTableTest, StaticLookupIndex8_ReturnsStatus200) {
  const H2HpackStaticEntry* entry = h2_hpack_static_lookup(8);

  ASSERT_NE(entry, nullptr);
  EXPECT_STREQ(entry->name, ":status");
  EXPECT_STREQ(entry->value, "200");
}

// 4. Index 61 is the last entry: "www-authenticate" with empty value
TEST_F(H2HpackStaticTableTest, StaticLookupIndex61_ReturnsWwwAuthenticate) {
  const H2HpackStaticEntry* entry = h2_hpack_static_lookup(61);

  ASSERT_NE(entry, nullptr);
  EXPECT_STREQ(entry->name, "www-authenticate");
  EXPECT_STREQ(entry->value, "");
}

// 5. Out-of-range indices return NULL
TEST_F(H2HpackStaticTableTest, StaticLookupOutOfRange_ReturnsNull) {
  EXPECT_EQ(h2_hpack_static_lookup(0), nullptr);
  EXPECT_EQ(h2_hpack_static_lookup(62), nullptr);
  EXPECT_EQ(h2_hpack_static_lookup(100), nullptr);
}

// 6. Find ":method" + "GET" returns index 2
TEST_F(H2HpackStaticTableTest, StaticFindByNameAndValue_ReturnsCorrectIndex) {
  uint32_t index = h2_hpack_static_find(":method", "GET");

  EXPECT_EQ(index, 2u);
}

// 7. Find "content-type" with NULL value returns name-only match (index 31)
TEST_F(H2HpackStaticTableTest, StaticFindByNameOnly_ReturnsNameMatchIndex) {
  uint32_t index = h2_hpack_static_find("content-type", NULL);

  EXPECT_EQ(index, 31u);
}

// 8. Non-existent name returns 0
TEST_F(H2HpackStaticTableTest, StaticFindNotFound_ReturnsZero) {
  uint32_t index = h2_hpack_static_find("x-nonexistent-header", NULL);

  EXPECT_EQ(index, 0u);
}

// =============================================================================
// Integer Encoding/Decoding Tests (RFC 7541 Section 5.1)
// =============================================================================

class H2HpackIntegerTest : public ::testing::Test {
protected:
  uint8_t  buffer[16];
  uint32_t decoded_value;

  void SetUp() override {
    std::memset(buffer, 0, sizeof(buffer));
    decoded_value = 0;
  }
};

// 9. Encode small value (10) with 5-bit prefix fits in single byte
//    10 < 31 (2^5 - 1), so it should be a single byte: 0x0a
TEST_F(H2HpackIntegerTest, EncodeIntegerSmallValue_SingleByte) {
  size_t written = h2_hpack_encode_integer(10, 5, 0x00, buffer, sizeof(buffer));

  EXPECT_EQ(written, 1u);
  EXPECT_EQ(buffer[0], 0x0a);
}

// 10. Encode value exactly at prefix max (31 with 5-bit prefix) requires multi-byte
//     31 == 2^5 - 1, so first byte is 0x1f, second byte is 0x00
TEST_F(H2HpackIntegerTest, EncodeIntegerExactPrefix_MultiByte) {
  size_t written = h2_hpack_encode_integer(31, 5, 0x00, buffer, sizeof(buffer));

  EXPECT_GE(written, 2u);
  EXPECT_EQ(buffer[0] & 0x1f, 0x1f);
  EXPECT_EQ(buffer[1], 0x00);
}

// 11. Encode value 1337 with 5-bit prefix (RFC 7541 C.1.3)
//     Expected encoding: 0x1f 0x9a 0x0a
TEST_F(H2HpackIntegerTest, EncodeIntegerLargeValue_RFC7541Example) {
  size_t written = h2_hpack_encode_integer(1337, 5, 0x00, buffer, sizeof(buffer));

  EXPECT_EQ(written, 3u);
  EXPECT_EQ(buffer[0], 0x1f);
  EXPECT_EQ(buffer[1], 0x9a);
  EXPECT_EQ(buffer[2], 0x0a);
}

// 12. Decode single byte integer: value 10 with 5-bit prefix
TEST_F(H2HpackIntegerTest, DecodeIntegerSmallValue_SingleByte) {
  buffer[0] = 0x0a;

  size_t consumed = h2_hpack_decode_integer(buffer, 1, 5, &decoded_value);

  EXPECT_EQ(consumed, 1u);
  EXPECT_EQ(decoded_value, 10u);
}

// 13. Decode multi-byte integer: RFC 7541 C.1.3 example (1337)
//     Input bytes: 0x1f 0x9a 0x0a
TEST_F(H2HpackIntegerTest, DecodeIntegerMultiByte_RFC7541Example) {
  buffer[0] = 0x1f;
  buffer[1] = 0x9a;
  buffer[2] = 0x0a;

  size_t consumed = h2_hpack_decode_integer(buffer, 3, 5, &decoded_value);

  EXPECT_EQ(consumed, 3u);
  EXPECT_EQ(decoded_value, 1337u);
}

// 14. Round-trip: encode then decode should recover original value
TEST_F(H2HpackIntegerTest, EncodeDecodeRoundTrip_ValuePreserved) {
  const uint32_t original = 42;

  size_t written  = h2_hpack_encode_integer(original, 5, 0x00, buffer, sizeof(buffer));
  ASSERT_GT(written, 0u);

  size_t consumed = h2_hpack_decode_integer(buffer, written, 5, &decoded_value);
  EXPECT_GT(consumed, 0u);
  EXPECT_EQ(decoded_value, original);
}

// =============================================================================
// HPACK Encode/Decode Tests
// =============================================================================

class H2HpackEncodeDecodeTest : public ::testing::Test {
protected:
  uint8_t          encode_buffer[H2_HPACK_ENCODE_BUFFER_CAP];
  H2HpackHeaderList headers;

  void SetUp() override {
    std::memset(encode_buffer, 0, sizeof(encode_buffer));
    std::memset(&headers, 0, sizeof(headers));
  }
};

// 15. Encode indexed header :status 200 (static table index 8)
//     Indexed header representation: top bit set, index 8 -> 0x80 | 0x08 = 0x88
TEST_F(H2HpackEncodeDecodeTest, EncodeIndexedHeader_Status200) {
  headers.count = 1;
  std::strcpy(headers.headers[0].name, ":status");
  std::strcpy(headers.headers[0].value, "200");

  size_t written = h2_hpack_encode(&headers, encode_buffer, sizeof(encode_buffer));

  ASSERT_GT(written, 0u);
  EXPECT_EQ(encode_buffer[0], 0x88);
}

// 16. Encode SSE response headers produces non-zero output
TEST_F(H2HpackEncodeDecodeTest, EncodeSSEResponseHeaders_NonZeroResult) {
  size_t written = h2_hpack_encode_sse_response_headers(
      encode_buffer, sizeof(encode_buffer));

  EXPECT_GT(written, 0u);
}

// 17. Encode SSE response headers with CORS origin produces non-zero output
TEST_F(H2HpackEncodeDecodeTest, EncodeSSEResponseHeadersWithCors_NonZeroResult) {
  size_t written = h2_hpack_encode_sse_response_headers_with_cors(
      encode_buffer, sizeof(encode_buffer), "https://example.com");

  EXPECT_GT(written, 0u);
}

// 18. Decode indexed header byte 0x88 yields :status 200
TEST_F(H2HpackEncodeDecodeTest, DecodeIndexedHeader_Status200) {
  encode_buffer[0] = 0x88;  // Indexed header: index 8 (:status 200)

  bool ok = h2_hpack_decode(encode_buffer, 1, &headers);

  ASSERT_TRUE(ok);
  ASSERT_GE(headers.count, 1u);
  EXPECT_STREQ(headers.headers[0].name, ":status");
  EXPECT_STREQ(headers.headers[0].value, "200");
}

// 19. Decode literal header with indexed name
//     Type: literal with incremental indexing (0x40 prefix)
//     Name index 1 (:authority), value "localhost"
TEST_F(H2HpackEncodeDecodeTest, DecodeLiteralWithIndexedName_Authority) {
  // 0x41 = 0x40 | 1 -> literal with incremental indexing, name index 1
  // followed by string length + "localhost"
  const char* val     = "localhost";
  size_t      val_len = std::strlen(val);
  size_t      pos     = 0;

  encode_buffer[pos++] = 0x41;                   // literal + indexed name 1
  encode_buffer[pos++] = static_cast<uint8_t>(val_len);  // value length (no Huffman)
  std::memcpy(&encode_buffer[pos], val, val_len);
  pos += val_len;

  bool ok = h2_hpack_decode(encode_buffer, static_cast<uint32_t>(pos), &headers);

  ASSERT_TRUE(ok);
  ASSERT_GE(headers.count, 1u);
  EXPECT_STREQ(headers.headers[0].name, ":authority");
  EXPECT_STREQ(headers.headers[0].value, "localhost");
}

// 20. Round-trip: encode header list then decode, verify headers match
TEST_F(H2HpackEncodeDecodeTest, EncodeDecodeRoundTrip_HeadersPreserved) {
  headers.count = 2;
  std::strcpy(headers.headers[0].name, ":status");
  std::strcpy(headers.headers[0].value, "200");
  std::strcpy(headers.headers[1].name, "content-type");
  std::strcpy(headers.headers[1].value, "text/event-stream");

  size_t written = h2_hpack_encode(&headers, encode_buffer, sizeof(encode_buffer));
  ASSERT_GT(written, 0u);

  H2HpackHeaderList decoded;
  std::memset(&decoded, 0, sizeof(decoded));

  bool ok = h2_hpack_decode(encode_buffer, static_cast<uint32_t>(written), &decoded);

  ASSERT_TRUE(ok);
  ASSERT_EQ(decoded.count, 2u);
  EXPECT_STREQ(decoded.headers[0].name, ":status");
  EXPECT_STREQ(decoded.headers[0].value, "200");
  EXPECT_STREQ(decoded.headers[1].name, "content-type");
  EXPECT_STREQ(decoded.headers[1].value, "text/event-stream");
}

// =============================================================================
// Huffman Decoding Tests
// =============================================================================

class H2HpackHuffmanTest : public ::testing::Test {
protected:
  char output[256];

  void SetUp() override {
    std::memset(output, 0, sizeof(output));
  }
};

// 21. Decode a known Huffman-encoded string
//     "www.example.com" Huffman-encoded (RFC 7541 C.4.1):
//     f1e3 c2e5 f23a 6ba0 ab90 f4ff
TEST_F(H2HpackHuffmanTest, HuffmanDecodeSimple_WwwExampleCom) {
  const uint8_t encoded[] = {
    0xf1, 0xe3, 0xc2, 0xe5, 0xf2, 0x3a,
    0x6b, 0xa0, 0xab, 0x90, 0xf4, 0xff
  };

  size_t decoded_len = h2_hpack_huffman_decode(
      encoded, sizeof(encoded), output, sizeof(output));

  EXPECT_GT(decoded_len, 0u);
  EXPECT_STREQ(output, "www.example.com");
}

// 22. Empty input returns 0
TEST_F(H2HpackHuffmanTest, HuffmanDecodeEmpty_ReturnsZero) {
  size_t decoded_len = h2_hpack_huffman_decode(NULL, 0, output, sizeof(output));

  EXPECT_EQ(decoded_len, 0u);
}
