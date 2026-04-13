#include "h2_hpack.h"

#include "../util/allocator.h"
#include "../util/string.h"

// =============================================================================
// HPACK Static Table (RFC 7541 Appendix A)
// =============================================================================

static const H2HpackStaticEntry s_static_table[H2_HPACK_STATIC_TABLE_SIZE] = {
  /* 1  */ {":authority", ""},
  /* 2  */ {":method", "GET"},
  /* 3  */ {":method", "POST"},
  /* 4  */ {":path", "/"},
  /* 5  */ {":path", "/index.html"},
  /* 6  */ {":scheme", "http"},
  /* 7  */ {":scheme", "https"},
  /* 8  */ {":status", "200"},
  /* 9  */ {":status", "204"},
  /* 10 */ {":status", "206"},
  /* 11 */ {":status", "304"},
  /* 12 */ {":status", "400"},
  /* 13 */ {":status", "404"},
  /* 14 */ {":status", "500"},
  /* 15 */ {"accept-charset", ""},
  /* 16 */ {"accept-encoding", "gzip, deflate"},
  /* 17 */ {"accept-language", ""},
  /* 18 */ {"accept-ranges", ""},
  /* 19 */ {"accept", ""},
  /* 20 */ {"access-control-allow-origin", ""},
  /* 21 */ {"age", ""},
  /* 22 */ {"allow", ""},
  /* 23 */ {"authorization", ""},
  /* 24 */ {"cache-control", ""},
  /* 25 */ {"content-disposition", ""},
  /* 26 */ {"content-encoding", ""},
  /* 27 */ {"content-language", ""},
  /* 28 */ {"content-length", ""},
  /* 29 */ {"content-location", ""},
  /* 30 */ {"content-range", ""},
  /* 31 */ {"content-type", ""},
  /* 32 */ {"cookie", ""},
  /* 33 */ {"date", ""},
  /* 34 */ {"etag", ""},
  /* 35 */ {"expect", ""},
  /* 36 */ {"expires", ""},
  /* 37 */ {"from", ""},
  /* 38 */ {"host", ""},
  /* 39 */ {"if-match", ""},
  /* 40 */ {"if-modified-since", ""},
  /* 41 */ {"if-none-match", ""},
  /* 42 */ {"if-range", ""},
  /* 43 */ {"if-unmodified-since", ""},
  /* 44 */ {"last-modified", ""},
  /* 45 */ {"link", ""},
  /* 46 */ {"location", ""},
  /* 47 */ {"max-forwards", ""},
  /* 48 */ {"proxy-authenticate", ""},
  /* 49 */ {"proxy-authorization", ""},
  /* 50 */ {"range", ""},
  /* 51 */ {"referer", ""},
  /* 52 */ {"refresh", ""},
  /* 53 */ {"retry-after", ""},
  /* 54 */ {"server", ""},
  /* 55 */ {"set-cookie", ""},
  /* 56 */ {"strict-transport-security", ""},
  /* 57 */ {"transfer-encoding", ""},
  /* 58 */ {"user-agent", ""},
  /* 59 */ {"vary", ""},
  /* 60 */ {"via", ""},
  /* 61 */ {"www-authenticate", ""},
};

// =============================================================================
// Huffman Decode Table (RFC 7541 Appendix B)
// Each entry: {code, code_bits, symbol}
// =============================================================================

typedef struct {
  uint32_t code;
  uint8_t  bits;
  uint8_t  sym;
} HuffmanEntry;

// RFC 7541 Appendix B - Huffman Code Table (256 symbols + EOS)
// We only need the decode path: given bits, find symbol.
// Using a flat bit-by-bit decode approach with a simple node tree.

enum { HUFFMAN_NODE_CAP = 1024 };

typedef struct {
  int16_t children[2]; // -1 = not set, >= 0 = node index, -2-sym = leaf with symbol
  int16_t sym;         // >= 0 means leaf
} HuffNode;

// The Huffman codes from RFC 7541 Appendix B (only the 256 byte symbols)
// Format: {symbol, code, num_bits}
typedef struct {
  uint8_t  sym;
  uint32_t code;
  uint8_t  bits;
} HuffCode;

