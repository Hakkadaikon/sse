#ifndef SSE_TRANSPORT_H_
#define SSE_TRANSPORT_H_

#include "../http/http.h"
#include "../http2/h2_conn.h"
#include "../http2/h2_proto.h"
#include "../sse/sse_event.h"
#include "../util/types.h"

enum {
  TRANSPORT_SEND_BUFFER_CAP  = 16384,
  TRANSPORT_PROTO_HTTP_1_1   = 1,
  TRANSPORT_PROTO_HTTP_2     = 2
};

typedef struct {
  int32_t  fd;
  int32_t  protocol;
  H2Conn   h2;
  uint32_t h2_stream_id;
} TransportConn;

void    transport_conn_init(TransportConn* conn, int32_t fd, int32_t protocol);
bool    transport_send_sse_headers(TransportConn* conn, const char* cors_origin);
bool    transport_send_sse_event(TransportConn* conn, const char* event_data, size_t event_data_length);
bool    transport_send_raw(TransportConn* conn, const char* data, size_t data_length);
bool    transport_recv(TransportConn* conn, const uint8_t* data, uint32_t data_length);
bool    transport_is_active(const TransportConn* conn);
void    transport_close(TransportConn* conn);
int32_t transport_detect_protocol(const uint8_t* buffer, size_t buffer_size);

#endif
