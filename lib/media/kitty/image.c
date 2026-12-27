/**
 * @file
 * @ingroup media
 */

/**
 * @weakgroup media
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define KITTY_BASE64_CHUNK_SIZE 4096
#define KITTY_RAW_CHUNK_SIZE (KITTY_BASE64_CHUNK_SIZE / 4 * 3)
#define KITTY_FRAMING_BUFFER_SIZE 128
#define MEDIA_KITTY_IMAGE_PACKET_BUFFER_SIZE                                   \
  (KITTY_BASE64_CHUNK_SIZE + KITTY_FRAMING_BUFFER_SIZE)

#include <ascii-chat/media/kitty/image.h>
#include <ascii-chat/tui/controller.h>
#include <ascii-chat/util/stdout_writer.h>
#include <stdckdint.h>
#include <stddef.h>

asciichat_error_t kitty_image_write(FILE *stream, const uint8_t *rgba,
                                    int width, int height, int pitch) {
  int pixel_row_bytes;
  size_t source_size;
  if (!stream || !rgba || width <= 0 || height <= 0 ||
      ckd_mul(&pixel_row_bytes, width, 4) || pitch < pixel_row_bytes ||
      ckd_mul(&source_size, (size_t)pitch, (size_t)height))
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Invalid Kitty image dimensions or pixels");

  // 3072 raw bytes produce the protocol maximum of 4096 base64 bytes.
  static const char alphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  const size_t row_bytes = (size_t)pixel_row_bytes;
  const size_t total = row_bytes * (size_t)height;
  size_t offset = 0;
  bool first = true;
  while (offset < total) {
    char packet[MEDIA_KITTY_IMAGE_PACKET_BUFFER_SIZE];
    size_t count = total - offset;
    if (count > KITTY_RAW_CHUNK_SIZE)
      count = KITTY_RAW_CHUNK_SIZE;
    bool more = offset + count < total;
    int prefix = first ? snprintf(packet, sizeof(packet),
                                  "\033_Ga=T,f=32,s=%d,v=%d,t=d,q=2,m=%d;",
                                  width, height, more)
                       : snprintf(packet, sizeof(packet), "\033_Gm=%d;", more);
    size_t used = (size_t)prefix;
    for (size_t i = 0; i < count; i += 3) {
      uint32_t triple = 0;
      size_t available = count - i < 3 ? count - i : 3;
      for (size_t j = 0; j < available; ++j) {
        size_t index = offset + i + j;
        triple |=
            (uint32_t)
                rgba[(index / row_bytes) * (size_t)pitch + index % row_bytes]
            << (16 - 8 * j);
      }
      packet[used++] = alphabet[(triple >> 18U) & 63U];
      packet[used++] = alphabet[(triple >> 12U) & 63U];
      packet[used++] = available > 1 ? alphabet[(triple >> 6U) & 63U] : '=';
      packet[used++] = available > 2 ? alphabet[triple & 63U] : '=';
    }
    packet[used++] = '\033';
    packet[used++] = '\\';
    ui_controller_packet_begin();
    asciichat_error_t err = stdout_writer_write(stream, packet, used);
    ui_controller_packet_end();
    if (err != ASCIICHAT_OK)
      return err;
    offset += count;
    first = false;
  }
  return ASCIICHAT_OK;
}

/** @} */
