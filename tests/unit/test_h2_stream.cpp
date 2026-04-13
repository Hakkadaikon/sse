extern "C" {
#include "http2/h2_stream.h"
#include "http2/h2_frame.h"
}
#undef value
#include <gtest/gtest.h>
#include <cstring>

// ---------------------------------------------------------------------------
// Test Fixture
// ---------------------------------------------------------------------------
class H2StreamTest : public ::testing::Test {
protected:
  H2StreamTable table;

  void SetUp() override {
    h2_stream_table_init(&table);
  }

  // Helper: populate request_headers on a stream with a single header
  static void set_header(H2Stream* s, uint32_t idx,
                         const char* name, const char* val) {
    std::strncpy(s->request_headers.headers[idx].name, name,
                 H2_HPACK_HEADER_NAME_CAP - 1);
    s->request_headers.headers[idx].name[H2_HPACK_HEADER_NAME_CAP - 1] = '\0';
    std::strncpy(s->request_headers.headers[idx].value, val,
                 H2_HPACK_HEADER_VALUE_CAP - 1);
    s->request_headers.headers[idx].value[H2_HPACK_HEADER_VALUE_CAP - 1] = '\0';
    if (idx >= s->request_headers.count) {
      s->request_headers.count = idx + 1;
    }
  }
};

// ===========================================================================
// Stream Table Init
// ===========================================================================

// 1. After init, count is 0
TEST_F(H2StreamTest, InitSetsCountToZero) {
  EXPECT_EQ(table.count, 0u);
}

// 2. All 64 streams have state IDLE after init
TEST_F(H2StreamTest, InitSetsAllStreamsIdle) {
  for (uint32_t i = 0; i < H2_STREAM_MAX; ++i) {
    EXPECT_EQ(table.streams[i].state, H2_STREAM_IDLE)
        << "stream index " << i << " was not IDLE";
  }
}

// ===========================================================================
// Stream Open
// ===========================================================================

// 3. Open stream 1, verify it exists with state OPEN
TEST_F(H2StreamTest, OpenCreatesStream) {
  H2Stream* s = h2_stream_open(&table, 1, H2_WINDOW_SIZE_DEFAULT);

  ASSERT_NE(s, nullptr);
  EXPECT_EQ(s->id, 1u);
  EXPECT_EQ(s->state, H2_STREAM_OPEN);
}

// 4. Count increases after open
TEST_F(H2StreamTest, OpenIncrementsCount) {
  h2_stream_open(&table, 1, H2_WINDOW_SIZE_DEFAULT);

  EXPECT_EQ(table.count, 1u);
}

// 5. Window sizes set to provided value
TEST_F(H2StreamTest, OpenSetsInitialWindowSize) {
  const int32_t window = 32768;
  H2Stream*     s      = h2_stream_open(&table, 1, window);

  ASSERT_NE(s, nullptr);
  EXPECT_EQ(s->send_window, window);
  EXPECT_EQ(s->recv_window, window);
}

// 6. Opening 65th stream returns NULL (table full)
TEST_F(H2StreamTest, OpenFullTableReturnsNull) {
  // Fill all 64 slots with odd stream IDs (client-initiated)
  for (uint32_t i = 0; i < H2_STREAM_MAX; ++i) {
    uint32_t  id = (i * 2) + 1; // 1, 3, 5, ...
    H2Stream* s  = h2_stream_open(&table, id, H2_WINDOW_SIZE_DEFAULT);
    ASSERT_NE(s, nullptr) << "failed to open stream " << id;
  }

  EXPECT_EQ(table.count, static_cast<uint32_t>(H2_STREAM_MAX));

  // 65th stream should fail
  H2Stream* overflow = h2_stream_open(&table, 129, H2_WINDOW_SIZE_DEFAULT);
  EXPECT_EQ(overflow, nullptr);
}

// ===========================================================================
// Stream Find
// ===========================================================================

// 7. Find returns correct stream pointer
TEST_F(H2StreamTest, FindExistingStream) {
  H2Stream* opened = h2_stream_open(&table, 1, H2_WINDOW_SIZE_DEFAULT);
  H2Stream* found  = h2_stream_find(&table, 1);

  EXPECT_EQ(found, opened);
  EXPECT_EQ(found->id, 1u);
}

// 8. Finding nonexistent stream returns NULL
TEST_F(H2StreamTest, FindNonexistentReturnsNull) {
  H2Stream* found = h2_stream_find(&table, 99);

  EXPECT_EQ(found, nullptr);
}

// ===========================================================================
// Stream Close
// ===========================================================================

// 9. Count decreases after close
TEST_F(H2StreamTest, CloseDecrementsCount) {
  h2_stream_open(&table, 1, H2_WINDOW_SIZE_DEFAULT);
  h2_stream_open(&table, 3, H2_WINDOW_SIZE_DEFAULT);
  ASSERT_EQ(table.count, 2u);

  h2_stream_close(&table, 1);

  EXPECT_EQ(table.count, 1u);
}

