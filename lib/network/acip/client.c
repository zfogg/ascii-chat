#include <ascii-chat/network/acip/backpressure.h>
#include <ascii-chat/otel.h>
/**
 * @file
 * @ingroup acip
 * @brief ACIP client-side protocol implementation
 *
 * Client-side packet sending and receiving for ascii-chat protocol.
 * Handles client→server communication (image frames, join/leave, streaming
 * control).
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date January 2026
 */

/**
 * @weakgroup acip
 * @{
 */

#include <ascii-chat/buffer.h>
#include <ascii-chat/common.h>
#include <ascii-chat/crypto/crypto.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/network/acip/client.h>
#include <ascii-chat/network/acip/handlers.h>
#include <ascii-chat/network/acip/send.h>
#include <ascii-chat/network/packet/packet.h>
#include <ascii-chat/util/endian.h>
#include <ascii-chat/util/overflow.h>
#include <ascii-chat/video/h265/encoder.h>
#include <ascii-chat/video/rgba/image.h>
#include <recast/defer.h>
#include <string.h>

// =============================================================================
// Client Receive (from server)
// =============================================================================

asciichat_error_t acip_client_receive_packet(acip_transport_t *transport,
                                             packet_envelope_t *out) {
  if (!transport || !out) {
    log_error("[ACIP_RECV] ❌ INVALID_PARAMS: transport=%p, output=%p",
              (void *)transport, (void *)out);
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport or packet output");
  }

  *out = (packet_envelope_t){0};
  if (!acip_transport_is_connected(transport) &&
      !acip_transport_has_pending_data(transport))
    return SET_ERRNO(ERROR_NETWORK, "Transport not connected");
  asciichat_error_t result = packet_receive_via_transport(
      transport, &out->type, &out->data, &out->len, &out->allocated_buffer);
  if (result == ASCIICHAT_OK && out->allocated_buffer)
    out->allocated_size = buffer_capacity(out->allocated_buffer);
  return result;
}

asciichat_error_t
acip_client_receive_and_dispatch(acip_transport_t *transport,
                                 const acip_client_callbacks_t *callbacks) {
  ASCII_OTEL_SCOPE(ACIP_CLIENT_RECEIVE_AND_DISPATCH);
  if (!callbacks)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing client packet callbacks");
  packet_envelope_t envelope = {0};
  asciichat_error_t result = acip_client_receive_packet(transport, &envelope);
  if (result == ASCIICHAT_OK)
    result = acip_client_dispatch_packet(
        transport, envelope.type, envelope.data, envelope.len, callbacks);
  packet_envelope_release(&envelope);
  return result;
}

asciichat_error_t
acip_client_dispatch_packet(acip_transport_t *transport, packet_type_t type,
                            const void *payload, size_t length,
                            const acip_client_callbacks_t *callbacks) {
  if (!transport || !callbacks || (!payload && length))
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid client packet dispatch input");
  return acip_handle_client_packet(transport, type, payload, length, callbacks);
}

void acip_client_session_init(acip_client_session_t *session,
                              acip_transport_t *transport,
                              const acip_client_callbacks_t *callbacks) {
  if (!session)
    return;
  *session = (acip_client_session_t){.transport = transport};
  if (callbacks)
    session->callbacks = *callbacks;
}

asciichat_error_t acip_client_session_receive(acip_client_session_t *session) {
  if (!session)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing ACIP client session");
  return acip_client_receive_and_dispatch(session->transport,
                                          &session->callbacks);
}

asciichat_error_t acip_client_session_dispatch(acip_client_session_t *session,
                                               packet_type_t type,
                                               const void *payload,
                                               size_t length) {
  if (!session)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing ACIP client session");
  return acip_client_dispatch_packet(session->transport, type, payload, length,
                                     &session->callbacks);
}

