#ifndef SSE_H2_CONN_H_
#define SSE_H2_CONN_H_

#include "../util/types.h"
#include "h2_frame.h"
#include "h2_stream.h"

enum {
  H2_CONN_RECV_BUFFER_CAP         = 32768,
  H2_CONN_SEND_BUFFER_CAP         = 32768,
  H2_CONN_STATE_AWAITING_PREFACE  = 0,
  H2_CONN_STATE_AWAITING_SETTINGS = 1,
  H2_CONN_STATE_ACTIVE            = 2,
  H2_CONN_STATE_GOAWAY_SENT       = 3,
  H2_CONN_STATE_CLOSED            = 4
};

typedef struct {
  int32_t fd;
  int32_t state;

  uint32_t peer_max_concurrent_streams;
  uint32_t peer_initial_window_size;
  uint32_t peer_max_frame_size;
  uint32_t peer_header_table_size;

  uint32_t local_max_concurrent_streams;
  uint32_t local_initial_window_size;
  uint32_t local_max_frame_size;

  int32_t send_window;
  int32_t recv_window;

  H2StreamTable streams;

  uint8_t  recv_buf[H2_CONN_RECV_BUFFER_CAP];
  uint32_t recv_buf_len;

  int32_t preface_received;
  int32_t settings_sent;
  int32_t settings_ack_received;
} H2Conn;

void     h2_conn_init(H2Conn* conn, int32_t fd);
uint32_t h2_conn_recv(H2Conn* conn, const uint8_t* data, uint32_t data_length, uint8_t* response_buf, size_t response_buf_cap, size_t* response_length);
bool     h2_conn_preface_complete(const H2Conn* conn);
size_t   h2_conn_build_server_preface(H2Conn* conn, uint8_t* buffer, size_t buffer_capacity);
size_t   h2_conn_build_sse_headers_frame(H2Conn* conn, uint32_t stream_id, const char* cors_origin, uint8_t* buffer, size_t buffer_capacity);
size_t   h2_conn_build_data_frame(H2Conn* conn, uint32_t stream_id, const uint8_t* payload, uint32_t payload_length, uint8_t* buffer, size_t buffer_capacity);
bool     h2_conn_apply_peer_settings(H2Conn* conn, const H2Settings* settings);
uint32_t h2_conn_apply_connection_window_update(H2Conn* conn, uint32_t increment);
size_t   h2_conn_build_goaway(H2Conn* conn, uint32_t error_code, uint8_t* buffer, size_t buffer_capacity);
bool     h2_conn_is_active(const H2Conn* conn);
void     h2_conn_close(H2Conn* conn);

#endif
