#include "h2_stream.h"

#include "../util/allocator.h"
#include "../util/string.h"
#include "h2_frame.h"

// ---------------------------------------------------------------------------
// Internal helpers
// ---------------------------------------------------------------------------

static inline int32_t find_idle_slot(const H2StreamTable* table)
{
  for (int32_t i = 0; i < H2_STREAM_MAX; i++) {
    if (table->streams[i].state == H2_STREAM_IDLE) {
      return i;
    }
  }
  return -1;
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

void h2_stream_table_init(H2StreamTable* table)
{
  require_not_null(table, );

  _memset(table, 0, sizeof(H2StreamTable));
}

H2Stream* h2_stream_open(H2StreamTable* table, uint32_t stream_id, int32_t initial_window_size)
{
  require_not_null(table, NULL);

  if (table->count >= H2_STREAM_MAX) {
    return NULL;
  }

  int32_t slot = find_idle_slot(table);
  if (slot < 0) {
    return NULL;
  }

  H2Stream* s = &table->streams[slot];
  _memset(s, 0, sizeof(H2Stream));

  s->id          = stream_id;
  s->state       = H2_STREAM_OPEN;
  s->send_window = initial_window_size;
  s->recv_window = initial_window_size;

  table->count++;

  // Track last peer (client) stream id: client IDs are odd
  if ((stream_id % 2) == 1) {
    if (stream_id > table->last_peer_stream_id) {
      table->last_peer_stream_id = stream_id;
    }
  }

  return s;
}

H2Stream* h2_stream_find(H2StreamTable* table, uint32_t stream_id)
{
  require_not_null(table, NULL);

  for (int32_t i = 0; i < H2_STREAM_MAX; i++) {
    H2Stream* s = &table->streams[i];
    if (s->state != H2_STREAM_IDLE && s->id == stream_id) {
      return s;
    }
  }
  return NULL;
}

void h2_stream_close(H2StreamTable* table, uint32_t stream_id)
{
  require_not_null(table, );

  for (int32_t i = 0; i < H2_STREAM_MAX; i++) {
    H2Stream* s = &table->streams[i];
    if (s->state != H2_STREAM_IDLE && s->id == stream_id) {
      s->state = H2_STREAM_CLOSED;
      if (table->count > 0) {
        table->count--;
      }
      return;
    }
  }
}

bool h2_stream_is_valid_client_id(const H2StreamTable* table, uint32_t stream_id)
{
  require_not_null(table, false);

  // Client-initiated streams must be odd
  if ((stream_id % 2) == 0) {
    return false;
  }

  // Must be greater than the last seen peer stream id
  if (stream_id <= table->last_peer_stream_id) {
    return false;
  }

  return true;
}

uint32_t h2_stream_recv_transition(H2Stream* stream, uint8_t frame_type, uint8_t frame_flags)
{
  require_not_null(stream, H2_PROTOCOL_ERROR);

  // RST_STREAM closes from any state
  if (frame_type == H2_FRAME_RST_STREAM) {
    stream->state = H2_STREAM_CLOSED;
    return H2_NO_ERROR;
  }

  if (frame_type == H2_FRAME_HEADERS) {
    if (stream->state == H2_STREAM_IDLE) {
      if (frame_flags & H2_FLAG_END_STREAM) {
        stream->state = H2_STREAM_HALF_CLOSED_REMOTE;
      } else {
        stream->state = H2_STREAM_OPEN;
      }
      return H2_NO_ERROR;
    }

    if (stream->state == H2_STREAM_OPEN) {
      if (frame_flags & H2_FLAG_END_STREAM) {
        stream->state = H2_STREAM_HALF_CLOSED_REMOTE;
      }
      return H2_NO_ERROR;
    }

    if (stream->state == H2_STREAM_HALF_CLOSED_LOCAL) {
      if (frame_flags & H2_FLAG_END_STREAM) {
        stream->state = H2_STREAM_CLOSED;
      }
      return H2_NO_ERROR;
    }
  }

  if (frame_type == H2_FRAME_DATA) {
    if (stream->state == H2_STREAM_OPEN) {
      if (frame_flags & H2_FLAG_END_STREAM) {
        stream->state = H2_STREAM_HALF_CLOSED_REMOTE;
      }
      return H2_NO_ERROR;
    }

    if (stream->state == H2_STREAM_HALF_CLOSED_LOCAL) {
      if (frame_flags & H2_FLAG_END_STREAM) {
        stream->state = H2_STREAM_CLOSED;
      }
      return H2_NO_ERROR;
    }
  }

  return H2_NO_ERROR;
}

uint32_t h2_stream_send_transition(H2Stream* stream, uint8_t frame_type, uint8_t frame_flags)
{
  require_not_null(stream, H2_PROTOCOL_ERROR);

  if (frame_type == H2_FRAME_RST_STREAM) {
    stream->state = H2_STREAM_CLOSED;
    return H2_NO_ERROR;
  }

  if (frame_type == H2_FRAME_HEADERS || frame_type == H2_FRAME_DATA) {
    if (stream->state == H2_STREAM_OPEN) {
      if (frame_flags & H2_FLAG_END_STREAM) {
        stream->state = H2_STREAM_HALF_CLOSED_LOCAL;
      }
      return H2_NO_ERROR;
    }

    if (stream->state == H2_STREAM_HALF_CLOSED_REMOTE) {
      if (frame_flags & H2_FLAG_END_STREAM) {
        stream->state = H2_STREAM_CLOSED;
      }
      return H2_NO_ERROR;
    }
  }

  return H2_NO_ERROR;
}

uint32_t h2_stream_apply_window_update(H2Stream* stream, uint32_t increment)
{
  require_not_null(stream, H2_PROTOCOL_ERROR);

  // Check overflow: if adding increment would exceed H2_WINDOW_SIZE_MAX
  if ((int64_t)stream->send_window + (int64_t)increment > (int64_t)H2_WINDOW_SIZE_MAX) {
    return H2_FLOW_CONTROL_ERROR;
  }

  stream->send_window += (int32_t)increment;
  return H2_NO_ERROR;
}

bool h2_stream_consume_send_window(H2Stream* stream, uint32_t bytes)
{
  require_not_null(stream, false);

  if (stream->send_window < (int32_t)bytes) {
    return false;
  }

  stream->send_window -= (int32_t)bytes;
  return true;
}

uint32_t h2_stream_count_sse(const H2StreamTable* table)
{
  require_not_null(table, 0);

  uint32_t count = 0;
  for (int32_t i = 0; i < H2_STREAM_MAX; i++) {
    const H2Stream* s = &table->streams[i];
    if (s->state != H2_STREAM_IDLE && s->state != H2_STREAM_CLOSED && s->is_sse) {
      count++;
    }
  }
  return count;
}

bool h2_stream_extract_last_event_id(H2Stream* stream)
{
  require_not_null(stream, false);

  const H2HpackHeaderList* headers = &stream->request_headers;
  const char               target[] = "last-event-id";
  size_t                   target_len = sizeof(target) - 1;

  for (uint32_t i = 0; i < headers->count; i++) {
    const H2HpackHeader* h     = &headers->headers[i];
    size_t               nlen  = _strnlen(h->name, H2_HPACK_HEADER_NAME_CAP);

    if (nlen == target_len && _strncmp(h->name, target, target_len)) {
      size_t vlen = _strnlen(h->value, H2_HPACK_HEADER_VALUE_CAP);
      size_t copy = (vlen < sizeof(stream->last_event_id) - 1)
                        ? vlen
                        : sizeof(stream->last_event_id) - 1;
      _memcpy(stream->last_event_id, h->value, copy);
      stream->last_event_id[copy] = '\0';
      return true;
    }
  }

  return false;
}

bool h2_stream_detect_sse_request(H2Stream* stream)
{
  require_not_null(stream, false);

  stream->is_sse = false;

  const H2HpackHeaderList* headers = &stream->request_headers;

  bool found_get    = false;
  bool found_accept = false;

  const char method_name[]  = ":method";
  const char method_val[]   = "GET";
  const char accept_name[]  = "accept";
  const char accept_val[]   = "text/event-stream";

  size_t method_name_len  = sizeof(method_name) - 1;
  size_t method_val_len   = sizeof(method_val) - 1;
  size_t accept_name_len  = sizeof(accept_name) - 1;
  size_t accept_val_len   = sizeof(accept_val) - 1;

  for (uint32_t i = 0; i < headers->count; i++) {
    const H2HpackHeader* h    = &headers->headers[i];
    size_t               nlen = _strnlen(h->name, H2_HPACK_HEADER_NAME_CAP);
    size_t               vlen = _strnlen(h->value, H2_HPACK_HEADER_VALUE_CAP);

    if (nlen == method_name_len && _strncmp(h->name, method_name, method_name_len)) {
      if (vlen == method_val_len && _strncmp(h->value, method_val, method_val_len)) {
        found_get = true;
      }
    }

    if (nlen == accept_name_len && _strncmp(h->name, accept_name, accept_name_len)) {
      if (_strstr_sensitive(h->value, vlen, accept_val, accept_val_len, false)) {
        found_accept = true;
      }
    }
  }

  stream->is_sse = (found_get && found_accept);
  return stream->is_sse;
}
