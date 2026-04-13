extern "C" {
#include "sse/sse_event.h"
#include "sse/sse_conn.h"
#include "sse/sse_stream.h"
#include "http/http.h"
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

class SSEServerTest : public ::testing::Test {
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
// 1. SSEResponseHeaderReachesClient
//    Send sse_build_response_header result via server fd,
//    recv on client fd and verify text/event-stream is present
// ---------------------------------------------------------------------------
TEST_F(SSEServerTest, SSEResponseHeaderReachesClient) {
  // Arrange
  char   header_buf[SSE_SERIALIZE_BUFFER_CAPACITY];
  size_t header_len = sse_build_response_header(header_buf, sizeof(header_buf));
  ASSERT_GT(header_len, 0u);

  // Act
  ssize_t sent = send(server_fd, header_buf, header_len, 0);
  ASSERT_EQ(static_cast<ssize_t>(header_len), sent);

  std::string received = recvAll(client_fd, header_len);

  // Assert
  EXPECT_NE(std::string::npos, received.find("text/event-stream"));
  EXPECT_NE(std::string::npos, received.find("HTTP/1.1 200 OK"));
  EXPECT_NE(std::string::npos, received.find("Cache-Control: no-cache"));
  EXPECT_NE(std::string::npos, received.find("Connection: keep-alive"));
}

// ---------------------------------------------------------------------------
// 2. EventReachesClientInSSEFormat
//    Serialize SSE event on server side and send,
//    recv on client side and verify "data:hello\n\n" format
// ---------------------------------------------------------------------------
TEST_F(SSEServerTest, EventReachesClientInSSEFormat) {
  // Arrange
  SSEEvent event;
  sse_event_init(&event);
  std::memcpy(event.data, "hello", 6);

  char   buf[SSE_SERIALIZE_BUFFER_CAPACITY];
  size_t len = sse_event_serialize(&event, buf, sizeof(buf));
  ASSERT_GT(len, 0u);

  // Act
  ssize_t sent = send(server_fd, buf, len, 0);
  ASSERT_EQ(static_cast<ssize_t>(len), sent);

  std::string received = recvAll(client_fd, len);

  // Assert
  EXPECT_EQ(std::string("data:hello\n\n"), received);
}

// ---------------------------------------------------------------------------
// 3. MultipleEventsReachClient
//    Send two events consecutively, verify client receives both
// ---------------------------------------------------------------------------
TEST_F(SSEServerTest, MultipleEventsReachClient) {
  // Arrange
  SSEEvent event1;
  sse_event_init(&event1);
  std::memcpy(event1.data, "first", 6);

  SSEEvent event2;
  sse_event_init(&event2);
  std::memcpy(event2.data, "second", 7);

  char   buf1[SSE_SERIALIZE_BUFFER_CAPACITY];
  size_t len1 = sse_event_serialize(&event1, buf1, sizeof(buf1));
  ASSERT_GT(len1, 0u);

  char   buf2[SSE_SERIALIZE_BUFFER_CAPACITY];
  size_t len2 = sse_event_serialize(&event2, buf2, sizeof(buf2));
  ASSERT_GT(len2, 0u);

  // Act
  ssize_t sent1 = send(server_fd, buf1, len1, 0);
  ASSERT_EQ(static_cast<ssize_t>(len1), sent1);

  ssize_t sent2 = send(server_fd, buf2, len2, 0);
  ASSERT_EQ(static_cast<ssize_t>(len2), sent2);

  std::string received = recvAll(client_fd, len1 + len2);

  // Assert
  EXPECT_NE(std::string::npos, received.find("data:first\n\n"));
  EXPECT_NE(std::string::npos, received.find("data:second\n\n"));
  EXPECT_EQ(len1 + len2, received.size());
}

// ---------------------------------------------------------------------------
// 4. CommentKeepAliveReachesClient
//    Send comment line (": keepalive\n"), verify client receives it
// ---------------------------------------------------------------------------
TEST_F(SSEServerTest, CommentKeepAliveReachesClient) {
  // Arrange
  const char* comment     = "keepalive";
  size_t      comment_len = std::strlen(comment);

  char   buf[SSE_SERIALIZE_BUFFER_CAPACITY];
  size_t len = sse_serialize_comment(comment, comment_len, buf, sizeof(buf));
  ASSERT_GT(len, 0u);

  // Act
  ssize_t sent = send(server_fd, buf, len, 0);
  ASSERT_EQ(static_cast<ssize_t>(len), sent);

  std::string received = recvAll(client_fd, len);

  // Assert
  EXPECT_EQ(std::string(": keepalive\n"), received);
}

// ---------------------------------------------------------------------------
// 5. CORSResponseHeaderReachesClient
//    Build SSE response with CORS wildcard, verify client receives
//    Access-Control-Allow-Origin header
// ---------------------------------------------------------------------------
TEST_F(SSEServerTest, CORSResponseHeaderReachesClient) {
  // Arrange
  char   header_buf[SSE_SERIALIZE_BUFFER_CAPACITY];
  size_t header_len = sse_build_response_header_with_cors(
    header_buf, sizeof(header_buf), "*");
  ASSERT_GT(header_len, 0u);

  // Act
  ssize_t sent = send(server_fd, header_buf, header_len, 0);
  ASSERT_EQ(static_cast<ssize_t>(header_len), sent);

  std::string received = recvAll(client_fd, header_len);

  // Assert
  EXPECT_NE(std::string::npos, received.find("HTTP/1.1 200 OK"));
  EXPECT_NE(std::string::npos, received.find("text/event-stream"));
  EXPECT_NE(std::string::npos, received.find("Access-Control-Allow-Origin: *"));
}

// ---------------------------------------------------------------------------
// 6. CORSSpecificOriginHeaderReachesClient
//    Build SSE response with specific origin, verify client receives
//    both Access-Control-Allow-Origin and Access-Control-Allow-Credentials
// ---------------------------------------------------------------------------
TEST_F(SSEServerTest, CORSSpecificOriginHeaderReachesClient) {
  // Arrange
  char   header_buf[SSE_SERIALIZE_BUFFER_CAPACITY];
  size_t header_len = sse_build_response_header_with_cors(
    header_buf, sizeof(header_buf), "https://example.com");
  ASSERT_GT(header_len, 0u);

  // Act
  ssize_t sent = send(server_fd, header_buf, header_len, 0);
  ASSERT_EQ(static_cast<ssize_t>(header_len), sent);

  std::string received = recvAll(client_fd, header_len);

  // Assert
  EXPECT_NE(std::string::npos,
            received.find("Access-Control-Allow-Origin: https://example.com"));
  EXPECT_NE(std::string::npos,
            received.find("Access-Control-Allow-Credentials: true"));
}

// ---------------------------------------------------------------------------
// 7. CORSPreflightResponseReachesClient
//    Build OPTIONS preflight response, verify client receives all CORS
//    preflight headers
// ---------------------------------------------------------------------------
TEST_F(SSEServerTest, CORSPreflightResponseReachesClient) {
  // Arrange
  char   header_buf[SSE_SERIALIZE_BUFFER_CAPACITY];
  size_t header_len = sse_build_cors_preflight_response(
    header_buf, sizeof(header_buf), "*");
  ASSERT_GT(header_len, 0u);

  // Act
  ssize_t sent = send(server_fd, header_buf, header_len, 0);
  ASSERT_EQ(static_cast<ssize_t>(header_len), sent);

  std::string received = recvAll(client_fd, header_len);

  // Assert
  EXPECT_NE(std::string::npos, received.find("HTTP/1.1 204 No Content"));
  EXPECT_NE(std::string::npos, received.find("Access-Control-Allow-Origin: *"));
  EXPECT_NE(std::string::npos, received.find("Access-Control-Allow-Methods: GET, OPTIONS"));
  EXPECT_NE(std::string::npos,
            received.find("Access-Control-Allow-Headers: Last-Event-ID, Cache-Control"));
  EXPECT_NE(std::string::npos, received.find("Access-Control-Max-Age: 86400"));
}

// ---------------------------------------------------------------------------
// 8. NoCORSHeaderWhenOriginEmpty
//    Build SSE response with empty origin, verify no CORS headers
// ---------------------------------------------------------------------------
TEST_F(SSEServerTest, NoCORSHeaderWhenOriginEmpty) {
  // Arrange
  char   header_buf[SSE_SERIALIZE_BUFFER_CAPACITY];
  size_t header_len = sse_build_response_header_with_cors(
    header_buf, sizeof(header_buf), "");
  ASSERT_GT(header_len, 0u);

  // Act
  ssize_t sent = send(server_fd, header_buf, header_len, 0);
  ASSERT_EQ(static_cast<ssize_t>(header_len), sent);

  std::string received = recvAll(client_fd, header_len);

  // Assert
  EXPECT_NE(std::string::npos, received.find("HTTP/1.1 200 OK"));
  EXPECT_NE(std::string::npos, received.find("text/event-stream"));
  EXPECT_EQ(std::string::npos, received.find("Access-Control-Allow-Origin"));
}

// ---------------------------------------------------------------------------
// 9. LastEventIdExtractedFromRequest
//    Send HTTP request string, recv on server side -> extract_http_request
//    -> sse_conn_extract_last_event_id end-to-end verification
// ---------------------------------------------------------------------------
TEST_F(SSEServerTest, LastEventIdExtractedFromRequest) {
  // Arrange
  const char http_request[] =
    "GET /events HTTP/1.1\r\n"
    "Host: localhost\r\n"
    "Accept: text/event-stream\r\n"
    "Last-Event-ID: evt-42\r\n"
    "\r\n";
  size_t request_len = std::strlen(http_request);

  // Act: send HTTP request from client side
  ssize_t sent = send(client_fd, http_request, request_len, 0);
  ASSERT_EQ(static_cast<ssize_t>(request_len), sent);

  // Recv on server side
  char    recv_buf[4096];
  ssize_t n = recv(server_fd, recv_buf, sizeof(recv_buf), 0);
  ASSERT_GT(n, 0);

  // Parse with extract_http_request
  HTTPRequest parsed;
  std::memset(&parsed, 0, sizeof(parsed));
  bool parse_ok = extract_http_request(recv_buf, static_cast<size_t>(n), &parsed);
  ASSERT_TRUE(parse_ok);

  // Extract Last-Event-ID via sse_conn_extract_last_event_id
  SSEConnection conn;
  sse_conn_init(&conn);
  sse_conn_open(&conn, server_fd);

  bool extracted = sse_conn_extract_last_event_id(
    &conn, parsed.headers, parsed.header_size);

  // Assert
  EXPECT_TRUE(extracted);
  EXPECT_STREQ("evt-42", conn.last_event_id);
}
