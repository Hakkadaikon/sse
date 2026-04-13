#include "h2_frame.h"

#include "../util/allocator.h"
#include "../util/string.h"

/* --- Internal helpers --- */

static inline void write_u24_be(uint8_t* buf, uint32_t val)
{
  buf[0] = (uint8_t)((val >> 16) & 0xFF);
  buf[1] = (uint8_t)((val >> 8) & 0xFF);
  buf[2] = (uint8_t)(val & 0xFF);
}

static inline void write_u32_be(uint8_t* buf, uint32_t val)
{
  buf[0] = (uint8_t)((val >> 24) & 0xFF);
  buf[1] = (uint8_t)((val >> 16) & 0xFF);
  buf[2] = (uint8_t)((val >> 8) & 0xFF);
  buf[3] = (uint8_t)(val & 0xFF);
}

static inline void write_u16_be(uint8_t* buf, uint16_t val)
{
  buf[0] = (uint8_t)((val >> 8) & 0xFF);
  buf[1] = (uint8_t)(val & 0xFF);
}

static inline uint32_t read_u24_be(const uint8_t* buf)
{
  return ((uint32_t)buf[0] << 16) | ((uint32_t)buf[1] << 8) | (uint32_t)buf[2];
}

static inline uint32_t read_u32_be(const uint8_t* buf)
{
  return ((uint32_t)buf[0] << 24) | ((uint32_t)buf[1] << 16) |
         ((uint32_t)buf[2] << 8) | (uint32_t)buf[3];
}

static inline uint16_t read_u16_be(const uint8_t* buf)
{
  return (uint16_t)(((uint16_t)buf[0] << 8) | (uint16_t)buf[1]);
}

/* --- Public functions --- */

size_t h2_frame_encode_header(const H2FrameHeader* header, uint8_t* buffer, size_t buffer_capacity)
{
  require_not_null(header, (size_t)-1);
  require_not_null(buffer, (size_t)-1);

  if (buffer_capacity < H2_FRAME_HEADER_SIZE) {
    return (size_t)-1;
  }

  write_u24_be(buffer, header->length);
  buffer[3] = header->type;
  buffer[4] = header->flags;
  /* R bit (MSB) is reserved and must be 0; mask the stream_id to 31 bits */
  write_u32_be(buffer + 5, header->stream_id & 0x7FFFFFFF);

  return H2_FRAME_HEADER_SIZE;
}

bool h2_frame_decode_header(const uint8_t* buffer, size_t buffer_size, H2FrameHeader* header)
{
  require_not_null(buffer, false);
  require_not_null(header, false);

  if (buffer_size < (size_t)H2_FRAME_HEADER_SIZE) {
    return false;
  }

  header->length    = read_u24_be(buffer);
  header->type      = buffer[3];
  header->flags     = buffer[4];
  /* Strip the reserved R bit */
  header->stream_id = read_u32_be(buffer + 5) & 0x7FFFFFFF;

  return true;
}

size_t h2_frame_encode(const H2Frame* frame, uint8_t* buffer, size_t buffer_capacity)
{
  require_not_null(frame, 0);
  require_not_null(buffer, 0);

  size_t total = (size_t)H2_FRAME_HEADER_SIZE + (size_t)frame->payload_length;
  if (buffer_capacity < total) {
    return 0;
  }

  size_t header_written = h2_frame_encode_header(&frame->header, buffer, buffer_capacity);
  if (header_written == (size_t)-1) {
    return 0;
  }

  if (frame->payload_length > 0) {
    _memcpy(buffer + H2_FRAME_HEADER_SIZE, frame->payload, frame->payload_length);
  }

  return total;
}