asciichat_error_t
acip_client_session_process_wire(acip_client_session_t *session,
                                 const void *wire, size_t length) {
  if (!session || !wire)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid ACIP client wire packet");
  packet_envelope_t envelope = {0};
  asciichat_error_t result = packet_parse_envelope(
      wire, length, session->transport ? session->transport->crypto_ctx : NULL,
      &envelope);
  if (result == ASCIICHAT_OK && !envelope.consumed)
    result = acip_client_session_dispatch(session, envelope.type, envelope.data,
                                          envelope.len);
  packet_envelope_release(&envelope);
  return result;
}

// =============================================================================
// Client Send (to server)
// =============================================================================

// Keep tiny HEVC uploads within the range of browser hardware decoders.
#define ACIP_HEVC_MIN_WIDTH 240
#define ACIP_HEVC_MIN_HEIGHT 180
#define ACIP_HEVC_MAX_UPSCALED_EDGE 1280

/* Fit inside the grid envelope, or preserve the samples needed for a cover
 * crop. */
static asciichat_error_t acip_downsize_upload(uint64_t target,
                                              const void *pixels,
                                              uint32_t width, uint32_t height,
                                              image_t **resized) {
  uint32_t target_width = (uint32_t)(target >> 16) & 0x7fff;
  uint32_t target_height = (uint16_t)target;
  bool cover = ((target >> 31) & 1) != 0;
  if (!target_width || !target_height)
    return ASCIICHAT_OK;
  if (!width || !height || width > IMAGE_MAX_WIDTH || height > IMAGE_MAX_HEIGHT)
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid source dimensions for video upload");
  const uint64_t height_at_target_width = (uint64_t)height * target_width;
  const uint64_t width_at_target_height = (uint64_t)width * target_height;
  bool width_limits = height_at_target_width <= width_at_target_height;
  uint32_t scaled_width = width;
  uint32_t scaled_height = height;
  if (width_limits != cover) {
    if (target_width >= width)
      return ASCIICHAT_OK;
    scaled_width = target_width;
    scaled_height = (uint32_t)((height_at_target_width + width - 1) / width);
  } else {
    if (target_height >= height)
      return ASCIICHAT_OK;
    scaled_height = target_height;
    scaled_width = (uint32_t)((width_at_target_height + height - 1) / height);
  }
  const image_t source = {
      .w = (int)width, .h = (int)height, .pixels = (rgb_pixel_t *)pixels};
  *resized = image_new(scaled_width, scaled_height);
  if (!*resized)
    return SET_ERRNO(ERROR_MEMORY, "Could not allocate resized video upload");
  image_resize_interpolation(&source, *resized);
  return ASCIICHAT_OK;
}

static bool acip_upload_paused(uint64_t target) {
  return (target >> 32) && !(target & UINT64_C(0x7fffffff));
}

static asciichat_error_t acip_send_raw_upload(acip_transport_t *transport,
                                              const void *pixels,
                                              uint32_t width, uint32_t height,
                                              uint32_t pixel_format,
                                              uint64_t target) {
  if (target != atomic_load_u64(&transport->video_upload_target))
    return ASCIICHAT_OK;
  if (!width || !height || width > MAX_RAW_VIDEO_WIDTH ||
      height > MAX_RAW_VIDEO_HEIGHT)
    return SET_ERRNO(ERROR_NETWORK_SIZE, "Raw video exceeds 2048x1080: %ux%u",
                     width, height);
  if (pixel_format < PIXEL_FORMAT_RGB || pixel_format > PIXEL_FORMAT_BGRA)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid raw video pixel format");
  const size_t bytes_per_pixel =
      pixel_format == PIXEL_FORMAT_RGBA || pixel_format == PIXEL_FORMAT_BGRA
          ? 4
          : 3;
  const image_frame_packet_t header = {
      .width = HOST_TO_NET_U32(width),
      .height = HOST_TO_NET_U32(height),
      .pixel_format = HOST_TO_NET_U32(pixel_format),
      .timestamp = HOST_TO_NET_U32((uint32_t)(target >> 32)),
  };
  socket_buffer_t slices[] = {
      {&header, sizeof(header)},
      {pixels, (size_t)width * height * bytes_per_pixel}};
  return packet_send_via_transportv(transport, PACKET_TYPE_IMAGE_FRAME, slices,
                                    2, 0);
}

