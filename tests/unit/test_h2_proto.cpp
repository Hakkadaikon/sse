extern "C" {
#include "http2/h2_proto.h"
#include "http2/h2_frame.h"
}
#undef value
#include <gtest/gtest.h>
#include <cstring>

class H2ProtoTest : public ::testing::Test {
protected:
  uint8_t buffer[4096];

  void SetUp() override {
    std::memset(buffer, 0, sizeof(buffer));
  }
};

// 1. Detect HTTP/2 connection preface
TEST_F(H2ProtoTest, DetectHTTP2Preface) {
  const char* preface = "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n";
  std::memcpy(buffer, preface, H2_PREFACE_LENGTH);

  int32_t result = h2_proto_detect(buffer, H2_PREFACE_LENGTH);

  EXPECT_EQ(result, H2_PROTO_HTTP_2);
}

// 2. Detect HTTP/1.1 request
TEST_F(H2ProtoTest, DetectHTTP1Request) {
  const char* request = "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n";
  size_t len = std::strlen(request);
  std::memcpy(buffer, request, len);

  int32_t result = h2_proto_detect(buffer, len);

  EXPECT_EQ(result, H2_PROTO_HTTP_1_1);
}

// 3. Short buffer that could be HTTP/2 returns UNKNOWN
TEST_F(H2ProtoTest, DetectUnknownShortBuffer) {
  const char* partial = "PRI * HTTP/2.0";
  size_t len = std::strlen(partial);
  std::memcpy(buffer, partial, len);

  int32_t result = h2_proto_detect(buffer, len);

  EXPECT_EQ(result, H2_PROTO_UNKNOWN);
}

// 4. NULL buffer returns UNKNOWN
TEST_F(H2ProtoTest, DetectNullBuffer) {
  int32_t result = h2_proto_detect(NULL, 0);

  EXPECT_EQ(result, H2_PROTO_UNKNOWN);
}

// 5. h2c upgrade detection with proper headers returns true
TEST_F(H2ProtoTest, IsH2cUpgradeTrue) {
  const char* request =
      "GET / HTTP/1.1\r\n"
      "Host: localhost\r\n"
      "Upgrade: h2c\r\n"
      "HTTP2-Settings: AAMAAABkAAQAAP__\r\n"
      "Connection: Upgrade, HTTP2-Settings\r\n"
      "\r\n";
  size_t len = std::strlen(request);

  bool result = h2_proto_is_h2c_upgrade(request, len);

  EXPECT_TRUE(result);
}

// 6. No Upgrade header returns false
TEST_F(H2ProtoTest, IsH2cUpgradeFalseNoUpgrade) {
  const char* request =
      "GET / HTTP/1.1\r\n"
      "Host: localhost\r\n"
      "\r\n";
  size_t len = std::strlen(request);

  bool result = h2_proto_is_h2c_upgrade(request, len);

  EXPECT_FALSE(result);
}

// 7. BuildUpgradeResponse returns positive byte count
TEST_F(H2ProtoTest, BuildUpgradeResponse) {
  size_t written = h2_proto_build_upgrade_response(buffer, sizeof(buffer));

  EXPECT_GT(written, static_cast<size_t>(0));
}

// 8. BuildUpgradeResponse contains 101 Switching Protocols and Upgrade: h2c
TEST_F(H2ProtoTest, BuildUpgradeResponseContent) {
  size_t written = h2_proto_build_upgrade_response(buffer, sizeof(buffer));

  ASSERT_GT(written, static_cast<size_t>(0));
  std::string response(reinterpret_cast<char*>(buffer), written);
  EXPECT_NE(response.find("HTTP/1.1 101"), std::string::npos);
  EXPECT_NE(response.find("Upgrade: h2c"), std::string::npos);
}