static const HuffCode s_huff_codes[256] = {
  {0,   0x1ff8,     13},
  {1,   0x7fffd8,   23},
  {2,   0xfffffe2,  28},
  {3,   0xfffffe3,  28},
  {4,   0xfffffe4,  28},
  {5,   0xfffffe5,  28},
  {6,   0xfffffe6,  28},
  {7,   0xfffffe7,  28},
  {8,   0xfffffe8,  28},
  {9,   0xffffea,   24},
  {10,  0x3ffffffc, 30},
  {11,  0xfffffe9,  28},
  {12,  0xfffffea,  28},
  {13,  0x3ffffffd, 30},
  {14,  0xfffffeb,  28},
  {15,  0xfffffec,  28},
  {16,  0xfffffed,  28},
  {17,  0xfffffee,  28},
  {18,  0xfffffef,  28},
  {19,  0xffffff0,  28},
  {20,  0xffffff1,  28},
  {21,  0xffffff2,  28},
  {22,  0x3ffffffe, 30},
  {23,  0xffffff3,  28},
  {24,  0xffffff4,  28},
  {25,  0xffffff5,  28},
  {26,  0xffffff6,  28},
  {27,  0xffffff7,  28},
  {28,  0xffffff8,  28},
  {29,  0xffffff9,  28},
  {30,  0xffffffa,  28},
  {31,  0xffffffb,  28},
  {32,  0x14,        6},
  {33,  0x3f8,      10},
  {34,  0x3f9,      10},
  {35,  0xffa,      12},
  {36,  0x1ff9,     13},
  {37,  0x15,        6},
  {38,  0xf8,        8},
  {39,  0x7fa,      11},
  {40,  0x3fa,      10},
  {41,  0x3fb,      10},
  {42,  0xf9,        8},
  {43,  0x7fb,      11},
  {44,  0xfa,        8},
  {45,  0x16,        6},
  {46,  0x17,        6},
  {47,  0x18,        6},
  {48,  0x0,         5},
  {49,  0x1,         5},
  {50,  0x2,         5},
  {51,  0x19,        6},
  {52,  0x1a,        6},
  {53,  0x1b,        6},
  {54,  0x1c,        6},
  {55,  0x1d,        6},
  {56,  0x1e,        6},
  {57,  0x1f,        6},
  {58,  0x5c,        7},
  {59,  0xfb,        8},
  {60,  0x7ffc,     15},
  {61,  0x20,        6},
  {62,  0xffb,      12},
  {63,  0x3fc,      10},
  {64,  0x1ffa,     13},
  {65,  0x21,        6},
  {66,  0x5d,        7},
  {67,  0x5e,        7},
  {68,  0x5f,        7},
  {69,  0x60,        7},
  {70,  0x61,        7},
  {71,  0x62,        7},
  {72,  0x63,        7},
  {73,  0x64,        7},
  {74,  0x65,        7},
  {75,  0x66,        7},
  {76,  0x67,        7},
  {77,  0x68,        7},
  {78,  0x69,        7},
  {79,  0x6a,        7},
  {80,  0x6b,        7},
  {81,  0x6c,        7},
  {82,  0x6d,        7},
  {83,  0x6e,        7},
  {84,  0x6f,        7},
  {85,  0x70,        7},
  {86,  0x71,        7},
  {87,  0x72,        7},
  {88,  0xfc,        8},
  {89,  0x73,        7},
  {90,  0xfd,        8},
  {91,  0x1ffb,     13},
  {92,  0x7fff0,    19},
  {93,  0x1ffc,     13},
  {94,  0x3ffc,     14},
  {95,  0x22,        6},
  {96,  0x7ffd,     15},
  {97,  0x3,         5},
  {98,  0x23,        6},
  {99,  0x4,         5},
  {100, 0x24,        6},
  {101, 0x5,         5},
  {102, 0x25,        6},
  {103, 0x26,        6},
  {104, 0x27,        6},
  {105, 0x6,         5},
  {106, 0x74,        7},
  {107, 0x75,        7},
  {108, 0x28,        6},
  {109, 0x29,        6},
  {110, 0x2a,        6},
  {111, 0x7,         5},
  {112, 0x2b,        6},
  {113, 0x76,        7},
  {114, 0x2c,        6},
  {115, 0x8,         5},
  {116, 0x9,         5},
  {117, 0x2d,        6},
  {118, 0x77,        7},
  {119, 0x78,        7},
  {120, 0x79,        7},
  {121, 0x7a,        7},
  {122, 0x7b,        7},
  {123, 0x7ffe,     15},
  {124, 0x7fc,      11},
  {125, 0x3ffd,     14},
  {126, 0x1ffd,     13},
  {127, 0xffffffc,  28},
  {128, 0xfffe6,    20},
  {129, 0x3fffd2,   22},
  {130, 0xfffe7,    20},
  {131, 0xfffe8,    20},
  {132, 0x3fffd3,   22},
  {133, 0x3fffd4,   22},
  {134, 0x3fffd5,   22},
  {135, 0x7fffd9,   23},
  {136, 0x3fffd6,   22},
  {137, 0x7fffda,   23},
  {138, 0x7fffdb,   23},
  {139, 0x7fffdc,   23},
  {140, 0x7fffdd,   23},
  {141, 0x7fffde,   23},
  {142, 0xffffeb,   24},
  {143, 0x7fffdf,   23},
  {144, 0xffffec,   24},
  {145, 0xffffed,   24},
  {146, 0x3fffd7,   22},
  {147, 0x7fffe0,   23},
  {148, 0xffffee,   24},
  {149, 0x7fffe1,   23},
  {150, 0x7fffe2,   23},
  {151, 0x7fffe3,   23},
  {152, 0x7fffe4,   23},
  {153, 0x1fffdc,   21},
  {154, 0x3fffd8,   22},
  {155, 0x7fffe5,   23},
  {156, 0x3fffd9,   22},
  {157, 0x7fffe6,   23},
  {158, 0x7fffe7,   23},
  {159, 0xffffef,   24},
  {160, 0x3fffda,   22},
  {161, 0x1fffdd,   21},
  {162, 0xfffe9,    20},
  {163, 0x3fffdb,   22},
  {164, 0x3fffdc,   22},
  {165, 0x7fffe8,   23},
  {166, 0x7fffe9,   23},
  {167, 0x1fffde,   21},
  {168, 0x7fffea,   23},
  {169, 0x3fffdd,   22},
  {170, 0x3fffde,   22},
  {171, 0xfffff0,   24},
  {172, 0x1fffdf,   21},
  {173, 0x3fffdf,   22},
  {174, 0x7fffeb,   23},
  {175, 0x7fffec,   23},
  {176, 0x1fffe0,   21},
  {177, 0x1fffe1,   21},
  {178, 0x3fffe0,   22},
  {179, 0x1fffe2,   21},
  {180, 0x7fffed,   23},
  {181, 0x3fffe1,   22},
  {182, 0x7fffee,   23},
  {183, 0x7fffef,   23},
  {184, 0xfffea,    20},
  {185, 0x3fffe2,   22},
  {186, 0x3fffe3,   22},
  {187, 0x3fffe4,   22},
  {188, 0x7ffff0,   23},
  {189, 0x3fffe5,   22},
  {190, 0x3fffe6,   22},
  {191, 0x7ffff1,   23},
  {192, 0x3ffffe0,  26},
  {193, 0x3ffffe1,  26},
  {194, 0xfffeb,    20},
  {195, 0x7fff1,    19},
  {196, 0x3fffe7,   22},
  {197, 0x7ffff2,   23},
  {198, 0x3fffe8,   22},
  {199, 0x1ffffec,  25},
  {200, 0x3ffffe2,  26},
  {201, 0x3ffffe3,  26},
  {202, 0x3ffffe4,  26},
  {203, 0x7ffffde,  27},
  {204, 0x7ffffdf,  27},
  {205, 0x3ffffe5,  26},
  {206, 0xfffff1,   24},
  {207, 0x1ffffed,  25},
  {208, 0x7fff2,    19},
  {209, 0x1fffe3,   21},
  {210, 0x3ffffe6,  26},
  {211, 0x7ffffe0,  27},
  {212, 0x7ffffe1,  27},
  {213, 0x3ffffe7,  26},
  {214, 0x7ffffe2,  27},
  {215, 0xfffff2,   24},
  {216, 0x1fffe4,   21},
  {217, 0x1fffe5,   21},
  {218, 0x3ffffe8,  26},
  {219, 0x3ffffe9,  26},
  {220, 0xffffffd,  28},
  {221, 0x7ffffe3,  27},
  {222, 0x7ffffe4,  27},
  {223, 0x7ffffe5,  27},
  {224, 0xfffec,    20},
  {225, 0xfffff3,   24},
  {226, 0xfffed,    20},
  {227, 0x1fffe6,   21},
  {228, 0x3fffe9,   22},
  {229, 0x1fffe7,   21},
  {230, 0x1fffe8,   21},
  {231, 0x7ffff3,   23},
  {232, 0x3fffea,   22},
  {233, 0x3fffeb,   22},
  {234, 0x1ffffee,  25},
  {235, 0x1ffffef,  25},
  {236, 0xfffff4,   24},
  {237, 0xfffff5,   24},
  {238, 0x3ffffea,  26},
  {239, 0x7ffff4,   23},
  {240, 0x3ffffeb,  26},
  {241, 0x7ffffe6,  27},
  {242, 0x3ffffec,  26},
  {243, 0x3ffffed,  26},
  {244, 0x7ffffe7,  27},
  {245, 0x7ffffe8,  27},
  {246, 0x7ffffe9,  27},
  {247, 0x7ffffea,  27},
  {248, 0x7ffffeb,  27},
  {249, 0xffffffe,  28},
  {250, 0x7ffffec,  27},
  {251, 0x7ffffed,  27},
  {252, 0x7ffffee,  27},
  {253, 0x7ffffef,  27},
  {254, 0x7fffff0,  27},
  {255, 0x3ffffee,  26},
};

