#ifndef SSE_H2_STREAM_H_
#define SSE_H2_STREAM_H_

#include "../util/types.h"
#include "h2_hpack.h"

enum {
  H2_STREAM_MAX    = 64,
  H2_STREAM_ID_MAX = 2147483647
};

enum {
  H2_STREAM_IDLE               = 0,
  H2_STREAM_RESERVED_LOCAL     = 1,
  H2_STREAM_RESERVED_REMOTE    = 2,
  H2_STREAM_OPEN               = 3,
  H2_STREAM_HALF_CLOSED_LOCAL  = 4,
  H2_STREAM_HALF_CLOSED_REMOTE = 5,
  H2_STREAM_CLOSED             = 6
};

typedef struct {
  uint32_t          id;
  int32_t           state;
  int32_t           send_window;
  int32_t           recv_window;
  H2HpackHeaderList request_headers;
  char              last_event_id[64];
  int32_t           is_sse;
} H2Stream;

typedef struct {
  H2Stream streams[H2_STREAM_MAX];
  uint32_t count;
  uint32_t last_peer_stream_id;
} H2StreamTable;

void      h2_stream_table_init(H2StreamTable* table);
H2Stream* h2_stream_open(H2StreamTable* table, uint32_t stream_id, int32_t initial_window_size);
H2Stream* h2_stream_find(H2StreamTable* table, uint32_t stream_id);
uint32_t  h2_stream_recv_transition(H2Stream* stream, uint8_t frame_type, uint8_t frame_flags);
uint32_t  h2_stream_send_transition(H2Stream* stream, uint8_t frame_type, uint8_t frame_flags);
void      h2_stream_close(H2StreamTable* table, uint32_t stream_id);
bool      h2_stream_is_valid_client_id(const H2StreamTable* table, uint32_t stream_id);
uint32_t  h2_stream_apply_window_update(H2Stream* stream, uint32_t increment);
bool      h2_stream_consume_send_window(H2Stream* stream, uint32_t bytes);
uint32_t  h2_stream_count_sse(const H2StreamTable* table);
bool      h2_stream_extract_last_event_id(H2Stream* stream);
bool      h2_stream_detect_sse_request(H2Stream* stream);

#endif
