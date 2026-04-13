#ifndef SSE_H2_HPACK_H_
#define SSE_H2_HPACK_H_

#include "../util/types.h"

enum {
  H2_HPACK_STATIC_TABLE_SIZE  = 61,
  H2_HPACK_HEADER_NAME_CAP    = 64,
  H2_HPACK_HEADER_VALUE_CAP   = 256,
  H2_HPACK_MAX_HEADERS        = 32,
  H2_HPACK_ENCODE_BUFFER_CAP  = 4096,
  H2_HPACK_HUFFMAN_TABLE_SIZE = 257
};

typedef struct {
  char name[H2_HPACK_HEADER_NAME_CAP];
  char value[H2_HPACK_HEADER_VALUE_CAP];
} H2HpackHeader;

typedef struct {
  H2HpackHeader headers[H2_HPACK_MAX_HEADERS];
  uint32_t      count;
} H2HpackHeaderList;

typedef struct {
  const char* name;
  const char* value;
} H2HpackStaticEntry;

const H2HpackStaticEntry* h2_hpack_static_lookup(uint32_t index);
uint32_t                  h2_hpack_static_find(const char* name, const char* value);

bool   h2_hpack_decode(const uint8_t* block, uint32_t block_length, H2HpackHeaderList* headers);
size_t h2_hpack_encode(const H2HpackHeaderList* headers, uint8_t* buffer, size_t buffer_capacity);

size_t h2_hpack_encode_sse_response_headers(uint8_t* buffer, size_t buffer_capacity);
size_t h2_hpack_encode_sse_response_headers_with_cors(uint8_t* buffer, size_t buffer_capacity, const char* origin);

size_t h2_hpack_decode_integer(const uint8_t* buffer, size_t buffer_size, uint8_t prefix_bits, uint32_t* result);
size_t h2_hpack_encode_integer(uint32_t value, uint8_t prefix_bits, uint8_t prefix_pattern, uint8_t* buffer, size_t buffer_capacity);

size_t h2_hpack_huffman_decode(const uint8_t* input, size_t input_length, char* output, size_t output_capacity);

#endif