// =============================================================================
// Static Table API
// =============================================================================

const H2HpackStaticEntry* h2_hpack_static_lookup(uint32_t index)
{
  if (index < 1 || index > H2_HPACK_STATIC_TABLE_SIZE) {
    return (const H2HpackStaticEntry*)NULL;
  }
  return &s_static_table[index - 1];
}

uint32_t h2_hpack_static_find(const char* name, const char* value)
{
  require_not_null(name, 0);

  size_t   name_len = _strlen(name);
  uint32_t name_match = 0;

  for (uint32_t i = 0; i < H2_HPACK_STATIC_TABLE_SIZE; i++) {
    size_t entry_name_len = _strlen(s_static_table[i].name);
    if (entry_name_len != name_len) {
      continue;
    }
    if (!_strncmp_sensitive(s_static_table[i].name, name, entry_name_len, name_len, true)) {
      continue;
    }
    // Name matches
    if (value == NULL) {
      // Return first name match
      if (name_match == 0) {
        name_match = i + 1;
      }
      continue;
    }
    // Check value too
    size_t val_len       = _strlen(value);
    size_t entry_val_len = _strlen(s_static_table[i].value);
    if (entry_val_len == val_len &&
        _strncmp_sensitive(s_static_table[i].value, value, entry_val_len, val_len, true)) {
      return i + 1;
    }
    // Name matched but value didn't — save as fallback
    if (name_match == 0) {
      name_match = i + 1;
    }
  }

  return name_match;
}

