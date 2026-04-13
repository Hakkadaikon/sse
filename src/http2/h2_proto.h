#ifndef SSE_H2_PROTO_H_
#define SSE_H2_PROTO_H_

#include "../util/types.h"
#include "h2_frame.h"

enum {
  H2_PROTO_UNKNOWN  = 0,
  H2_PROTO_HTTP_1_1 = 1,
  H2_PROTO_HTTP_2   = 2
};

int32_t h2_proto_detect(const uint8_t* buffer, size_t buffer_size);
bool    h2_proto_is_h2c_upgrade(const char* buffer, size_t buffer_size);
size_t  h2_proto_build_upgrade_response(uint8_t* buffer, size_t buffer_capacity);
bool    h2_proto_decode_h2c_settings(const char* header_value, size_t header_value_length, H2Settings* settings);

#endif
