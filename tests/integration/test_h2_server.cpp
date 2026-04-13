extern "C" {
#include "transport/transport.h"
#include "http2/h2_frame.h"
#include "http2/h2_conn.h"
#include "http2/h2_proto.h"
#include "sse/sse_event.h"
}

// Undefine macros from C headers that conflict with C++ standard library
#undef value
#undef is_null
#undef is_empty
#undef strlen
#undef strnlen
#undef strncmp

#include <gtest/gtest.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cstring>
#include <string>

class H2ServerTest : public ::testing::Test {
protected:
  int server_fd;
  int client_fd;

  void SetUp() override {
    int fds[2];
    ASSERT_EQ(0, socketpair(AF_UNIX, SOCK_STREAM, 0, fds));
    server_fd = fds[0];
    client_fd = fds[1];
  }

  void TearDown() override {
    close(server_fd);
    close(client_fd);
  }

  std::string recvAll(int fd, size_t expected_len) {
    std::string result;
    result.resize(expected_len);
    ssize_t n = recv(fd, &result[0], expected_len, 0);
    if (n > 0) {
      result.resize(static_cast<size_t>(n));
    } else {
      result.clear();
    }
    return result;
  }
};

// ---------------------------------------------------------------------------
// 1. DetectHTTP2FromPreface
//    Send the HTTP/2 connection preface on the socket,
//    transport_detect_protocol returns TRANSPORT_PROTO_HTTP_2
// ---------------------------------------------------------------------------
TEST_F(H2ServerTest, DetectHTTP2FromPreface) {
  // Arrange: HTTP/2 connection preface (24 bytes)
  const char h2_preface[] = "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n";
  size_t     preface_len  = 24;

  // Act
  int32_t protocol = transport_detect_protocol(
      reinterpret_cast<const uint8_t*>(h2_preface), preface_len);

  // Assert
  EXPECT_EQ(TRANSPORT_PROTO_HTTP_2, protocol);
}

// ---------------------------------------------------------------------------
// 2. DetectHTTP1FromGetRequest
//    Send an HTTP/1.1 GET request,
//    transport_detect_protocol returns TRANSPORT_PROTO_HTTP_1_1
// ---------------------------------------------------------------------------
TEST_F(H2ServerTest, DetectHTTP1FromGetRequest) {
  // Arrange
  const char http1_request[] = "GET /events HTTP/1.1\r\nHost: localhost\r\n\r\n";
  size_t     request_len     = std::strlen(http1_request);

  // Act
  int32_t protocol = transport_detect_protocol(
      reinterpret_cast<const uint8_t*>(http1_request), request_len);

  // Assert
  EXPECT_EQ(TRANSPORT_PROTO_HTTP_1_1, protocol);
}

// ---------------------------------------------------------------------------
// 3. TransportInitHTTP1
//    Init TransportConn with HTTP_1_1, verify protocol field is set
// ---------------------------------------------------------------------------
TEST_F(H2ServerTest, TransportInitHTTP1_SetsProtocolField) {
  // Arrange
  TransportConn conn;
  std::memset(&conn, 0xFF, sizeof(conn));  // dirty memory

  // Act
  transport_conn_init(&conn, server_fd, TRANSPORT_PROTO_HTTP_1_1);

  // Assert
  EXPECT_EQ(TRANSPORT_PROTO_HTTP_1_1, conn.protocol);
  EXPECT_EQ(server_fd, conn.fd);
}

// ---------------------------------------------------------------------------
// 4. TransportInitHTTP2
//    Init TransportConn with HTTP_2, verify protocol field is set
// ---------------------------------------------------------------------------
TEST_F(H2ServerTest, TransportInitHTTP2_SetsProtocolField) {
  // Arrange
  TransportConn conn;
  std::memset(&conn, 0xFF, sizeof(conn));  // dirty memory

  // Act
  transport_conn_init(&conn, server_fd, TRANSPORT_PROTO_HTTP_2);

  // Assert
  EXPECT_EQ(TRANSPORT_PROTO_HTTP_2, conn.protocol);
  EXPECT_EQ(server_fd, conn.fd);
}