// =============================================================================
// Integer Encoding/Decoding (RFC 7541 Section 5.1)
// =============================================================================

size_t h2_hpack_decode_integer(
  const uint8_t* buffer,
  size_t         buffer_size,
  uint8_t        prefix_bits,
  uint32_t*      result)
{
  require_not_null(buffer, (size_t)-1);
  require_not_null(result, (size_t)-1);
  require(prefix_bits >= 1 && prefix_bits <= 8, (size_t)-1);
  require(buffer_size >= 1, (size_t)-1);

  uint32_t prefix_max = (uint32_t)((1u << prefix_bits) - 1u);
  uint32_t val        = buffer[0] & (uint8_t)prefix_max;

  if (val < prefix_max) {
    *result = val;
    return 1;
  }

  // Multi-byte
  size_t   pos = 1;
  uint32_t m   = 0;
  while (pos < buffer_size) {
    uint8_t b = buffer[pos++];
    val += (uint32_t)(b & 0x7f) << m;
    m += 7;
    if ((b & 0x80) == 0) {
      break;
    }
  }
  *result = val;
  return pos;
}

size_t h2_hpack_encode_integer(
  uint32_t value,
  uint8_t  prefix_bits,
  uint8_t  prefix_pattern,
  uint8_t* buffer,
  size_t   buffer_capacity)
{
  require_not_null(buffer, (size_t)-1);
  require(buffer_capacity >= 1, (size_t)-1);
  require(prefix_bits >= 1 && prefix_bits <= 8, (size_t)-1);

  uint32_t prefix_max = (uint32_t)((1u << prefix_bits) - 1u);

  if (value < prefix_max) {
    buffer[0] = prefix_pattern | (uint8_t)value;
    return 1;
  }

  // Multi-byte
  buffer[0]      = prefix_pattern | (uint8_t)prefix_max;
  size_t   pos   = 1;
  uint32_t rem   = value - prefix_max;

  while (rem >= 128) {
    if (pos >= buffer_capacity) {
      return (size_t)-1;
    }
    buffer[pos++] = (uint8_t)((rem & 0x7f) | 0x80);
    rem >>= 7;
  }
  if (pos >= buffer_capacity) {
    return (size_t)-1;
  }
  buffer[pos++] = (uint8_t)rem;
  return pos;
}

