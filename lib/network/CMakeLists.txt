# lib/network - Networking layer
# Note: Source file properties (C++ language, mdns warnings) set in root
# CMakeLists.txt

set(NETWORK_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/http/server/basic_auth.c
    ${CMAKE_CURRENT_SOURCE_DIR}/http/server/server.c
    ${CMAKE_CURRENT_SOURCE_DIR}/http/server/http2.c
    # Core network files
    ${CMAKE_CURRENT_SOURCE_DIR}/network.c
    ${CMAKE_CURRENT_SOURCE_DIR}/frame_validator.c
    ${CMAKE_CURRENT_SOURCE_DIR}/compression.c
    ${CMAKE_CURRENT_SOURCE_DIR}/crc32.c
    # packet/
    ${CMAKE_CURRENT_SOURCE_DIR}/packet/packet.c
    ${CMAKE_CURRENT_SOURCE_DIR}/packet/decoder.c
    ${CMAKE_CURRENT_SOURCE_DIR}/packet/parsing.c
    ${CMAKE_CURRENT_SOURCE_DIR}/packet/queue.c
    ${CMAKE_CURRENT_SOURCE_DIR}/http/client/client.c
    ${CMAKE_CURRENT_SOURCE_DIR}/dns.c
    ${CMAKE_CURRENT_SOURCE_DIR}/tailscale.c
    ${CMAKE_CURRENT_SOURCE_DIR}/update_checker.c
    ${CMAKE_CURRENT_SOURCE_DIR}/errors.c
    ${CMAKE_CURRENT_SOURCE_DIR}/parallel_connect.c
    ${CMAKE_CURRENT_SOURCE_DIR}/connection_endpoint.c
    # rate_limit/
    ${CMAKE_CURRENT_SOURCE_DIR}/rate_limit/rate_limit.c
    ${CMAKE_CURRENT_SOURCE_DIR}/rate_limit/memory.c
    ${CMAKE_CURRENT_SOURCE_DIR}/rate_limit/sqlite.c
    # tcp/
    ${CMAKE_CURRENT_SOURCE_DIR}/tcp/server.c
    ${CMAKE_CURRENT_SOURCE_DIR}/tcp/transport.c
    # websocket/
    ${CMAKE_CURRENT_SOURCE_DIR}/websocket/transport.c
    ${CMAKE_CURRENT_SOURCE_DIR}/websocket/server.c
    ${CMAKE_CURRENT_SOURCE_DIR}/websocket/callback_timing.c
    # webrtc/
    ${CMAKE_CURRENT_SOURCE_DIR}/webrtc/webrtc.c
    ${CMAKE_CURRENT_SOURCE_DIR}/webrtc/transport.c
    ${CMAKE_CURRENT_SOURCE_DIR}/webrtc/peer_manager.c
    ${CMAKE_CURRENT_SOURCE_DIR}/webrtc/stun.c
    ${CMAKE_CURRENT_SOURCE_DIR}/webrtc/config.c
    ${CMAKE_CURRENT_SOURCE_DIR}/webrtc/turn_credentials.c
    ${CMAKE_CURRENT_SOURCE_DIR}/webrtc/sdp.c
    ${CMAKE_CURRENT_SOURCE_DIR}/webrtc/ice.c
    ${CMAKE_CURRENT_SOURCE_DIR}/webrtc/ice_selected_pair.cpp
    # acip/
    ${CMAKE_CURRENT_SOURCE_DIR}/acip/client.c
    ${CMAKE_CURRENT_SOURCE_DIR}/acip/server.c
    ${CMAKE_CURRENT_SOURCE_DIR}/acip/settings.c
    ${CMAKE_CURRENT_SOURCE_DIR}/acip/acds_client.c
    ${CMAKE_CURRENT_SOURCE_DIR}/acip/acds_client_io.c
    ${CMAKE_CURRENT_SOURCE_DIR}/acip/acds_server.c
    ${CMAKE_CURRENT_SOURCE_DIR}/acip/send.c
    ${CMAKE_CURRENT_SOURCE_DIR}/acip/traffic.c
    ${CMAKE_CURRENT_SOURCE_DIR}/acip/prepare.c
    ${CMAKE_CURRENT_SOURCE_DIR}/acip/security.c
    ${CMAKE_CURRENT_SOURCE_DIR}/acip/security_options.c
    ${CMAKE_CURRENT_SOURCE_DIR}/acip/handlers.c
    ${CMAKE_CURRENT_SOURCE_DIR}/acip/acds_handlers.c
    # consensus/
    ${CMAKE_CURRENT_SOURCE_DIR}/consensus/handoff.c
    ${CMAKE_CURRENT_SOURCE_DIR}/consensus/topology.c
    ${CMAKE_CURRENT_SOURCE_DIR}/consensus/state.c
    ${CMAKE_CURRENT_SOURCE_DIR}/consensus/election.c
    ${CMAKE_CURRENT_SOURCE_DIR}/consensus/metrics.c
    ${CMAKE_CURRENT_SOURCE_DIR}/consensus/coordinator.c
    # mdns/
    ${CMAKE_CURRENT_SOURCE_DIR}/mdns/mdns.c
    ${CMAKE_CURRENT_SOURCE_DIR}/mdns/discovery.c)

if(NOT PLATFORM_IOS AND NOT EMSCRIPTEN)
  list(APPEND NETWORK_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/nat/upnp.c)
elseif(PLATFORM_IOS)
  list(APPEND NETWORK_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/nat/upnp_ios.c)
endif()

if(NOT EMSCRIPTEN)
  # Caller-supplied transports used by native SDK clients.
  list(
    APPEND
    NETWORK_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/browser/transport.c
    ${CMAKE_CURRENT_SOURCE_DIR}/browser/session.c
    ${CMAKE_CURRENT_SOURCE_DIR}/browser/client.c
    ${CMAKE_SOURCE_DIR}/rust/native/packet.c
    ${CMAKE_SOURCE_DIR}/rust/native/host.c)
  list(APPEND NETWORK_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/establish.c)
  list(APPEND NETWORK_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/acip/backpressure.c)
  list(APPEND NETWORK_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/quic/stream.c)
  list(APPEND NETWORK_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/http/server/http3.c)
  list(APPEND NETWORK_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/quic/datagram.c)
  list(APPEND NETWORK_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/quic/tls.c)
  list(APPEND NETWORK_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/quic/connection.c)
  list(APPEND NETWORK_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/quic/endpoint.c)
  list(APPEND NETWORK_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/quic/transport.c)
  list(APPEND NETWORK_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/quic/worker.c)
  list(APPEND NETWORK_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/quic/udp.c)
  list(
    APPEND NETWORK_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/tcp/async.c
    ${CMAKE_CURRENT_SOURCE_DIR}/connection.c
    ${CMAKE_CURRENT_SOURCE_DIR}/negotiation.c)
endif()

# Third-party code properties (mdns)
set_source_files_properties(
  ${CMAKE_SOURCE_DIR}/deps/ascii-chat-deps/mdns/mdns.c
  PROPERTIES
    COMPILE_FLAGS
    "-Wno-unused-variable -Wno-unused-parameter -Wno-unused-function -Wno-unused-but-set-variable"
    SKIP_LINTING ON
  DIRECTORY ${CMAKE_SOURCE_DIR})

set(NETWORK_SRCS ${NETWORK_SRCS} PARENT_SCOPE)