// 10. Stream state becomes CLOSED after close
TEST_F(H2StreamTest, CloseSetsClosed) {
  h2_stream_open(&table, 1, H2_WINDOW_SIZE_DEFAULT);

  h2_stream_close(&table, 1);

  H2Stream* s = h2_stream_find(&table, 1);
  // After close the stream either has CLOSED state or is removed.
  // If still findable, state must be CLOSED.
  if (s != nullptr) {
    EXPECT_EQ(s->state, H2_STREAM_CLOSED);
  }
}

// ===========================================================================
// Stream ID Validation
// ===========================================================================

// 11. Stream 1 is a valid client-initiated ID (odd)
TEST_F(H2StreamTest, ValidClientIdOdd) {
  EXPECT_TRUE(h2_stream_is_valid_client_id(&table, 1));
}

// 12. Stream 2 is invalid (even = server-initiated)
TEST_F(H2StreamTest, InvalidClientIdEven) {
  EXPECT_FALSE(h2_stream_is_valid_client_id(&table, 2));
}

// 13. Stream 1 after stream 3 already opened is invalid (not ascending)
TEST_F(H2StreamTest, InvalidClientIdNotAscending) {
  h2_stream_open(&table, 3, H2_WINDOW_SIZE_DEFAULT);

  EXPECT_FALSE(h2_stream_is_valid_client_id(&table, 1));
}

// ===========================================================================
// State Transitions (RFC 9113 Section 5.1)
// ===========================================================================

// 14. HEADERS on idle stream transitions to open
TEST_F(H2StreamTest, RecvHeadersIdleToOpen) {
  H2Stream* s = h2_stream_open(&table, 1, H2_WINDOW_SIZE_DEFAULT);
  ASSERT_NE(s, nullptr);

  // Force back to IDLE to test the transition explicitly
  s->state = H2_STREAM_IDLE;

  uint32_t err = h2_stream_recv_transition(s, H2_FRAME_HEADERS, H2_FLAG_END_HEADERS);

  EXPECT_EQ(err, static_cast<uint32_t>(H2_NO_ERROR));
  EXPECT_EQ(s->state, H2_STREAM_OPEN);
}

// 15. HEADERS + END_STREAM on idle -> half-closed(remote)
TEST_F(H2StreamTest, RecvHeadersWithEndStreamToHalfClosedRemote) {
  H2Stream* s = h2_stream_open(&table, 1, H2_WINDOW_SIZE_DEFAULT);
  ASSERT_NE(s, nullptr);

  // Force back to IDLE
  s->state = H2_STREAM_IDLE;

  uint32_t err = h2_stream_recv_transition(
      s, H2_FRAME_HEADERS, H2_FLAG_END_HEADERS | H2_FLAG_END_STREAM);

  EXPECT_EQ(err, static_cast<uint32_t>(H2_NO_ERROR));
  EXPECT_EQ(s->state, H2_STREAM_HALF_CLOSED_REMOTE);
}

// 16. Sending HEADERS with END_STREAM on open -> half-closed(local)
TEST_F(H2StreamTest, SendHeadersOpenToHalfClosedLocal) {
  H2Stream* s = h2_stream_open(&table, 1, H2_WINDOW_SIZE_DEFAULT);
  ASSERT_NE(s, nullptr);
  ASSERT_EQ(s->state, H2_STREAM_OPEN);

  uint32_t err = h2_stream_send_transition(
      s, H2_FRAME_HEADERS, H2_FLAG_END_HEADERS | H2_FLAG_END_STREAM);

  EXPECT_EQ(err, static_cast<uint32_t>(H2_NO_ERROR));
  EXPECT_EQ(s->state, H2_STREAM_HALF_CLOSED_LOCAL);
}

// 17. RST_STREAM on any state -> closed
TEST_F(H2StreamTest, RecvRstStreamToClose) {
  H2Stream* s = h2_stream_open(&table, 1, H2_WINDOW_SIZE_DEFAULT);
  ASSERT_NE(s, nullptr);
  ASSERT_EQ(s->state, H2_STREAM_OPEN);

  uint32_t err = h2_stream_recv_transition(s, H2_FRAME_RST_STREAM, H2_FLAG_NONE);

  EXPECT_EQ(err, static_cast<uint32_t>(H2_NO_ERROR));
  EXPECT_EQ(s->state, H2_STREAM_CLOSED);
}

// ===========================================================================
// Flow Control
// ===========================================================================

// 18. Window update adds to send_window
TEST_F(H2StreamTest, ApplyWindowUpdateIncreasesWindow) {
  H2Stream* s = h2_stream_open(&table, 1, H2_WINDOW_SIZE_DEFAULT);
  ASSERT_NE(s, nullptr);

  int32_t  original  = s->send_window;
  uint32_t increment = 1000;

  uint32_t err = h2_stream_apply_window_update(s, increment);

  EXPECT_EQ(err, static_cast<uint32_t>(H2_NO_ERROR));
  EXPECT_EQ(s->send_window, original + static_cast<int32_t>(increment));
}

