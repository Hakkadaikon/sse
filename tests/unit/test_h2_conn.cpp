extern "C" {
#include "http2/h2_conn.h"
#include "http2/h2_frame.h"
}
#undef value
#include <gtest/gtest.h>
#include <cstring>

class H2ConnTest : public ::testing::Test {
protected:
  H2Conn conn;
  uint8_t buffer[4096];

  void SetUp() override {
    std::memset(&conn, 0xFF, sizeof(conn));
    std::memset(buffer, 0, sizeof(buffer));
  }
};

// 1. Init stores fd and sets default state
TEST_F(H2ConnTest, InitSetsDefaults) {
  h2_conn_init(&conn, 42);

  EXPECT_EQ(conn.fd, 42);
  EXPECT_EQ(conn.state, H2_CONN_STATE_AWAITING_PREFACE);
  EXPECT_EQ(conn.send_window, static_cast<int32_t>(H2_WINDOW_SIZE_DEFAULT));
  EXPECT_EQ(conn.recv_window, static_cast<int32_t>(H2_WINDOW_SIZE_DEFAULT));
}

// 2. Init sets local settings to sensible defaults
TEST_F(H2ConnTest, InitSetsLocalSettings) {
  h2_conn_init(&conn, 7);

  EXPECT_GT(conn.local_max_concurrent_streams, static_cast<uint32_t>(0));
  EXPECT_GT(conn.local_initial_window_size, static_cast<uint32_t>(0));
  EXPECT_GE(conn.local_max_frame_size, static_cast<uint32_t>(H2_DEFAULT_MAX_FRAME_SIZE));
}

// 3. BuildServerPreface returns positive byte count
TEST_F(H2ConnTest, BuildServerPreface) {
  h2_conn_init(&conn, 5);

  size_t written = h2_conn_build_server_preface(&conn, buffer, sizeof(buffer));

  EXPECT_GT(written, static_cast<size_t>(0));
}

// 4. BuildServerPreface first 9 bytes form a valid SETTINGS frame header
TEST_F(H2ConnTest, BuildServerPrefaceContent) {
  h2_conn_init(&conn, 5);

  size_t written = h2_conn_build_server_preface(&conn, buffer, sizeof(buffer));

  ASSERT_GE(written, static_cast<size_t>(H2_FRAME_HEADER_SIZE));
  // Byte 3 (type) must be SETTINGS (0x04)
  EXPECT_EQ(buffer[3], H2_FRAME_SETTINGS);
  // Stream ID (bytes 5-8) must be 0 for SETTINGS
  uint32_t stream_id = (static_cast<uint32_t>(buffer[5] & 0x7F) << 24) |
                        (static_cast<uint32_t>(buffer[6]) << 16) |
                        (static_cast<uint32_t>(buffer[7]) << 8) |
                        static_cast<uint32_t>(buffer[8]);
  EXPECT_EQ(stream_id, static_cast<uint32_t>(0));
}

// 5. ApplyPeerSettings updates peer fields
TEST_F(H2ConnTest, ApplyPeerSettings) {
  h2_conn_init(&conn, 5);

  H2Settings settings;
  std::memset(&settings, 0, sizeof(settings));
  settings.count = 1;
  settings.entries[0].id = H2_SETTINGS_MAX_CONCURRENT_STREAMS;
  settings.entries[0].value = 128;

  bool result = h2_conn_apply_peer_settings(&conn, &settings);

  EXPECT_TRUE(result);
  EXPECT_EQ(conn.peer_max_concurrent_streams, static_cast<uint32_t>(128));
}

// 6. ApplyPeerSettings with INITIAL_WINDOW_SIZE updates peer_initial_window_size
TEST_F(H2ConnTest, ApplyPeerSettingsWindowSize) {
  h2_conn_init(&conn, 5);

  H2Settings settings;
  std::memset(&settings, 0, sizeof(settings));
  settings.count = 1;
  settings.entries[0].id = H2_SETTINGS_INITIAL_WINDOW_SIZE;
  settings.entries[0].value = 32768;

  bool result = h2_conn_apply_peer_settings(&conn, &settings);

  EXPECT_TRUE(result);
  EXPECT_EQ(conn.peer_initial_window_size, static_cast<uint32_t>(32768));
}