// =============================================================================
// Huffman Decode (RFC 7541 Appendix B)
// Bit-by-bit tree traversal approach
// =============================================================================

// We build a decode tree at runtime from s_huff_codes.
// To avoid heap allocation we use a static node pool.

enum { HUFF_TREE_NODES = 1024 };

typedef struct {
  int16_t child[2]; // index into node pool, or -(sym+1) for leaf
  int16_t sym;      // -1 = internal node
} HuffTreeNode;

static HuffTreeNode s_huff_tree[HUFF_TREE_NODES];
static bool         s_huff_tree_built = false;
static int32_t      s_huff_tree_count = 0;

static inline void huff_tree_build(void)
{
  // Initialize root
  s_huff_tree_count = 1;
  s_huff_tree[0].child[0] = -1;
  s_huff_tree[0].child[1] = -1;
  s_huff_tree[0].sym      = -1;

  for (int32_t i = 1; i < HUFF_TREE_NODES; i++) {
    s_huff_tree[i].child[0] = -1;
    s_huff_tree[i].child[1] = -1;
    s_huff_tree[i].sym      = -1;
  }

  for (int32_t si = 0; si < 256; si++) {
    uint32_t code = s_huff_codes[si].code;
    uint8_t  bits = s_huff_codes[si].bits;
    uint8_t  sym  = s_huff_codes[si].sym;

    int32_t node = 0;
    for (int32_t b = (int32_t)bits - 1; b >= 0; b--) {
      int32_t bit = (int32_t)((code >> (uint32_t)b) & 1u);
      if (b == 0) {
        // Leaf
        int32_t leaf = s_huff_tree_count++;
        s_huff_tree[leaf].child[0] = -1;
        s_huff_tree[leaf].child[1] = -1;
        s_huff_tree[leaf].sym      = (int16_t)sym;
        s_huff_tree[node].child[bit] = (int16_t)leaf;
      } else {
        if (s_huff_tree[node].child[bit] < 0) {
          int32_t next = s_huff_tree_count++;
          s_huff_tree[next].child[0] = -1;
          s_huff_tree[next].child[1] = -1;
          s_huff_tree[next].sym      = -1;
          s_huff_tree[node].child[bit] = (int16_t)next;
        }
        node = s_huff_tree[node].child[bit];
      }
    }
  }
  s_huff_tree_built = true;
}

size_t h2_hpack_huffman_decode(
  const uint8_t* input,
  size_t         input_length,
  char*          output,
  size_t         output_capacity)
{
  if (input == NULL || input_length == 0) {
    return 0;
  }
  require_not_null(output, 0);
  require(output_capacity > 0, 0);

  if (!s_huff_tree_built) {
    huff_tree_build();
  }

  size_t  out_pos = 0;
  int32_t node    = 0;

  for (size_t i = 0; i < input_length; i++) {
    uint8_t byte = input[i];
    for (int32_t b = 7; b >= 0; b--) {
      int32_t bit = (int32_t)((byte >> (uint32_t)b) & 1u);
      int32_t next = s_huff_tree[node].child[bit];
      if (next < 0) {
        // Dead end - padding or EOS
        break;
      }
      node = next;
      if (s_huff_tree[node].sym >= 0) {
        // Leaf: emit symbol
        if (out_pos < output_capacity - 1) {
          output[out_pos++] = (char)s_huff_tree[node].sym;
        }
        node = 0; // back to root
      }
    }
  }
  output[out_pos] = '\0';
  return out_pos;
}

// =============================================================================
// String literal helpers for HPACK encode/decode
// =============================================================================

