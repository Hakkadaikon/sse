#include "h2_conn.h"

#include "../util/allocator.h"
#include "../util/string.h"
#include "h2_hpack.h"

/* --- Internal helpers --- */

static inline void write_u24_be_conn(uint8_t* buf, uint32_t val)
{
  buf[0] = (uint8_t)((val >> 16) & 0xFF);
  buf[1] = (uint8_t)((val >> 8) & 0xFF);
  buf[2] = (uint8_t)(val & 0xFF);
}

static inline void write_u32_be_conn(uint8_t* buf, uint32_t val)
{
  buf[0] = (uint8_t)((val >> 24) & 0xFF);
  buf[1] = (uint8_t)((val >> 16) & 0xFF);
  buf[2] = (uint8_t)((val >> 8) & 0xFF);
  buf[3] = (uint8_t)(val & 0xFF);
}

/* --- Public functions --- */

void h2_conn_init(H2Conn* conn, int32_t fd)
{
  require_not_null(conn, );

  _memset(conn, 0, sizeof(H2Conn));

  conn->fd    = fd;
  conn->state = H2_CONN_STATE_AWAITING_PREFACE;

  conn->local_max_concurrent_streams = 64;
  conn->local_initial_window_size    = H2_WINDOW_SIZE_DEFAULT;
  conn->local_max_frame_size         = H2_DEFAULT_MAX_FRAME_SIZE;

  conn->peer_max_concurrent_streams = 64;
  conn->peer_initial_window_size    = H2_WINDOW_SIZE_DEFAULT;
  conn->peer_max_frame_size         = H2_DEFAULT_MAX_FRAME_SIZE;
  conn->peer_header_table_size      = 4096;

  conn->send_window = (int32_t)H2_WINDOW_SIZE_DEFAULT;
  conn->recv_window = (int32_t)H2_WINDOW_SIZE_DEFAULT;

  h2_stream_table_init(&conn->streams);

  conn->recv_buf_len          = 0;
  conn->preface_received      = false;
  conn->settings_sent         = false;
  conn->settings_ack_received = false;
}

size_t h2_conn_build_server_preface(H2Conn* conn, uint8_t* buffer, size_t buffer_capacity)
{
  require_not_null(conn, 0);
  require_not_null(buffer, 0);

  H2Settings settings;
  _memset(&settings, 0, sizeof(settings));

  settings.count            = 4;
  settings.entries[0].id    = H2_SETTINGS_HEADER_TABLE_SIZE;
  settings.entries[0].value = 0;
  settings.entries[1].id    = H2_SETTINGS_ENABLE_PUSH;
  settings.entries[1].value = 0;
  settings.entries[2].id    = H2_SETTINGS_MAX_CONCURRENT_STREAMS;
  settings.entries[2].value = conn->local_max_concurrent_streams;
  settings.entries[3].id    = H2_SETTINGS_INITIAL_WINDOW_SIZE;
  settings.entries[3].value = conn->local_initial_window_size;

  size_t written = h2_frame_build_settings(&settings, buffer, buffer_capacity);
  if (written == 0) {
    return 0;
  }

  conn->settings_sent = true;
  return written;
}

size_t h2_conn_build_sse_headers_frame(
  H2Conn*     conn,
  uint32_t    stream_id,
  const char* cors_origin,
  uint8_t*    buffer,
  size_t      buffer_capacity)
{
  require_not_null(conn, 0);
  require_not_null(buffer, 0);

  if (buffer_capacity < (size_t)H2_FRAME_HEADER_SIZE) {
    return 0;
  }

  uint8_t* hpack_buf      = buffer + H2_FRAME_HEADER_SIZE;
  size_t   hpack_capacity = buffer_capacity - (size_t)H2_FRAME_HEADER_SIZE;

  size_t hpack_len;
  if (cors_origin != NULL && cors_origin[0] != '\0') {
    hpack_len = h2_hpack_encode_sse_response_headers_with_cors(
      hpack_buf, hpack_capacity, cors_origin);
  } else {
    hpack_len = h2_hpack_encode_sse_response_headers(hpack_buf, hpack_capacity);
  }

  if (hpack_len == 0) {
    return 0;
  }

  /* Build 9-byte frame header in-place */
  write_u24_be_conn(buffer, (uint32_t)hpack_len);
  buffer[3] = (uint8_t)H2_FRAME_HEADERS;
  buffer[4] = (uint8_t)H2_FLAG_END_HEADERS;
  write_u32_be_conn(buffer + 5, stream_id & 0x7FFFFFFF);

  return (size_t)H2_FRAME_HEADER_SIZE + hpack_len;
}

