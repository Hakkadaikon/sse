#include "h2_proto.h"

#include "../util/allocator.h"
#include "../util/string.h"

/* HTTP/2 connection preface: "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n" (24 bytes) */
static const char H2_PREFACE[H2_PREFACE_LENGTH] = {
  'P', 'R', 'I', ' ', '*', ' ', 'H', 'T', 'T', 'P', '/', '2', '.', '0',
  '\r', '\n', '\r', '\n', 'S', 'M', '\r', '\n', '\r', '\n'
};

/* --- Public functions --- */

int32_t h2_proto_detect(const uint8_t* buffer, size_t buffer_size)
{
  if (buffer == NULL || buffer_size == 0) {
    return H2_PROTO_UNKNOWN;
  }

  /* Compare up to min(buffer_size, H2_PREFACE_LENGTH) bytes against preface */
  size_t cmp_len = (buffer_size < (size_t)H2_PREFACE_LENGTH)
                   ? buffer_size
                   : (size_t)H2_PREFACE_LENGTH;

  for (size_t i = 0; i < cmp_len; i++) {
    if (buffer[i] != (uint8_t)H2_PREFACE[i]) {
      return H2_PROTO_HTTP_1_1;
    }
  }

  /* All compared bytes matched */
  if (buffer_size < (size_t)H2_PREFACE_LENGTH) {
    /* Partial match — need more data */
    return H2_PROTO_UNKNOWN;
  }

  return H2_PROTO_HTTP_2;
}

bool h2_proto_is_h2c_upgrade(const char* buffer, size_t buffer_size)
{
  require_not_null(buffer, false);
  require_valid_length(buffer_size, false);

  bool has_upgrade  = _strstr_sensitive(buffer, buffer_size, "Upgrade: h2c", 12, true);
  bool has_settings = _strstr_sensitive(buffer, buffer_size, "HTTP2-Settings:", 15, true);

  return (has_upgrade && has_settings);
}

size_t h2_proto_build_upgrade_response(uint8_t* buffer, size_t buffer_capacity)
{
  require_not_null(buffer, 0);

  static const char RESPONSE[] =
      "HTTP/1.1 101 Switching Protocols\r\n"
      "Connection: Upgrade\r\n"
      "Upgrade: h2c\r\n"
      "\r\n";

  size_t len = _strlen(RESPONSE);
  if (buffer_capacity < len) {
    return 0;
  }

  _memcpy(buffer, RESPONSE, len);
  return len;
}

bool h2_proto_decode_h2c_settings(
  const char* header_value,
  size_t      header_value_length,
  H2Settings* settings)
{
  require_not_null(header_value, false);
  require_not_null(settings, false);
  require_valid_length(header_value_length, false);

  /* Stub: not tested */
  return false;
}