// Write a string literal (no Huffman) to buffer: length byte + data
static inline size_t write_string_literal(
  const char* str,
  size_t      str_len,
  uint8_t*    buf,
  size_t      buf_cap,
  size_t      pos)
{
  if (pos + 1 + str_len > buf_cap) {
    return (size_t)-1;
  }
  buf[pos++] = (uint8_t)str_len; // No Huffman flag
  for (size_t i = 0; i < str_len; i++) {
    buf[pos++] = (uint8_t)str[i];
  }
  return pos;
}

// =============================================================================
// HPACK Encode
// =============================================================================

size_t h2_hpack_encode(
  const H2HpackHeaderList* headers,
  uint8_t*                 buffer,
  size_t                   buffer_capacity)
{
  require_not_null(headers, (size_t)-1);
  require_not_null(buffer, (size_t)-1);
  require(buffer_capacity > 0, (size_t)-1);

  size_t pos = 0;

  for (uint32_t i = 0; i < headers->count; i++) {
    const char* name      = headers->headers[i].name;
    const char* val       = headers->headers[i].value;
    size_t      name_len  = _strlen(name);
    size_t      val_len   = _strlen(val);

    // Try full match (name + value) in static table -> indexed header
    uint32_t full_idx = h2_hpack_static_find(name, val);
    if (full_idx > 0) {
      const H2HpackStaticEntry* e = h2_hpack_static_lookup(full_idx);
      size_t e_val_len = _strlen(e->value);
      if (e_val_len == val_len &&
          _strncmp_sensitive(e->value, val, e_val_len, val_len, true)) {
        // Fully indexed
        if (pos >= buffer_capacity) {
          return (size_t)-1;
        }
        size_t written = h2_hpack_encode_integer(full_idx, 7, 0x80, &buffer[pos], buffer_capacity - pos);
        if (written == (size_t)-1) {
          return (size_t)-1;
        }
        pos += written;
        continue;
      }
    }

    // Try name-only match -> literal with incremental indexing
    uint32_t name_idx = h2_hpack_static_find(name, (const char*)NULL);
    if (name_idx > 0) {
      // 0x40 prefix, 6-bit name index
      if (pos >= buffer_capacity) {
        return (size_t)-1;
      }
      size_t written = h2_hpack_encode_integer(name_idx, 6, 0x40, &buffer[pos], buffer_capacity - pos);
      if (written == (size_t)-1) {
        return (size_t)-1;
      }
      pos += written;
    } else {
      // Literal with new name: 0x40, then 0 as name index, then name string, then value string
      if (pos >= buffer_capacity) {
        return (size_t)-1;
      }
      buffer[pos++] = 0x40;
      // Write name as string literal
      pos = write_string_literal(name, name_len, buffer, buffer_capacity, pos);
      if (pos == (size_t)-1) {
        return (size_t)-1;
      }
    }

    // Write value string literal
    pos = write_string_literal(val, val_len, buffer, buffer_capacity, pos);
    if (pos == (size_t)-1) {
      return (size_t)-1;
    }
  }

  return pos;
}

// =============================================================================
// HPACK Decode
// =============================================================================