// 19. Overflow > 2^31-1 returns FLOW_CONTROL_ERROR
TEST_F(H2StreamTest, ApplyWindowUpdateOverflowReturnsError) {
  H2Stream* s = h2_stream_open(&table, 1, H2_WINDOW_SIZE_DEFAULT);
  ASSERT_NE(s, nullptr);

  // Set send_window near the max
  s->send_window = H2_WINDOW_SIZE_MAX - 1;

  // Increment that would overflow past 2^31-1
  uint32_t err = h2_stream_apply_window_update(s, 2);

  EXPECT_EQ(err, static_cast<uint32_t>(H2_FLOW_CONTROL_ERROR));
}

// 20. Consuming bytes reduces send_window
TEST_F(H2StreamTest, ConsumeSendWindowDecreasesWindow) {
  H2Stream* s = h2_stream_open(&table, 1, H2_WINDOW_SIZE_DEFAULT);
  ASSERT_NE(s, nullptr);

  int32_t original = s->send_window;
  bool    ok       = h2_stream_consume_send_window(s, 100);

  EXPECT_TRUE(ok);
  EXPECT_EQ(s->send_window, original - 100);
}

// 21. Not enough window returns false
TEST_F(H2StreamTest, ConsumeSendWindowInsufficientReturnsFalse) {
  H2Stream* s = h2_stream_open(&table, 1, 50);
  ASSERT_NE(s, nullptr);
  ASSERT_EQ(s->send_window, 50);

  bool ok = h2_stream_consume_send_window(s, 100);

  EXPECT_FALSE(ok);
  // Window should remain unchanged on failure
  EXPECT_EQ(s->send_window, 50);
}

// ===========================================================================
// SSE Detection
// ===========================================================================

// 22. Headers with :method=GET and accept=text/event-stream -> is_sse=true
TEST_F(H2StreamTest, DetectSSERequest) {
  H2Stream* s = h2_stream_open(&table, 1, H2_WINDOW_SIZE_DEFAULT);
  ASSERT_NE(s, nullptr);

  set_header(s, 0, ":method", "GET");
  set_header(s, 1, ":path", "/events");
  set_header(s, 2, "accept", "text/event-stream");

  bool result = h2_stream_detect_sse_request(s);

  EXPECT_TRUE(result);
  EXPECT_TRUE(s->is_sse);
}

// 23. Headers with :method=POST -> is_sse=false
TEST_F(H2StreamTest, DetectNonSSERequest) {
  H2Stream* s = h2_stream_open(&table, 1, H2_WINDOW_SIZE_DEFAULT);
  ASSERT_NE(s, nullptr);

  set_header(s, 0, ":method", "POST");
  set_header(s, 1, ":path", "/events");
  set_header(s, 2, "accept", "text/event-stream");

  bool result = h2_stream_detect_sse_request(s);

  EXPECT_FALSE(result);
  EXPECT_FALSE(s->is_sse);
}

// ===========================================================================
// Last-Event-ID
// ===========================================================================

// 24. Headers with last-event-id extracts correctly
TEST_F(H2StreamTest, ExtractLastEventId) {
  H2Stream* s = h2_stream_open(&table, 1, H2_WINDOW_SIZE_DEFAULT);
  ASSERT_NE(s, nullptr);

  set_header(s, 0, ":method", "GET");
  set_header(s, 1, "last-event-id", "42");

  bool found = h2_stream_extract_last_event_id(s);

  EXPECT_TRUE(found);
  EXPECT_STREQ(s->last_event_id, "42");
}

// 25. No last-event-id header returns false
TEST_F(H2StreamTest, ExtractLastEventIdMissing) {
  H2Stream* s = h2_stream_open(&table, 1, H2_WINDOW_SIZE_DEFAULT);
  ASSERT_NE(s, nullptr);

  set_header(s, 0, ":method", "GET");
  set_header(s, 1, "accept", "text/event-stream");

  bool found = h2_stream_extract_last_event_id(s);

  EXPECT_FALSE(found);
}

// ===========================================================================
// SSE Stream Count
// ===========================================================================

// 26. Count only active SSE streams
TEST_F(H2StreamTest, CountSSEStreams) {
  // Open 3 streams
  H2Stream* s1 = h2_stream_open(&table, 1, H2_WINDOW_SIZE_DEFAULT);
  H2Stream* s2 = h2_stream_open(&table, 3, H2_WINDOW_SIZE_DEFAULT);
  H2Stream* s3 = h2_stream_open(&table, 5, H2_WINDOW_SIZE_DEFAULT);
  ASSERT_NE(s1, nullptr);
  ASSERT_NE(s2, nullptr);
  ASSERT_NE(s3, nullptr);

  // Mark s1 and s3 as SSE, s2 as non-SSE
  s1->is_sse = true;
  s2->is_sse = false;
  s3->is_sse = true;

  // s1 and s3 are OPEN (active), so count should be 2
  uint32_t sse_count = h2_stream_count_sse(&table);

  EXPECT_EQ(sse_count, 2u);
}
