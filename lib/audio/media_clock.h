#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool audio_media_timestamp_ns(uint64_t start_ns, uint64_t interleaved_samples,
                              uint64_t *timestamp_ns);

#ifdef __cplusplus
}
#endif