bool h2_hpack_decode(
  const uint8_t*    block,
  uint32_t          block_length,
  H2HpackHeaderList* headers)
{
  require_not_null(block, false);
  require_not_null(headers, false);
  require(block_length > 0, false);

  size_t pos = 0;
  headers->count = 0;

  while (pos < block_length) {
    if (headers->count >= H2_HPACK_MAX_HEADERS) {
      break;
    }

    uint8_t first = block[pos];

    if (first & 0x80) {
      // Indexed Header Field Representation (RFC 7541 Section 6.1)
      uint32_t index = 0;
      size_t consumed = h2_hpack_decode_integer(&block[pos], block_length - pos, 7, &index);
      if (consumed == (size_t)-1) {
        return false;
      }
      pos += consumed;

      const H2HpackStaticEntry* e = h2_hpack_static_lookup(index);
      if (e == NULL) {
        return false;
      }

      H2HpackHeader* hdr = &headers->headers[headers->count++];
      size_t nlen = _strlen(e->name);
      size_t vlen = _strlen(e->value);
      if (nlen >= H2_HPACK_HEADER_NAME_CAP) {
        nlen = H2_HPACK_HEADER_NAME_CAP - 1;
      }
      if (vlen >= H2_HPACK_HEADER_VALUE_CAP) {
        vlen = H2_HPACK_HEADER_VALUE_CAP - 1;
      }
      _memcpy(hdr->name, e->name, nlen);
      hdr->name[nlen] = '\0';
      _memcpy(hdr->value, e->value, vlen);
      hdr->value[vlen] = '\0';

    } else if ((first & 0xc0) == 0x40) {
      // Literal Header Field with Incremental Indexing (RFC 7541 Section 6.2.1)
      uint32_t name_index = 0;
      size_t consumed = h2_hpack_decode_integer(&block[pos], block_length - pos, 6, &name_index);
      if (consumed == (size_t)-1) {
        return false;
      }
      pos += consumed;

      H2HpackHeader* hdr = &headers->headers[headers->count++];

      if (name_index > 0) {
        // Name from static table
        const H2HpackStaticEntry* e = h2_hpack_static_lookup(name_index);
        if (e == NULL) {
          return false;
        }
        size_t nlen = _strlen(e->name);
        if (nlen >= H2_HPACK_HEADER_NAME_CAP) {
          nlen = H2_HPACK_HEADER_NAME_CAP - 1;
        }
        _memcpy(hdr->name, e->name, nlen);
        hdr->name[nlen] = '\0';
      } else {
        // Literal name
        if (pos >= block_length) {
          return false;
        }
        uint8_t huff_flag = block[pos] & 0x80;
        uint32_t str_len  = 0;
        consumed = h2_hpack_decode_integer(&block[pos], block_length - pos, 7, &str_len);
        if (consumed == (size_t)-1) {
          return false;
        }
        pos += consumed;
        if (pos + str_len > block_length) {
          return false;
        }
        size_t copy_len = str_len;
        if (copy_len >= H2_HPACK_HEADER_NAME_CAP) {
          copy_len = H2_HPACK_HEADER_NAME_CAP - 1;
        }
        if (huff_flag) {
          h2_hpack_huffman_decode(&block[pos], str_len, hdr->name, H2_HPACK_HEADER_NAME_CAP);
        } else {
          _memcpy(hdr->name, &block[pos], copy_len);
          hdr->name[copy_len] = '\0';
        }
        pos += str_len;
      }

      // Read value
      if (pos >= block_length) {
        return false;
      }
      uint8_t huff_flag = block[pos] & 0x80;
      uint32_t val_len  = 0;
      size_t consumed2 = h2_hpack_decode_integer(&block[pos], block_length - pos, 7, &val_len);
      if (consumed2 == (size_t)-1) {
        return false;
      }
      pos += consumed2;
      if (pos + val_len > block_length) {
        return false;
      }
      size_t copy_len = val_len;
      if (copy_len >= H2_HPACK_HEADER_VALUE_CAP) {
        copy_len = H2_HPACK_HEADER_VALUE_CAP - 1;
      }
      if (huff_flag) {
        h2_hpack_huffman_decode(&block[pos], val_len, hdr->value, H2_HPACK_HEADER_VALUE_CAP);
      } else {
        _memcpy(hdr->value, &block[pos], copy_len);
        hdr->value[copy_len] = '\0';
      }
      pos += val_len;

    } else {
      // Literal Header Field without Indexing / Never Indexed (0x00 or 0x10 prefix)
      uint8_t prefix_bits = ((first & 0xf0) == 0x10) ? 4 : 4;
      uint32_t name_index = 0;
      size_t consumed = h2_hpack_decode_integer(&block[pos], block_length - pos, prefix_bits, &name_index);
      if (consumed == (size_t)-1) {
        return false;
      }
      pos += consumed;

      H2HpackHeader* hdr = &headers->headers[headers->count++];

      if (name_index > 0) {
        const H2HpackStaticEntry* e = h2_hpack_static_lookup(name_index);
        if (e == NULL) {
          return false;
        }
        size_t nlen = _strlen(e->name);
        if (nlen >= H2_HPACK_HEADER_NAME_CAP) {
          nlen = H2_HPACK_HEADER_NAME_CAP - 1;
        }
        _memcpy(hdr->name, e->name, nlen);
        hdr->name[nlen] = '\0';
      } else {
        // Literal name string
        if (pos >= block_length) {
          return false;
        }
        uint8_t huff_flag = block[pos] & 0x80;
        uint32_t str_len  = 0;
        consumed = h2_hpack_decode_integer(&block[pos], block_length - pos, 7, &str_len);
        if (consumed == (size_t)-1) {
          return false;
        }
        pos += consumed;
        if (pos + str_len > block_length) {
          return false;
        }
        size_t copy_len = str_len;
        if (copy_len >= H2_HPACK_HEADER_NAME_CAP) {
          copy_len = H2_HPACK_HEADER_NAME_CAP - 1;
        }
        if (huff_flag) {
          h2_hpack_huffman_decode(&block[pos], str_len, hdr->name, H2_HPACK_HEADER_NAME_CAP);
        } else {
          _memcpy(hdr->name, &block[pos], copy_len);
          hdr->name[copy_len] = '\0';
        }
        pos += str_len;
      }

      // Read value
      if (pos >= block_length) {
        return false;
      }
      uint8_t  huff_flag2 = block[pos] & 0x80;
      uint32_t val_len    = 0;
      size_t consumed3 = h2_hpack_decode_integer(&block[pos], block_length - pos, 7, &val_len);
      if (consumed3 == (size_t)-1) {
        return false;
      }
      pos += consumed3;
      if (pos + val_len > block_length) {
        return false;
      }
      size_t copy_len = val_len;
      if (copy_len >= H2_HPACK_HEADER_VALUE_CAP) {
        copy_len = H2_HPACK_HEADER_VALUE_CAP - 1;
      }
      if (huff_flag2) {
        h2_hpack_huffman_decode(&block[pos], val_len, hdr->value, H2_HPACK_HEADER_VALUE_CAP);
      } else {
        _memcpy(hdr->value, &block[pos], copy_len);
        hdr->value[copy_len] = '\0';
      }
      pos += val_len;
    }
  }

  return true;
}