// ---------------------------------------------------------------------------
// 5. TransportSendSSEHeadersHTTP1
//    Send SSE headers via HTTP/1.1 transport, recv on other end,
//    verify "text/event-stream" is present
// ---------------------------------------------------------------------------
TEST_F(H2ServerTest, TransportSendSSEHeadersHTTP1_ContainsEventStream) {
  // Arrange
  TransportConn conn;
  transport_conn_init(&conn, server_fd, TRANSPORT_PROTO_HTTP_1_1);

  // Act
  bool ok = transport_send_sse_headers(&conn, "");

  // Assert
  ASSERT_TRUE(ok);

  std::string received = recvAll(client_fd, 4096);
  EXPECT_NE(std::string::npos, received.find("text/event-stream"));
  EXPECT_NE(std::string::npos, received.find("HTTP/1.1 200 OK"));
}

// ---------------------------------------------------------------------------
// 6. TransportSendSSEEventHTTP1
//    Send event data via HTTP/1.1 transport, recv on other end,
//    verify data arrives in SSE format
// ---------------------------------------------------------------------------
TEST_F(H2ServerTest, TransportSendSSEEventHTTP1_DataArrives) {
  // Arrange
  TransportConn conn;
  transport_conn_init(&conn, server_fd, TRANSPORT_PROTO_HTTP_1_1);

  const char event_data[] = "data:hello\n\n";
  size_t     event_len    = std::strlen(event_data);

  // Act
  bool ok = transport_send_sse_event(&conn, event_data, event_len);

  // Assert
  ASSERT_TRUE(ok);

  std::string received = recvAll(client_fd, 4096);
  EXPECT_NE(std::string::npos, received.find("hello"));
}

// ---------------------------------------------------------------------------
// 7. H2ServerPrefaceSentOnInit
//    Build server preface via h2_conn_build_server_preface, send via socket,
//    recv on other end, verify it is a valid SETTINGS frame
//    (first 9 bytes: length field, type=0x04, flags=0x00, stream_id=0)
// ---------------------------------------------------------------------------
TEST_F(H2ServerTest, H2ServerPrefaceSentOnInit_IsValidSettingsFrame) {
  // Arrange
  H2Conn h2;
  h2_conn_init(&h2, server_fd);

  uint8_t buf[H2_CONN_SEND_BUFFER_CAP];
  size_t  len = h2_conn_build_server_preface(&h2, buf, sizeof(buf));
  ASSERT_GT(len, static_cast<size_t>(H2_FRAME_HEADER_SIZE));

  // Act: send preface over socket
  ssize_t sent = send(server_fd, buf, len, 0);
  ASSERT_EQ(static_cast<ssize_t>(len), sent);

  std::string received = recvAll(client_fd, len);
  ASSERT_EQ(len, received.size());

  // Assert: decode the first 9-byte frame header
  const uint8_t* raw = reinterpret_cast<const uint8_t*>(received.data());
  H2FrameHeader  header;
  bool           decoded = h2_frame_decode_header(raw, H2_FRAME_HEADER_SIZE, &header);
  ASSERT_TRUE(decoded);

  EXPECT_EQ(H2_FRAME_SETTINGS, header.type);
  EXPECT_EQ(H2_FLAG_NONE, header.flags);
  EXPECT_EQ(0u, header.stream_id);
}

// ---------------------------------------------------------------------------
// 8. H2SSEHeadersFrameReachesClient
//    Build SSE HEADERS frame via h2_conn_build_sse_headers_frame,
//    send via socket, recv, verify frame type is HEADERS (0x01)
// ---------------------------------------------------------------------------
TEST_F(H2ServerTest, H2SSEHeadersFrameReachesClient_TypeIsHeaders) {
  // Arrange
  H2Conn h2;
  h2_conn_init(&h2, server_fd);

  uint32_t stream_id = 1;

  uint8_t buf[H2_CONN_SEND_BUFFER_CAP];
  size_t  len = h2_conn_build_sse_headers_frame(
      &h2, stream_id, "", buf, sizeof(buf));
  ASSERT_GT(len, static_cast<size_t>(H2_FRAME_HEADER_SIZE));

  // Act: send frame over socket
  ssize_t sent = send(server_fd, buf, len, 0);
  ASSERT_EQ(static_cast<ssize_t>(len), sent);

  std::string received = recvAll(client_fd, len);
  ASSERT_EQ(len, received.size());

  // Assert: frame type byte at offset 3 is HEADERS (0x01)
  const uint8_t* raw = reinterpret_cast<const uint8_t*>(received.data());
  H2FrameHeader  header;
  bool           decoded = h2_frame_decode_header(raw, H2_FRAME_HEADER_SIZE, &header);
  ASSERT_TRUE(decoded);

  EXPECT_EQ(H2_FRAME_HEADERS, header.type);
  EXPECT_EQ(stream_id, header.stream_id);
}

