#include "transport.h"

#include "../arch/send.h"
#include "../util/allocator.h"
#include "../util/string.h"

int32_t transport_detect_protocol(const uint8_t* buffer, size_t buffer_size)
{
  require_not_null(buffer, TRANSPORT_PROTO_HTTP_1_1);
  require_valid_length(buffer_size, TRANSPORT_PROTO_HTTP_1_1);

  int32_t result = h2_proto_detect(buffer, buffer_size);

  if (result == H2_PROTO_HTTP_2) {
    return TRANSPORT_PROTO_HTTP_2;
  }

  return TRANSPORT_PROTO_HTTP_1_1;
}

void transport_conn_init(TransportConn* conn, int32_t fd, int32_t protocol)
{
  require_not_null(conn, );

  conn->fd           = fd;
  conn->protocol     = protocol;
  conn->h2_stream_id = 0;

  if (protocol == TRANSPORT_PROTO_HTTP_2) {
    h2_conn_init(&conn->h2, fd);
  } else {
    _memset(&conn->h2, 0, sizeof(H2Conn));
  }
}

bool transport_send_sse_headers(TransportConn* conn, const char* cors_origin)
{
  require_not_null(conn, false);

  if (conn->protocol == TRANSPORT_PROTO_HTTP_2) {
    uint8_t buf[TRANSPORT_SEND_BUFFER_CAP];
    size_t  len = h2_conn_build_sse_headers_frame(
        &conn->h2, conn->h2_stream_id, cors_origin, buf, sizeof(buf));
    if (len == 0) {
      return false;
    }
    ssize_t sent = internal_sendto(conn->fd, buf, len, 0, NULL, 0);
    return (sent == (ssize_t)len);
  }

  /* HTTP/1.1 */
  char   buf[TRANSPORT_SEND_BUFFER_CAP];
  size_t len;

  if (cors_origin != NULL && cors_origin[0] != '\0') {
    len = sse_build_response_header_with_cors(buf, sizeof(buf), cors_origin);
  } else {
    len = sse_build_response_header(buf, sizeof(buf));
  }

  if (len == 0) {
    return false;
  }

  ssize_t sent = internal_sendto(conn->fd, buf, len, 0, NULL, 0);
  return (sent == (ssize_t)len);
}

bool transport_send_sse_event(TransportConn* conn, const char* event_data, size_t event_data_length)
{
  require_not_null(conn, false);
  require_not_null(event_data, false);
  require_valid_length(event_data_length, false);

  if (conn->protocol == TRANSPORT_PROTO_HTTP_2) {
    uint8_t buf[TRANSPORT_SEND_BUFFER_CAP];
    size_t  len = h2_conn_build_data_frame(
        &conn->h2, conn->h2_stream_id,
        (const uint8_t*)event_data, (uint32_t)event_data_length,
        buf, sizeof(buf));
    if (len == 0) {
      return false;
    }
    ssize_t sent = internal_sendto(conn->fd, buf, len, 0, NULL, 0);
    return (sent == (ssize_t)len);
  }

  /* HTTP/1.1: send raw */
  ssize_t sent = internal_sendto(conn->fd, event_data, event_data_length, 0, NULL, 0);
  return (sent == (ssize_t)event_data_length);
}

bool transport_send_raw(TransportConn* conn, const char* data, size_t data_length)
{
  require_not_null(conn, false);
  require_not_null(data, false);
  require_valid_length(data_length, false);

  if (conn->protocol == TRANSPORT_PROTO_HTTP_2) {
    uint8_t buf[TRANSPORT_SEND_BUFFER_CAP];
    size_t  len = h2_conn_build_data_frame(
        &conn->h2, conn->h2_stream_id,
        (const uint8_t*)data, (uint32_t)data_length,
        buf, sizeof(buf));
    if (len == 0) {
      return false;
    }
    ssize_t sent = internal_sendto(conn->fd, buf, len, 0, NULL, 0);
    return (sent == (ssize_t)len);
  }

  /* HTTP/1.1: send raw */
  ssize_t sent = internal_sendto(conn->fd, data, data_length, 0, NULL, 0);
  return (sent == (ssize_t)data_length);
}

bool transport_recv(TransportConn* conn, const uint8_t* data, uint32_t data_length)
{
  require_not_null(conn, false);

  if (conn->protocol == TRANSPORT_PROTO_HTTP_1_1) {
    return true;
  }

  /* HTTP/2 */
  require_not_null(data, false);

  uint8_t  response_buf[H2_CONN_SEND_BUFFER_CAP];
  size_t   response_length = 0;

  h2_conn_recv(&conn->h2, data, data_length, response_buf, sizeof(response_buf), &response_length);

  if (response_length > 0) {
    ssize_t sent = internal_sendto(conn->fd, response_buf, response_length, 0, NULL, 0);
    return (sent == (ssize_t)response_length);
  }

  return true;
}

bool transport_is_active(const TransportConn* conn)
{
  require_not_null(conn, false);

  if (conn->protocol == TRANSPORT_PROTO_HTTP_2) {
    return h2_conn_is_active(&conn->h2);
  }

  return (conn->fd >= 0);
}

void transport_close(TransportConn* conn)
{
  require_not_null(conn, );

  if (conn->protocol == TRANSPORT_PROTO_HTTP_2) {
    uint8_t buf[TRANSPORT_SEND_BUFFER_CAP];
    size_t  len = h2_conn_build_goaway(&conn->h2, H2_NO_ERROR, buf, sizeof(buf));
    if (len > 0) {
      internal_sendto(conn->fd, buf, len, 0, NULL, 0);
    }
    h2_conn_close(&conn->h2);
  }

  conn->fd = -1;
}