size_t h2_frame_build_settings(const H2Settings* settings, uint8_t* buffer, size_t buffer_capacity)
{
  require_not_null(settings, 0);
  require_not_null(buffer, 0);

  uint32_t payload_length = settings->count * 6;
  size_t   total          = (size_t)H2_FRAME_HEADER_SIZE + (size_t)payload_length;

  if (buffer_capacity < total) {
    return 0;
  }

  H2FrameHeader header;
  _memset(&header, 0, sizeof(header));
  header.length    = payload_length;
  header.type      = (uint8_t)H2_FRAME_SETTINGS;
  header.flags     = (uint8_t)H2_FLAG_NONE;
  header.stream_id = 0;

  h2_frame_encode_header(&header, buffer, buffer_capacity);

  uint8_t* p = buffer + H2_FRAME_HEADER_SIZE;
  for (uint32_t i = 0; i < settings->count; i++) {
    write_u16_be(p, settings->entries[i].id);
    p += 2;
    write_u32_be(p, settings->entries[i].value);
    p += 4;
  }

  return total;
}

size_t h2_frame_build_settings_ack(uint8_t* buffer, size_t buffer_capacity)
{
  require_not_null(buffer, 0);

  if (buffer_capacity < (size_t)H2_FRAME_HEADER_SIZE) {
    return 0;
  }

  H2FrameHeader header;
  _memset(&header, 0, sizeof(header));
  header.length    = 0;
  header.type      = (uint8_t)H2_FRAME_SETTINGS;
  header.flags     = (uint8_t)H2_FLAG_ACK;
  header.stream_id = 0;

  return h2_frame_encode_header(&header, buffer, buffer_capacity);
}

size_t h2_frame_build_window_update(
  uint32_t stream_id,
  uint32_t increment,
  uint8_t* buffer,
  size_t   buffer_capacity)
{
  require_not_null(buffer, 0);

  size_t total = (size_t)H2_FRAME_HEADER_SIZE + 4;
  if (buffer_capacity < total) {
    return 0;
  }

  H2FrameHeader header;
  _memset(&header, 0, sizeof(header));
  header.length    = 4;
  header.type      = (uint8_t)H2_FRAME_WINDOW_UPDATE;
  header.flags     = (uint8_t)H2_FLAG_NONE;
  header.stream_id = stream_id;

  h2_frame_encode_header(&header, buffer, buffer_capacity);

  /* Window Size Increment: 31 bits, R bit must be 0 */
  write_u32_be(buffer + H2_FRAME_HEADER_SIZE, increment & 0x7FFFFFFF);

  return total;
}

size_t h2_frame_build_ping_ack(const uint8_t opaque_data[8], uint8_t* buffer, size_t buffer_capacity)
{
  require_not_null(opaque_data, 0);
  require_not_null(buffer, 0);

  size_t total = (size_t)H2_FRAME_HEADER_SIZE + 8;
  if (buffer_capacity < total) {
    return 0;
  }

  H2FrameHeader header;
  _memset(&header, 0, sizeof(header));
  header.length    = 8;
  header.type      = (uint8_t)H2_FRAME_PING;
  header.flags     = (uint8_t)H2_FLAG_ACK;
  header.stream_id = 0;

  h2_frame_encode_header(&header, buffer, buffer_capacity);
  _memcpy(buffer + H2_FRAME_HEADER_SIZE, opaque_data, 8);

  return total;
}

size_t h2_frame_build_goaway(const H2GoawayPayload* goaway, uint8_t* buffer, size_t buffer_capacity)
{
  require_not_null(goaway, 0);
  require_not_null(buffer, 0);

  uint32_t payload_length = 8 + goaway->debug_length;
  size_t   total          = (size_t)H2_FRAME_HEADER_SIZE + (size_t)payload_length;

  if (buffer_capacity < total) {
    return 0;
  }

  H2FrameHeader header;
  _memset(&header, 0, sizeof(header));
  header.length    = payload_length;
  header.type      = (uint8_t)H2_FRAME_GOAWAY;
  header.flags     = (uint8_t)H2_FLAG_NONE;
  header.stream_id = 0;

  h2_frame_encode_header(&header, buffer, buffer_capacity);

  uint8_t* p = buffer + H2_FRAME_HEADER_SIZE;
  /* Last-Stream-ID: 31 bits, R bit = 0 */
  write_u32_be(p, goaway->last_stream_id & 0x7FFFFFFF);
  p += 4;
  write_u32_be(p, goaway->error_code);
  p += 4;

  if (goaway->debug_length > 0) {
    _memcpy(p, goaway->debug_data, goaway->debug_length);
  }

  return total;
}