asciichat_error_t acip_send_image_frame(acip_transport_t *transport,
                                        const void *pixel_data, uint32_t width,
                                        uint32_t height,
                                        uint32_t pixel_format) {
  ASCII_OTEL_SCOPE(ACIP_SEND_IMAGE_FRAME);
  log_dev(
      "★ ACIP_SEND_IMAGE_FRAME: Called with %ux%u, transport=%p, pixel_data=%p",
      width, height, (void *)transport, pixel_data);

  if (!transport || !pixel_data) {
    log_dev("★ ACIP_SEND_IMAGE_FRAME: Invalid params");
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport or pixel_data");
  }

  uint64_t target = atomic_load_u64(&transport->video_upload_target);
  if (acip_upload_paused(target))
    return ASCIICHAT_OK;
  image_t *resized = NULL;
  defer(image_destroy(resized));
  if (target >> 32) {
    if (pixel_format != PIXEL_FORMAT_RGB)
      return SET_ERRNO(ERROR_INVALID_PARAM,
                       "Targeted video uploads require RGB24 pixels");
    asciichat_error_t result =
        acip_downsize_upload(target, pixel_data, width, height, &resized);
    if (result != ASCIICHAT_OK)
      return result;
  }

  return resized
             ? acip_send_raw_upload(transport, resized->pixels,
                                    (uint32_t)resized->w, (uint32_t)resized->h,
                                    pixel_format, target)
             : acip_send_raw_upload(transport, pixel_data, width, height,
                                    pixel_format, target);
}

/**
 * @brief Send H.265-encoded video frame to server
 *
 * Encodes frame using H.265 codec and sends as PACKET_TYPE_IMAGE_FRAME_H265.
 * Packet format: [flags:u8][width:u16][height:u16][h265_encoded_data...]
 *
 * @param transport ACIP transport
 * @param encoder H.265 encoder instance
 * @param pixel_data RGB pixel data from capture
 * @param width Frame width in pixels
 * @param height Frame height in pixels
 * @return Error code
 */
asciichat_error_t acip_send_image_frame_h265(acip_transport_t *transport,
                                             h265_encoder_t *encoder,
                                             const void *pixel_data,
                                             uint32_t width, uint32_t height) {
  ASCII_OTEL_SCOPE(ACIP_SEND_IMAGE_FRAME_H265);
  buffer_workspace_t workspace = {0};
  defer(buffer_workspace_destroy(&workspace));
  bool encoding_failed;
  return acip_send_image_frame_encoded(transport, encoder, VIDEO_CODEC_H265,
                                       pixel_data, width, height, &workspace,
                                       &encoding_failed);
}