// =============================================================================
// SSE Response Headers Encoder
// =============================================================================

size_t h2_hpack_encode_sse_response_headers(uint8_t* buffer, size_t buffer_capacity)
{
  require_not_null(buffer, (size_t)-1);
  require(buffer_capacity > 0, (size_t)-1);

  size_t pos = 0;

  // :status 200 -> static index 8 -> indexed header representation: 0x88
  if (pos >= buffer_capacity) {
    return (size_t)-1;
  }
  buffer[pos++] = 0x88; // 0x80 | 8

  // content-type: text/event-stream
  // Name from static table index 31 (content-type), literal value
  {
    size_t written = h2_hpack_encode_integer(31, 6, 0x40, &buffer[pos], buffer_capacity - pos);
    if (written == (size_t)-1) {
      return (size_t)-1;
    }
    pos += written;

    const char* val     = "text/event-stream";
    size_t      val_len = _strlen(val);
    pos = write_string_literal(val, val_len, buffer, buffer_capacity, pos);
    if (pos == (size_t)-1) {
      return (size_t)-1;
    }
  }

  // cache-control: no-cache
  // Name from static table index 24 (cache-control), literal value
  {
    size_t written = h2_hpack_encode_integer(24, 6, 0x40, &buffer[pos], buffer_capacity - pos);
    if (written == (size_t)-1) {
      return (size_t)-1;
    }
    pos += written;

    const char* val     = "no-cache";
    size_t      val_len = _strlen(val);
    pos = write_string_literal(val, val_len, buffer, buffer_capacity, pos);
    if (pos == (size_t)-1) {
      return (size_t)-1;
    }
  }

  return pos;
}

size_t h2_hpack_encode_sse_response_headers_with_cors(
  uint8_t*    buffer,
  size_t      buffer_capacity,
  const char* origin)
{
  require_not_null(buffer, (size_t)-1);
  require(buffer_capacity > 0, (size_t)-1);

  size_t pos = h2_hpack_encode_sse_response_headers(buffer, buffer_capacity);
  if (pos == (size_t)-1) {
    return (size_t)-1;
  }

  if (origin == NULL) {
    return pos;
  }

  // access-control-allow-origin: <origin>
  // Name from static table index 20 (access-control-allow-origin), literal value
  size_t written = h2_hpack_encode_integer(20, 6, 0x40, &buffer[pos], buffer_capacity - pos);
  if (written == (size_t)-1) {
    return (size_t)-1;
  }
  pos += written;

  size_t origin_len = _strlen(origin);
  pos = write_string_literal(origin, origin_len, buffer, buffer_capacity, pos);
  if (pos == (size_t)-1) {
    return (size_t)-1;
  }

  return pos;
}