// ---------------------------------------------------------------------------
// 9. H2DataFrameReachesClient
//    Build DATA frame with SSE event payload via h2_conn_build_data_frame,
//    send via socket, recv, verify payload content appears after 9-byte header
// ---------------------------------------------------------------------------
TEST_F(H2ServerTest, H2DataFrameReachesClient_PayloadContainsEvent) {
  // Arrange
  H2Conn h2;
  h2_conn_init(&h2, server_fd);

  uint32_t    stream_id   = 1;
  const char* payload     = "data:hello\n\n";
  size_t      payload_len = std::strlen(payload);

  uint8_t buf[H2_CONN_SEND_BUFFER_CAP];
  size_t  len = h2_conn_build_data_frame(
      &h2, stream_id,
      reinterpret_cast<const uint8_t*>(payload),
      static_cast<uint32_t>(payload_len),
      buf, sizeof(buf));
  ASSERT_GT(len, static_cast<size_t>(H2_FRAME_HEADER_SIZE));

  // Act: send frame over socket
  ssize_t sent = send(server_fd, buf, len, 0);
  ASSERT_EQ(static_cast<ssize_t>(len), sent);

  std::string received = recvAll(client_fd, len);
  ASSERT_EQ(len, received.size());

  // Assert: decode frame header
  const uint8_t* raw = reinterpret_cast<const uint8_t*>(received.data());
  H2FrameHeader  header;
  bool           decoded = h2_frame_decode_header(raw, H2_FRAME_HEADER_SIZE, &header);
  ASSERT_TRUE(decoded);

  EXPECT_EQ(H2_FRAME_DATA, header.type);
  EXPECT_EQ(stream_id, header.stream_id);

  // Verify payload appears after the 9-byte header
  std::string frame_payload(
      received.begin() + H2_FRAME_HEADER_SIZE, received.end());
  EXPECT_NE(std::string::npos, frame_payload.find("data:hello\n\n"));
}

// ---------------------------------------------------------------------------
// 10. H2SettingsAckReachesClient
//     Build SETTINGS ACK via h2_frame_build_settings_ack, send via socket,
//     recv, verify type=SETTINGS, flags=ACK, length=0
// ---------------------------------------------------------------------------
TEST_F(H2ServerTest, H2SettingsAckReachesClient_ValidAckFrame) {
  // Arrange
  uint8_t buf[64];
  size_t  len = h2_frame_build_settings_ack(buf, sizeof(buf));
  ASSERT_EQ(static_cast<size_t>(H2_FRAME_HEADER_SIZE), len);

  // Act: send frame over socket
  ssize_t sent = send(server_fd, buf, len, 0);
  ASSERT_EQ(static_cast<ssize_t>(len), sent);

  std::string received = recvAll(client_fd, len);
  ASSERT_EQ(len, received.size());

  // Assert: decode frame header
  const uint8_t* raw = reinterpret_cast<const uint8_t*>(received.data());
  H2FrameHeader  header;
  bool           decoded = h2_frame_decode_header(raw, H2_FRAME_HEADER_SIZE, &header);
  ASSERT_TRUE(decoded);

  EXPECT_EQ(H2_FRAME_SETTINGS, header.type);
  EXPECT_EQ(H2_FLAG_ACK, header.flags);
  EXPECT_EQ(0u, header.length);
  EXPECT_EQ(0u, header.stream_id);
}
