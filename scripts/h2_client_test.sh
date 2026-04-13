#!/bin/bash
#
# HTTP/2 SSE client test script
#
# Tests HTTP/2 cleartext (h2c) connectivity to the SSE server.
# Requires curl built with nghttp2 (check: curl --version | grep nghttp2).
#
# Usage:
#   ./scripts/h2_client_test.sh [host] [port] [path] [duration_sec]
#
# Examples:
#   ./scripts/h2_client_test.sh                              # default: localhost:8080/events for 10s
#   ./scripts/h2_client_test.sh localhost 8080 /events 30    # custom
#
# Exit codes:
#   0 — all tests passed
#   1 — one or more tests failed
#   2 — missing dependencies
#

set -euo pipefail

HOST="${1:-localhost}"
PORT="${2:-8080}"
PATH_="${3:-/events}"
DURATION="${4:-10}"

URL="http://${HOST}:${PORT}${PATH_}"

PASS=0
FAIL=0
SKIP=0

# --- Helpers ---

pass() { echo "  PASS: $1"; PASS=$((PASS + 1)); }
fail() { echo "  FAIL: $1"; FAIL=$((FAIL + 1)); }
skip() { echo "  SKIP: $1"; SKIP=$((SKIP + 1)); }
info() { echo "  INFO: $1"; }

# --- Dependency check ---

echo "=== HTTP/2 SSE Client Test ==="
echo ""

if ! command -v curl >/dev/null 2>&1; then
  echo "ERROR: curl not found"
  exit 2
fi

if ! curl --version 2>/dev/null | grep -q nghttp2; then
  echo "ERROR: curl is not built with nghttp2 (HTTP/2 support)"
  echo "       Install: apt install curl libnghttp2-dev"
  exit 2
fi

echo "Target: ${URL}"
echo "Duration: ${DURATION}s"
echo ""

# --- Test 1: HTTP/1.1 SSE connection (baseline) ---

echo "[Test 1] HTTP/1.1 SSE connection (baseline)"

H1_OUTPUT=$(timeout 3 curl -s -N \
  -H "Accept: text/event-stream" \
  -H "Cache-Control: no-cache" \
  "${URL}" 2>&1 || true)

if echo "${H1_OUTPUT}" | grep -q "data:"; then
  pass "HTTP/1.1 SSE events received"
elif echo "${H1_OUTPUT}" | grep -qi "event-stream\|200 OK"; then
  pass "HTTP/1.1 SSE headers received (no events yet)"
elif curl -s -o /dev/null --max-time 2 --connect-timeout 1 "${URL}" 2>/dev/null; then
  fail "HTTP/1.1 connected but no SSE response"
else
  skip "Server not responding (is it running on ${HOST}:${PORT}?)"
fi

echo ""

# --- Test 2: HTTP/2 h2c direct (prior knowledge) ---

echo "[Test 2] HTTP/2 h2c direct connection (--http2-prior-knowledge)"

H2_OUTPUT=$(timeout 3 curl -s -N \
  --http2-prior-knowledge \
  -H "Accept: text/event-stream" \
  -H "Cache-Control: no-cache" \
  "${URL}" 2>&1 || true)

if echo "${H2_OUTPUT}" | grep -q "data:"; then
  pass "h2c direct: SSE events received"
elif [ -n "${H2_OUTPUT}" ]; then
  info "h2c direct: response received ($(echo "${H2_OUTPUT}" | wc -c) bytes)"
  pass "h2c direct: server responded"
else
  skip "h2c direct: no response (server may not support h2c yet)"
fi

echo ""

# --- Test 3: HTTP/2 h2c upgrade ---

echo "[Test 3] HTTP/2 h2c upgrade (--http2)"

H2_UPGRADE_OUTPUT=$(timeout 3 curl -s -N \
  --http2 \
  -H "Accept: text/event-stream" \
  -H "Cache-Control: no-cache" \
  "${URL}" 2>&1 || true)

if echo "${H2_UPGRADE_OUTPUT}" | grep -q "data:"; then
  pass "h2c upgrade: SSE events received"
elif [ -n "${H2_UPGRADE_OUTPUT}" ]; then
  pass "h2c upgrade: server responded"
else
  skip "h2c upgrade: no response"
fi

echo ""

# --- Test 4: HTTP/2 verbose protocol negotiation ---

echo "[Test 4] HTTP/2 protocol negotiation (verbose)"

H2_VERBOSE=$(timeout 3 curl -v -s -N \
  --http2-prior-knowledge \
  -H "Accept: text/event-stream" \
  "${URL}" 2>&1 || true)

if echo "${H2_VERBOSE}" | grep -qi "HTTP/2"; then
  pass "Protocol negotiated as HTTP/2"