static asciichat_error_t acip_prepare_encoded_image(const image_t *source,
                                                    video_codec_t codec,
                                                    image_t **resized) {
  const size_t source_width = (size_t)source->w;
  const size_t source_height = (size_t)source->h;
  size_t width = source_width, height = source_height;
  bool pad = false;
  if (codec == VIDEO_CODEC_H265 &&
      (width < ACIP_HEVC_MIN_WIDTH || height < ACIP_HEVC_MIN_HEIGHT)) {
    if (width * ACIP_HEVC_MIN_HEIGHT < height * ACIP_HEVC_MIN_WIDTH) {
      height = (height * ACIP_HEVC_MIN_WIDTH + width - 1) / width;
      width = ACIP_HEVC_MIN_WIDTH;
      if (height > ACIP_HEVC_MAX_UPSCALED_EDGE) {
        height = ACIP_HEVC_MAX_UPSCALED_EDGE;
        pad = true;
      }
    } else {
      width = (width * ACIP_HEVC_MIN_HEIGHT + height - 1) / height;
      height = ACIP_HEVC_MIN_HEIGHT;
      if (width > ACIP_HEVC_MAX_UPSCALED_EDGE) {
        width = ACIP_HEVC_MAX_UPSCALED_EDGE;
        pad = true;
      }
    }
  }
  width = (width + 1) & ~(size_t)1;
  height = (height + 1) & ~(size_t)1;
  if (width == source_width && height == source_height)
    return ASCIICHAT_OK;
  if (width > UINT16_MAX || height > UINT16_MAX)
    return SET_ERRNO(
        ERROR_INVALID_PARAM,
        "Even video dimensions exceed the encoded frame header limits");

  image_t *canvas = image_new(width, height);
  if (!canvas)
    return GET_ERRNO();
  if (!pad) {
    image_resize(source, canvas);
  } else {
    // Fit the content proportionally inside the even, bounded canvas.
    size_t content_width = width, content_height = height;
    if (width * source_height < height * source_width)
      content_height =
          (width * source_height + source_width - 1) / source_width;
    else
      content_width =
          (height * source_width + source_height - 1) / source_height;
    image_t *content = image_new(content_width, content_height);
    if (!content) {
      image_destroy(canvas);
      return GET_ERRNO();
    }
    defer(image_destroy(content));
    image_resize(source, content);
    image_clear(canvas);
    const size_t left = (width - content_width) / 2;
    const size_t top = (height - content_height) / 2;
    for (size_t y = 0; y < content_height; ++y)
      memcpy(canvas->pixels + (top + y) * width + left,
             content->pixels + y * content_width,
             content_width * sizeof(rgb_pixel_t));
  }
  *resized = canvas;
  return ASCIICHAT_OK;
}

asciichat_error_t acip_send_image_frame_encoded(
    acip_transport_t *transport, h265_encoder_t *encoder, video_codec_t codec,
    const void *pixels, uint32_t width, uint32_t height,
    buffer_workspace_t *workspace, bool *encoding_failed) {
  if (!encoding_failed)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Missing encoding status");
  *encoding_failed = false;
  if (!transport || !encoder || !pixels || !workspace || !width || !height ||
      width > UINT16_MAX || height > UINT16_MAX ||
      (codec != VIDEO_CODEC_H264 && codec != VIDEO_CODEC_H265))
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid compressed video send");
  uint64_t target = atomic_load_u64(&transport->video_upload_target);
  uint32_t generation = (uint32_t)(target >> 32);
  if (acip_upload_paused(target))
    return ASCIICHAT_OK;
  image_t *upload = NULL;
  defer(image_destroy(upload));
  asciichat_error_t result =
      acip_downsize_upload(target, pixels, width, height, &upload);
  if (result != ASCIICHAT_OK)
    return result;
  if (upload) {
    width = (uint32_t)upload->w;
    height = (uint32_t)upload->h;
    pixels = upload->pixels;
  }
  const image_t source = {
      .w = (int)width, .h = (int)height, .pixels = (rgb_pixel_t *)pixels};
  image_t *resized = NULL;
  defer(image_destroy(resized));
  if (generation &&
      (width < 2 || height < 2 ||
       (codec == VIDEO_CODEC_H265 &&
        (width < ACIP_HEVC_MIN_WIDTH || height < ACIP_HEVC_MIN_HEIGHT))))
    return acip_send_raw_upload(transport, pixels, width, height,
                                PIXEL_FORMAT_RGB, target);
  if (generation && (width % 2 || height % 2)) {
    // 4:2:0 alignment must stay within the server's sampling dimensions.
    resized = image_new(width & ~1u, height & ~1u);
    if (!resized)
      return SET_ERRNO(ERROR_MEMORY,
                       "Could not allocate an aligned video upload");
    image_resize_interpolation(&source, resized);
  } else if (!generation) {
    result = acip_prepare_encoded_image(&source, codec, &resized);
  }
  if (result != ASCIICHAT_OK)
    return result;
  if (resized) {
    width = (uint32_t)resized->w;
    height = (uint32_t)resized->h;
    pixels = resized->pixels;
  }
  size_t capacity;
  if (checked_size_mul3(width, height, 3, &capacity) != ASCIICHAT_OK ||
      checked_size_add(capacity, 5 + 65536, &capacity) != ASCIICHAT_OK)
    return SET_ERRNO(ERROR_NETWORK_SIZE,
                     "Compressed video workspace exceeds limits");
  result = buffer_workspace_reserve(workspace, NULL, capacity);
  if (result != ASCIICHAT_OK)
    return result;
  const packet_type_t type = codec == VIDEO_CODEC_H264
                                 ? PACKET_TYPE_IMAGE_FRAME_H264
                                 : PACKET_TYPE_IMAGE_FRAME_H265;
  bool new_generation =
      generation !=
      atomic_load_u64(&transport->video_upload_encoded_generation);
  if (new_generation)
    h265_encoder_request_keyframe(encoder);
#ifndef __EMSCRIPTEN__
  if (acip_outbound_needs_keyframe(transport, type, 0))
    h265_encoder_request_keyframe(encoder);
#endif
  size_t size = capacity;
  result = h265_encode(encoder, (uint16_t)width, (uint16_t)height, pixels,
                       workspace->data, &size);
  *encoding_failed = result != ASCIICHAT_OK;
  if (result != ASCIICHAT_OK || !size)
    return result;
  if (target != atomic_load_u64(&transport->video_upload_target))
    return ASCIICHAT_OK;
  if (!generation)
    return packet_send_via_transport(transport, type, workspace->data, size, 0);
  uint8_t *encoded = workspace->data;
  if (new_generation && !(encoded[0] & H265_ENCODER_FLAG_KEYFRAME))
    return ASCIICHAT_OK;
  encoded[0] |= VIDEO_UPLOAD_GENERATION_FLAG;
  uint32_t generation_net = HOST_TO_NET_U32(generation);
  socket_buffer_t slices[] = {{workspace->data, size},
                              {&generation_net, sizeof(generation_net)}};
  result = packet_send_via_transportv(transport, type, slices, 2, 0);
  if (result == ASCIICHAT_OK)
    atomic_store_u64(&transport->video_upload_encoded_generation, generation);
  return result;
}

