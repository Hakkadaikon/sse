#ifndef SSE_H2_FRAME_H_
#define SSE_H2_FRAME_H_

#include "../util/types.h"

enum {
  H2_FRAME_HEADER_SIZE      = 9,
  H2_DEFAULT_MAX_FRAME_SIZE = 16384,
  H2_MAX_FRAME_SIZE_UPPER   = 16777215,
  H2_FRAME_PAYLOAD_CAPACITY = 16384,
  H2_SETTINGS_MAX_ENTRIES   = 8,
  H2_GOAWAY_DEBUG_CAPACITY  = 256,
  H2_PREFACE_LENGTH         = 24,
  H2_WINDOW_SIZE_DEFAULT    = 65535,
  H2_WINDOW_SIZE_MAX        = 2147483647
};

enum {
  H2_FRAME_DATA          = 0x00,
  H2_FRAME_HEADERS       = 0x01,
  H2_FRAME_PRIORITY      = 0x02,
  H2_FRAME_RST_STREAM    = 0x03,
  H2_FRAME_SETTINGS      = 0x04,
  H2_FRAME_PUSH_PROMISE  = 0x05,
  H2_FRAME_PING          = 0x06,
  H2_FRAME_GOAWAY        = 0x07,
  H2_FRAME_WINDOW_UPDATE = 0x08,
  H2_FRAME_CONTINUATION  = 0x09
};

enum {
  H2_FLAG_NONE        = 0x00,
  H2_FLAG_ACK         = 0x01,
  H2_FLAG_END_STREAM  = 0x01,
  H2_FLAG_END_HEADERS = 0x04,
  H2_FLAG_PADDED      = 0x08,
  H2_FLAG_PRIORITY    = 0x20
};

enum {
  H2_NO_ERROR            = 0x00,
  H2_PROTOCOL_ERROR      = 0x01,
  H2_INTERNAL_ERROR      = 0x02,
  H2_FLOW_CONTROL_ERROR  = 0x03,
  H2_SETTINGS_TIMEOUT    = 0x04,
  H2_ERR_STREAM_CLOSED   = 0x05,
  H2_FRAME_SIZE_ERROR    = 0x06,
  H2_REFUSED_STREAM      = 0x07,
  H2_CANCEL              = 0x08,
  H2_COMPRESSION_ERROR   = 0x09,
  H2_CONNECT_ERROR       = 0x0a,
  H2_ENHANCE_YOUR_CALM   = 0x0b,
  H2_INADEQUATE_SECURITY = 0x0c,
  H2_HTTP_1_1_REQUIRED   = 0x0d
};

enum {
  H2_SETTINGS_HEADER_TABLE_SIZE      = 0x01,
  H2_SETTINGS_ENABLE_PUSH            = 0x02,
  H2_SETTINGS_MAX_CONCURRENT_STREAMS = 0x03,
  H2_SETTINGS_INITIAL_WINDOW_SIZE    = 0x04,
  H2_SETTINGS_MAX_FRAME_SIZE         = 0x05,
  H2_SETTINGS_MAX_HEADER_LIST_SIZE   = 0x06
};

typedef struct {
  uint32_t length;
  uint8_t  type;
  uint8_t  flags;
  uint32_t stream_id;
} H2FrameHeader;

typedef struct {
  H2FrameHeader header;
  uint8_t       payload[H2_FRAME_PAYLOAD_CAPACITY];
  uint32_t      payload_length;
} H2Frame;

typedef struct {
  uint16_t id;
  uint32_t value;
} H2SettingsEntry;

typedef struct {
  H2SettingsEntry entries[H2_SETTINGS_MAX_ENTRIES];
  uint32_t        count;
} H2Settings;

typedef struct {
  uint32_t last_stream_id;
  uint32_t error_code;
  char     debug_data[H2_GOAWAY_DEBUG_CAPACITY];
  uint32_t debug_length;
} H2GoawayPayload;

size_t   h2_frame_encode_header(const H2FrameHeader* header, uint8_t* buffer, size_t buffer_capacity);
bool     h2_frame_decode_header(const uint8_t* buffer, size_t buffer_size, H2FrameHeader* header);
size_t   h2_frame_encode(const H2Frame* frame, uint8_t* buffer, size_t buffer_capacity);
size_t   h2_frame_build_settings(const H2Settings* settings, uint8_t* buffer, size_t buffer_capacity);
size_t   h2_frame_build_settings_ack(uint8_t* buffer, size_t buffer_capacity);
size_t   h2_frame_build_window_update(uint32_t stream_id, uint32_t increment, uint8_t* buffer, size_t buffer_capacity);
size_t   h2_frame_build_ping_ack(const uint8_t opaque_data[8], uint8_t* buffer, size_t buffer_capacity);
size_t   h2_frame_build_goaway(const H2GoawayPayload* goaway, uint8_t* buffer, size_t buffer_capacity);
size_t   h2_frame_build_rst_stream(uint32_t stream_id, uint32_t error_code, uint8_t* buffer, size_t buffer_capacity);
size_t   h2_frame_build_data(uint32_t stream_id, const uint8_t* payload, uint32_t payload_length, uint8_t flags, uint8_t* buffer, size_t buffer_capacity);
bool     h2_frame_parse_settings(const uint8_t* payload, uint32_t payload_length, H2Settings* settings);
bool     h2_frame_parse_goaway(const uint8_t* payload, uint32_t payload_length, H2GoawayPayload* goaway);
uint32_t h2_frame_validate(const H2FrameHeader* header);

#endif