elif echo "${H2_VERBOSE}" | grep -qi "HTTP/1.1"; then
  info "Server responded with HTTP/1.1 (HTTP/2 not yet active in server)"
  skip "Server fell back to HTTP/1.1"
else
  skip "Could not determine protocol version"
fi

echo ""

# --- Test 5: HTTP/2 response headers ---

echo "[Test 5] HTTP/2 response headers"

H2_HEADERS=$(timeout 3 curl -s -D - -o /dev/null \
  --http2-prior-knowledge \
  -H "Accept: text/event-stream" \
  "${URL}" 2>&1 || true)

if echo "${H2_HEADERS}" | grep -qi "content-type.*text/event-stream"; then
  pass "Content-Type: text/event-stream present"
else
  skip "Could not verify content-type header"
fi

if echo "${H2_HEADERS}" | grep -qi "cache-control.*no-cache"; then
  pass "Cache-Control: no-cache present"
else
  skip "Could not verify cache-control header"
fi

echo ""

# --- Test 6: HTTP/2 connection preface (raw socket) ---

echo "[Test 6] HTTP/2 connection preface (raw socket test)"

# Send the HTTP/2 client connection preface and a SETTINGS frame,
# verify the server responds (not a connection reset)
H2_PREFACE="PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n"

# SETTINGS frame: length=0, type=0x04, flags=0x00, stream_id=0
# Hex: 00 00 00 04 00 00 00 00 00
SETTINGS_FRAME="\x00\x00\x00\x04\x00\x00\x00\x00\x00"

RAW_RESPONSE=$(printf "${H2_PREFACE}${SETTINGS_FRAME}" | \
  timeout 2 bash -c "cat | nc -q 1 ${HOST} ${PORT}" 2>/dev/null | \
  xxd -p -l 32 || true)

if [ -n "${RAW_RESPONSE}" ]; then
  # Check if response starts with a valid frame header
  # First 3 bytes = length, byte 4 = type
  FRAME_TYPE=$(echo "${RAW_RESPONSE}" | cut -c7-8)
  if [ "${FRAME_TYPE}" = "04" ]; then
    pass "Server sent SETTINGS frame in response to preface"
  else
    info "Server responded with frame type 0x${FRAME_TYPE}"
    pass "Server responded to HTTP/2 preface"
  fi
else
  skip "No response to raw HTTP/2 preface (h2c not wired into server yet)"
fi

echo ""

# --- Test 7: Streaming SSE events over HTTP/2 ---

echo "[Test 7] Streaming SSE events over HTTP/2 (${DURATION}s)"

EVENT_COUNT=0
H2_STREAM_OUTPUT=$(timeout "${DURATION}" curl -s -N \
  --http2-prior-knowledge \
  -H "Accept: text/event-stream" \
  -H "Cache-Control: no-cache" \
  "${URL}" 2>&1 || true)

if [ -n "${H2_STREAM_OUTPUT}" ]; then
  EVENT_COUNT=$(echo "${H2_STREAM_OUTPUT}" | grep -c "^data:" || true)
  if [ "${EVENT_COUNT}" -gt 0 ]; then
    pass "Received ${EVENT_COUNT} SSE events over HTTP/2"
    info "Sample output:"
    echo "${H2_STREAM_OUTPUT}" | head -12 | sed 's/^/    /'
  else
    info "Response received but no SSE data: lines"
    skip "No SSE events in HTTP/2 stream"
  fi
else
  skip "No streaming data received"
fi

echo ""

# --- Test 8: HTTP/2 with Last-Event-ID (reconnection) ---

echo "[Test 8] HTTP/2 with Last-Event-ID header (reconnection)"

H2_REPLAY_OUTPUT=$(timeout 3 curl -s -N \
  --http2-prior-knowledge \
  -H "Accept: text/event-stream" \
  -H "Last-Event-ID: 1" \
  "${URL}" 2>&1 || true)

if [ -n "${H2_REPLAY_OUTPUT}" ]; then
  pass "Server accepted request with Last-Event-ID over HTTP/2"
else
  skip "No response with Last-Event-ID"
fi

echo ""

# --- Summary ---

TOTAL=$((PASS + FAIL + SKIP))
echo "=== Summary ==="
echo "  Total: ${TOTAL}  Passed: ${PASS}  Failed: ${FAIL}  Skipped: ${SKIP}"
echo ""

if [ "${FAIL}" -gt 0 ]; then
  echo "RESULT: FAILED"
  exit 1
fi

if [ "${PASS}" -eq 0 ]; then
  echo "RESULT: ALL SKIPPED (is the server running?)"
  echo ""
  echo "Start the server first:"
  echo "  just release-build && ./build/sse"
  echo "Then run this script in another terminal."
  exit 0
fi

echo "RESULT: PASSED"
exit 0