// 7. BuildSSEHeadersFrame returns positive byte count
TEST_F(H2ConnTest, BuildSSEHeadersFrame) {
  h2_conn_init(&conn, 5);

  size_t written = h2_conn_build_sse_headers_frame(
      &conn, 1, "*", buffer, sizeof(buffer));

  EXPECT_GT(written, static_cast<size_t>(0));
}

// 8. BuildSSEHeadersFrame frame type at byte 3 is HEADERS
TEST_F(H2ConnTest, BuildSSEHeadersFrameType) {
  h2_conn_init(&conn, 5);

  size_t written = h2_conn_build_sse_headers_frame(
      &conn, 1, "*", buffer, sizeof(buffer));

  ASSERT_GE(written, static_cast<size_t>(H2_FRAME_HEADER_SIZE));
  EXPECT_EQ(buffer[3], H2_FRAME_HEADERS);
}

// 9. BuildDataFrame returns positive byte count
TEST_F(H2ConnTest, BuildDataFrame) {
  h2_conn_init(&conn, 5);

  const uint8_t payload[] = "hello";
  size_t written = h2_conn_build_data_frame(
      &conn, 1, payload, 5, buffer, sizeof(buffer));

  EXPECT_GT(written, static_cast<size_t>(0));
}

// 10. BuildDataFrame payload content appears after 9-byte frame header
TEST_F(H2ConnTest, BuildDataFrameContent) {
  h2_conn_init(&conn, 5);

  const uint8_t payload[] = "hello";
  size_t written = h2_conn_build_data_frame(
      &conn, 1, payload, 5, buffer, sizeof(buffer));

  ASSERT_GE(written, static_cast<size_t>(H2_FRAME_HEADER_SIZE + 5));
  EXPECT_EQ(std::memcmp(buffer + H2_FRAME_HEADER_SIZE, "hello", 5), 0);
}

// 11. ApplyConnectionWindowUpdate increments send_window
TEST_F(H2ConnTest, ApplyConnectionWindowUpdate) {
  h2_conn_init(&conn, 5);
  int32_t initial_window = conn.send_window;

  uint32_t err = h2_conn_apply_connection_window_update(&conn, 1000);

  EXPECT_EQ(err, static_cast<uint32_t>(H2_NO_ERROR));
  EXPECT_EQ(conn.send_window, initial_window + 1000);
}

// 12. ApplyConnectionWindowUpdate overflow returns FLOW_CONTROL_ERROR
TEST_F(H2ConnTest, ApplyConnectionWindowUpdateOverflow) {
  h2_conn_init(&conn, 5);
  conn.send_window = H2_WINDOW_SIZE_MAX;

  uint32_t err = h2_conn_apply_connection_window_update(&conn, 1);

  EXPECT_EQ(err, static_cast<uint32_t>(H2_FLOW_CONTROL_ERROR));
}

// 13. BuildGoaway returns positive byte count
TEST_F(H2ConnTest, BuildGoaway) {
  h2_conn_init(&conn, 5);

  size_t written = h2_conn_build_goaway(
      &conn, H2_NO_ERROR, buffer, sizeof(buffer));

  EXPECT_GT(written, static_cast<size_t>(0));
}

// 14. IsActive returns true when state is ACTIVE
TEST_F(H2ConnTest, IsActiveWhenActive) {
  h2_conn_init(&conn, 5);
  conn.state = H2_CONN_STATE_ACTIVE;

  EXPECT_TRUE(h2_conn_is_active(&conn));
}

// 15. IsActive returns false when state is CLOSED
TEST_F(H2ConnTest, IsNotActiveWhenClosed) {
  h2_conn_init(&conn, 5);
  conn.state = H2_CONN_STATE_CLOSED;

  EXPECT_FALSE(h2_conn_is_active(&conn));
}

// 16. preface_complete returns false initially
TEST_F(H2ConnTest, PrefaceNotCompleteInitially) {
  h2_conn_init(&conn, 5);

  EXPECT_FALSE(h2_conn_preface_complete(&conn));
}