size_t h2_frame_build_rst_stream(
  uint32_t stream_id,
  uint32_t error_code,
  uint8_t* buffer,
  size_t   buffer_capacity)
{
  require_not_null(buffer, 0);

  size_t total = (size_t)H2_FRAME_HEADER_SIZE + 4;
  if (buffer_capacity < total) {
    return 0;
  }

  H2FrameHeader header;
  _memset(&header, 0, sizeof(header));
  header.length    = 4;
  header.type      = (uint8_t)H2_FRAME_RST_STREAM;
  header.flags     = (uint8_t)H2_FLAG_NONE;
  header.stream_id = stream_id;

  h2_frame_encode_header(&header, buffer, buffer_capacity);
  write_u32_be(buffer + H2_FRAME_HEADER_SIZE, error_code);

  return total;
}

size_t h2_frame_build_data(
  uint32_t       stream_id,
  const uint8_t* payload,
  uint32_t       payload_length,
  uint8_t        flags,
  uint8_t*       buffer,
  size_t         buffer_capacity)
{
  require_not_null(buffer, 0);

  size_t total = (size_t)H2_FRAME_HEADER_SIZE + (size_t)payload_length;
  if (buffer_capacity < total) {
    return 0;
  }

  H2FrameHeader header;
  _memset(&header, 0, sizeof(header));
  header.length    = payload_length;
  header.type      = (uint8_t)H2_FRAME_DATA;
  header.flags     = flags;
  header.stream_id = stream_id;

  h2_frame_encode_header(&header, buffer, buffer_capacity);

  if (payload_length > 0 && payload != NULL) {
    _memcpy(buffer + H2_FRAME_HEADER_SIZE, payload, payload_length);
  }

  return total;
}

bool h2_frame_parse_settings(const uint8_t* payload, uint32_t payload_length, H2Settings* settings)
{
  require_not_null(payload, false);
  require_not_null(settings, false);

  /* Each entry is 6 bytes; length must be a multiple of 6 */
  if (payload_length % 6 != 0) {
    return false;
  }

  uint32_t count = payload_length / 6;
  if (count > H2_SETTINGS_MAX_ENTRIES) {
    return false;
  }

  _memset(settings, 0, sizeof(H2Settings));
  settings->count = count;

  const uint8_t* p = payload;
  for (uint32_t i = 0; i < count; i++) {
    settings->entries[i].id    = read_u16_be(p);
    p += 2;
    settings->entries[i].value = read_u32_be(p);
    p += 4;
  }

  return true;
}

bool h2_frame_parse_goaway(const uint8_t* payload, uint32_t payload_length, H2GoawayPayload* goaway)
{
  require_not_null(payload, false);
  require_not_null(goaway, false);

  /* Minimum GOAWAY payload is 8 bytes (4 last_stream_id + 4 error_code) */
  if (payload_length < 8) {
    return false;
  }

  _memset(goaway, 0, sizeof(H2GoawayPayload));

  goaway->last_stream_id = read_u32_be(payload) & 0x7FFFFFFF;
  goaway->error_code     = read_u32_be(payload + 4);

  uint32_t debug_length = payload_length - 8;
  if (debug_length > H2_GOAWAY_DEBUG_CAPACITY) {
    debug_length = H2_GOAWAY_DEBUG_CAPACITY;
  }

  goaway->debug_length = debug_length;
  if (debug_length > 0) {
    _memcpy(goaway->debug_data, payload + 8, debug_length);
  }

  return true;
}

uint32_t h2_frame_validate(const H2FrameHeader* header)
{
  require_not_null(header, H2_PROTOCOL_ERROR);

  /* SETTINGS frames MUST be on stream 0 */
  if (header->type == H2_FRAME_SETTINGS && header->stream_id != 0) {
    return (uint32_t)H2_PROTOCOL_ERROR;
  }

  /* PING frames MUST have a length of exactly 8 */
  if (header->type == H2_FRAME_PING && header->length != 8) {
    return (uint32_t)H2_FRAME_SIZE_ERROR;
  }

  return (uint32_t)H2_NO_ERROR;
}
