cmake_minimum_required(VERSION 3.14)

include(FetchContent)
FetchContent_Declare(
  googletest
  URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
)
FetchContent_MakeAvailable(googletest)

enable_testing()

# SSE source files for tests
set(SSE_SOURCES
  ${CMAKE_SOURCE_DIR}/src/sse/sse_event.c
  ${CMAKE_SOURCE_DIR}/src/sse/sse_conn.c
  ${CMAKE_SOURCE_DIR}/src/sse/sse_stream.c
  ${CMAKE_SOURCE_DIR}/src/util/log.c
)

# Unit tests
add_executable(unit_tests
  unit/test_sse_event.cpp
  unit/test_sse_conn.cpp
  unit/test_sse_stream.cpp
  ${SSE_SOURCES}
)
target_link_libraries(unit_tests PRIVATE gtest_main asm)
target_include_directories(unit_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(unit_tests PRIVATE LOG_LEVEL_ERROR)
target_compile_options(unit_tests PRIVATE -Wno-register)
set_target_properties(unit_tests PROPERTIES LINK_FLAGS "-no-pie")

include(GoogleTest)
gtest_discover_tests(unit_tests)

# Integration tests
set(SSE_INTEGRATION_SOURCES
  ${CMAKE_SOURCE_DIR}/src/sse/sse_event.c
  ${CMAKE_SOURCE_DIR}/src/sse/sse_conn.c
  ${CMAKE_SOURCE_DIR}/src/sse/sse_stream.c
  ${CMAKE_SOURCE_DIR}/src/http/http.c
  ${CMAKE_SOURCE_DIR}/src/util/log.c
)

add_executable(integration_tests
  integration/test_sse_server.cpp
  ${SSE_INTEGRATION_SOURCES}
)
target_link_libraries(integration_tests PRIVATE gtest_main asm)
target_include_directories(integration_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(integration_tests PRIVATE LOG_LEVEL_ERROR)
target_compile_options(integration_tests PRIVATE -Wno-register)
set_target_properties(integration_tests PROPERTIES LINK_FLAGS "-no-pie")

gtest_discover_tests(integration_tests)

# SSE server API tests
set(SSE_API_SOURCES
  ${CMAKE_SOURCE_DIR}/src/sse/sse.c
  ${CMAKE_SOURCE_DIR}/src/sse/sse_event.c
  ${CMAKE_SOURCE_DIR}/src/sse/sse_conn.c
  ${CMAKE_SOURCE_DIR}/src/sse/sse_stream.c
  ${CMAKE_SOURCE_DIR}/src/http/http.c
  ${CMAKE_SOURCE_DIR}/src/util/log.c
  ${CMAKE_SOURCE_DIR}/src/util/signal.c
)

add_executable(api_tests
  unit/test_sse_server_api.cpp
  ${SSE_API_SOURCES}
)
target_link_libraries(api_tests PRIVATE gtest_main asm)
target_include_directories(api_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(api_tests PRIVATE LOG_LEVEL_ERROR)
target_compile_options(api_tests PRIVATE -Wno-register)
set_target_properties(api_tests PROPERTIES LINK_FLAGS "-no-pie")

gtest_discover_tests(api_tests)

# HTTP/2 frame-only unit tests (minimal dependencies)
add_executable(h2_frame_tests
  unit/test_h2_frame.cpp
  ${CMAKE_SOURCE_DIR}/src/http2/h2_frame.c
  ${CMAKE_SOURCE_DIR}/src/util/log.c
)
target_link_libraries(h2_frame_tests PRIVATE gtest_main asm)
target_include_directories(h2_frame_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(h2_frame_tests PRIVATE LOG_LEVEL_ERROR)
target_compile_options(h2_frame_tests PRIVATE -Wno-register)
set_target_properties(h2_frame_tests PROPERTIES LINK_FLAGS "-no-pie")

gtest_discover_tests(h2_frame_tests)

# HTTP/2 unit tests
set(H2_SOURCES
  ${CMAKE_SOURCE_DIR}/src/http2/h2_frame.c
  ${CMAKE_SOURCE_DIR}/src/http2/h2_hpack.c
  ${CMAKE_SOURCE_DIR}/src/http2/h2_stream.c
  ${CMAKE_SOURCE_DIR}/src/http2/h2_conn.c
  ${CMAKE_SOURCE_DIR}/src/http2/h2_proto.c
  ${CMAKE_SOURCE_DIR}/src/transport/transport.c
  ${CMAKE_SOURCE_DIR}/src/sse/sse_event.c
  ${CMAKE_SOURCE_DIR}/src/util/log.c
)

add_executable(h2_unit_tests
  unit/test_h2_frame.cpp
  unit/test_h2_hpack.cpp
  unit/test_h2_stream.cpp
  unit/test_h2_conn.cpp
  unit/test_h2_proto.cpp
  ${H2_SOURCES}
)
target_link_libraries(h2_unit_tests PRIVATE gtest_main asm)
target_include_directories(h2_unit_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(h2_unit_tests PRIVATE LOG_LEVEL_ERROR)
target_compile_options(h2_unit_tests PRIVATE -Wno-register)
set_target_properties(h2_unit_tests PROPERTIES LINK_FLAGS "-no-pie")

gtest_discover_tests(h2_unit_tests)

# HTTP/2 integration tests
set(H2_INTEGRATION_SOURCES
  ${CMAKE_SOURCE_DIR}/src/http2/h2_frame.c
  ${CMAKE_SOURCE_DIR}/src/http2/h2_hpack.c
  ${CMAKE_SOURCE_DIR}/src/http2/h2_stream.c
  ${CMAKE_SOURCE_DIR}/src/http2/h2_conn.c
  ${CMAKE_SOURCE_DIR}/src/http2/h2_proto.c
  ${CMAKE_SOURCE_DIR}/src/transport/transport.c
  ${CMAKE_SOURCE_DIR}/src/sse/sse_event.c
  ${CMAKE_SOURCE_DIR}/src/sse/sse_conn.c
  ${CMAKE_SOURCE_DIR}/src/sse/sse_stream.c
  ${CMAKE_SOURCE_DIR}/src/http/http.c
  ${CMAKE_SOURCE_DIR}/src/util/log.c
)

add_executable(h2_integration_tests
  integration/test_h2_server.cpp
  ${H2_INTEGRATION_SOURCES}
)
target_link_libraries(h2_integration_tests PRIVATE gtest_main asm)
target_include_directories(h2_integration_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(h2_integration_tests PRIVATE LOG_LEVEL_ERROR)
target_compile_options(h2_integration_tests PRIVATE -Wno-register)
set_target_properties(h2_integration_tests PROPERTIES LINK_FLAGS "-no-pie")

gtest_discover_tests(h2_integration_tests)