size_t h2_conn_build_data_frame(
  H2Conn*        conn,
  uint32_t       stream_id,
  const uint8_t* payload,
  uint32_t       payload_length,
  uint8_t*       buffer,
  size_t         buffer_capacity)
{
  require_not_null(conn, 0);
  require_not_null(buffer, 0);

  return h2_frame_build_data(stream_id, payload, payload_length, H2_FLAG_NONE, buffer, buffer_capacity);
}

bool h2_conn_apply_peer_settings(H2Conn* conn, const H2Settings* settings)
{
  require_not_null(conn, false);
  require_not_null(settings, false);

  for (uint32_t i = 0; i < settings->count; i++) {
    uint16_t id  = settings->entries[i].id;
    uint32_t val = settings->entries[i].value;

    switch (id) {
      case H2_SETTINGS_HEADER_TABLE_SIZE:
        conn->peer_header_table_size = val;
        break;
      case H2_SETTINGS_MAX_CONCURRENT_STREAMS:
        conn->peer_max_concurrent_streams = val;
        break;
      case H2_SETTINGS_INITIAL_WINDOW_SIZE:
        conn->peer_initial_window_size = val;
        break;
      case H2_SETTINGS_MAX_FRAME_SIZE:
        conn->peer_max_frame_size = val;
        break;
      default:
        break;
    }
  }

  return true;
}

uint32_t h2_conn_apply_connection_window_update(H2Conn* conn, uint32_t increment)
{
  require_not_null(conn, H2_FLOW_CONTROL_ERROR);

  int64_t new_window = (int64_t)conn->send_window + (int64_t)increment;
  if (new_window > (int64_t)H2_WINDOW_SIZE_MAX) {
    return (uint32_t)H2_FLOW_CONTROL_ERROR;
  }

  conn->send_window = (int32_t)new_window;
  return (uint32_t)H2_NO_ERROR;
}

size_t h2_conn_build_goaway(H2Conn* conn, uint32_t error_code, uint8_t* buffer, size_t buffer_capacity)
{
  require_not_null(conn, 0);
  require_not_null(buffer, 0);

  H2GoawayPayload goaway;
  _memset(&goaway, 0, sizeof(goaway));
  goaway.last_stream_id = conn->streams.last_peer_stream_id;
  goaway.error_code     = error_code;
  goaway.debug_length   = 0;

  size_t written = h2_frame_build_goaway(&goaway, buffer, buffer_capacity);
  if (written > 0) {
    conn->state = H2_CONN_STATE_GOAWAY_SENT;
  }

  return written;
}

bool h2_conn_is_active(const H2Conn* conn)
{
  require_not_null(conn, false);

  return (conn->state == H2_CONN_STATE_ACTIVE ||
          conn->state == H2_CONN_STATE_AWAITING_PREFACE ||
          conn->state == H2_CONN_STATE_AWAITING_SETTINGS);
}

bool h2_conn_preface_complete(const H2Conn* conn)
{
  require_not_null(conn, false);

  return (conn->preface_received && conn->settings_sent);
}

void h2_conn_close(H2Conn* conn)
{
  require_not_null(conn, );

  conn->state = H2_CONN_STATE_CLOSED;
}

uint32_t h2_conn_recv(
  H2Conn*        conn,
  const uint8_t* data,
  uint32_t       data_length,
  uint8_t*       response_buf,
  size_t         response_buf_cap,
  size_t*        response_length)
{
  require_not_null(conn, H2_INTERNAL_ERROR);
  require_not_null(response_length, H2_INTERNAL_ERROR);

  *response_length = 0;
  return H2_NO_ERROR;
}