asciichat_error_t acip_send_stream_start(acip_transport_t *transport,
                                         uint8_t stream_types) {
  ASCII_OTEL_SCOPE(ACIP_SEND_STREAM_START);
  if (!transport) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport");
  }

  // Server expects uint32_t (4 bytes), not uint8_t
  uint32_t stream_types_net = HOST_TO_NET_U32((uint32_t)stream_types);
  return packet_send_via_transport(transport, PACKET_TYPE_STREAM_START,
                                   &stream_types_net, sizeof(stream_types_net),
                                   0);
}

asciichat_error_t acip_send_stream_stop(acip_transport_t *transport,
                                        uint8_t stream_types) {
  ASCII_OTEL_SCOPE(ACIP_SEND_STREAM_STOP);
  if (!transport) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport");
  }

  // Server expects uint32_t (4 bytes), not uint8_t
  uint32_t stream_types_net = HOST_TO_NET_U32((uint32_t)stream_types);
  return packet_send_via_transport(transport, PACKET_TYPE_STREAM_STOP,
                                   &stream_types_net, sizeof(stream_types_net),
                                   0);
}

asciichat_error_t acip_send_capabilities(acip_transport_t *transport,
                                         const void *cap_data, size_t cap_len) {
  if (!transport || !cap_data) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport or cap_data");
  }

  return packet_send_via_transport(transport, PACKET_TYPE_CLIENT_CAPABILITIES,
                                   cap_data, cap_len, 0);
}

asciichat_error_t
acip_send_protocol_version(acip_transport_t *transport,
                           const protocol_version_packet_t *version) {
  if (!transport || !version) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid transport or version");
  }

  return packet_send_via_transport(transport, PACKET_TYPE_PROTOCOL_VERSION,
                                   version, sizeof(*version), 0);
}

/** @} */
