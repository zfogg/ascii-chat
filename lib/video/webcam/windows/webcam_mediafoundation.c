/**
 * @file video/webcam/windows/webcam_mediafoundation.c
 * @ingroup webcam
 * @brief 📷 Windows Media Foundation webcam capture with hardware acceleration
 * support
 */

#ifdef _WIN32

#define COBJMACROS

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define VIDEO_WEBCAM_WINDOWS_WEBCAM_MEDIAFOUNDATION_DEVICE_NAME_BUFFER_SIZE 32

#include <ascii-chat/common.h>
#include <ascii-chat/debug/named.h>
#include <ascii-chat/log/io.h>
#include <ascii-chat/util/overflow.h>
#include <ascii-chat/util/time.h>
#include <ascii-chat/video/webcam/frame_clock.h>
#include <ascii-chat/video/webcam/webcam.h>
#include <libplatform/system.h>
#include <libswscale/swscale.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>

/* MinGW's Windows SDK headers do not expose this Media Foundation GUID even
 * though the runtime supports the attribute. Keep the GUID local to this
 * translation unit instead of requiring a newer MinGW header package. */
#if defined(__GNUC__) && !defined(_MSC_VER)
static const GUID asciichat_mf_sample_extension_device_timestamp = {
    0x8f3e35e7,
    0x2dcd,
    0x4887,
    {0x86, 0x22, 0x2a, 0x58, 0xba, 0xa6, 0x52, 0xb0}};
#define MFSampleExtension_DeviceTimestamp                                      \
  asciichat_mf_sample_extension_device_timestamp
#endif

// Windows Media Foundation webcam implementation
// Note: MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING and
//       MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING are defined in mfreadwrite.h

struct webcam_context_t {
  IMFMediaSource *device;
  IMFSourceReader *reader;
  int width;
  int height;
  double fps;
  BOOL mf_initialized;
  BOOL com_initialized;
  image_t *cached_frame; // Reusable frame buffer (allocated once, reused for
                         // each read)
  webcam_frame_clock_t clock;
  struct SwsContext *rgb_converter;
  int stride;
  LONGLONG last_sample_timestamp;
  unsigned short device_index;
  uint64_t last_frame_log_ns;
  uint64_t last_copy_log_ns;
  uint64_t last_backlog_log_ns;
};

static HRESULT enumerate_devices_and_print(void) {
  IMFAttributes *attr = NULL;
  IMFActivate **devices = NULL;
  UINT32 count = 0;
  HRESULT hr;

  // Create attribute store for device enumeration
  hr = MFCreateAttributes(&attr, 1);
  if (FAILED(hr)) {
    return SET_ERRNO_SYS(ERROR_WEBCAM, "Failed to create MF attributes: 0x%08x",
                         hr);
  }

  // Set the device type to video capture
  hr = IMFAttributes_SetGUID(attr, &MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
                             &MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
  if (FAILED(hr)) {
    SET_ERRNO_SYS(ERROR_WEBCAM, "Failed to set MF device type: 0x%08x", hr);
    goto cleanup;
  }

  // Enumerate video capture devices
  hr = MFEnumDeviceSources(attr, &devices, &count);
  if (FAILED(hr)) {
    SET_ERRNO_SYS(ERROR_WEBCAM, "Failed to enumerate MF devices: 0x%08x", hr);
    goto cleanup;
  }

  log_info("Found %d video capture device(s):", count);
  for (UINT32 i = 0; i < count; i++) {
    LPWSTR friendlyName = NULL;
    UINT32 nameLength = 0;

    hr = IMFActivate_GetAllocatedString(devices[i],
                                        &MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME,
                                        &friendlyName, &nameLength);
    if (SUCCEEDED(hr) && friendlyName) {
      // Convert wide string to multibyte for logging
      int len = WideCharToMultiByte(CP_UTF8, 0, friendlyName, -1, NULL, 0, NULL,
                                    NULL);
      if (len > 0) {
        char *mbName = SAFE_MALLOC((size_t)len, void *);
        if (mbName && WideCharToMultiByte(CP_UTF8, 0, friendlyName, -1, mbName,
                                          len, NULL, NULL) > 0) {
          log_info("  Device %d: %s", i, mbName);
        }
        SAFE_FREE(mbName);
      }
      CoTaskMemFree(friendlyName);
    } else {
      log_info("  Device %d: <Unknown Name>", i);
    }
  }

cleanup:
  if (devices) {
    for (UINT32 i = 0; i < count; i++) {
      if (devices[i]) {
        IMFActivate_Release(devices[i]);
      }
    }
    CoTaskMemFree((void *)devices);
  }
  if (attr) {
    IMFAttributes_Release(attr);
  }

  return hr;
}

asciichat_error_t webcam_init_context(webcam_context_t **ctx,
                                      unsigned short int device_index) {
  log_info("Opening Windows webcam with Media Foundation, device index %d",
           device_index);

  webcam_context_t *cam;
  cam = SAFE_MALLOC(sizeof(webcam_context_t), webcam_context_t *);

  // Initialize all fields
  cam->device = NULL;
  cam->device_index = device_index;
  cam->reader = NULL;
  cam->width = 0;
  cam->height = 0;
  cam->mf_initialized = FALSE;
  cam->com_initialized = FALSE;
  cam->cached_frame = NULL;
  cam->rgb_converter = NULL;
  cam->stride = 0;
  cam->last_sample_timestamp = -1;
  cam->last_frame_log_ns = 0;
  cam->last_copy_log_ns = 0;
  cam->last_backlog_log_ns = 0;
  cam->clock = (webcam_frame_clock_t){0};

  HRESULT hr;
  IMFAttributes *attr = NULL;
  IMFActivate **devices = NULL;
  UINT32 count = 0;
  int result = -1;

  // Capture Windows Media Foundation's initialization output
  LOG_IO("mf", {
    // Initialize COM
    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (SUCCEEDED(hr)) {
      cam->com_initialized = TRUE;
    } else if (hr != RPC_E_CHANGED_MODE) {
      SET_ERRNO_SYS(ERROR_WEBCAM, "Failed to initialize COM: 0x%08x", hr);
      // Note: We can't use goto from within LOG_IO block, so we'll set hr to
      // FAILED
      hr = E_FAIL;
    }

    // Initialize Media Foundation
    if (SUCCEEDED(hr)) {
      hr = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
      if (FAILED(hr)) {
        SET_ERRNO_SYS(ERROR_WEBCAM,
                      "Failed to startup Media Foundation: 0x%08x", hr);
      } else {
        cam->mf_initialized = TRUE;
      }
    }
  });

  if (FAILED(hr)) {
    goto error;
  }

  // Enumerate and print all devices
  enumerate_devices_and_print();

  // Create attribute store for device enumeration
  hr = MFCreateAttributes(&attr, 1);
  if (FAILED(hr)) {
    SET_ERRNO_SYS(ERROR_WEBCAM, "Failed to create MF attributes: 0x%08x", hr);
    goto error;
  }

  hr = IMFAttributes_SetGUID(attr, &MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
                             &MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
  if (FAILED(hr)) {
    SET_ERRNO_SYS(ERROR_WEBCAM, "Failed to set MF device type: 0x%08x", hr);
    goto error;
  }

  // Enumerate devices
  hr = MFEnumDeviceSources(attr, &devices, &count);
  if (FAILED(hr)) {
    SET_ERRNO_SYS(ERROR_WEBCAM, "Failed to enumerate MF devices: 0x%08x", hr);
    goto error;
  }

  if (count == 0) {
    SET_ERRNO(ERROR_WEBCAM, "No video capture devices found");
    hr = E_FAIL;
    goto error;
  }

  if (device_index >= count) {
    result = SET_ERRNO(ERROR_WEBCAM, "Device index %d out of range (0-%d)",
                       device_index, count - 1);
    hr = E_FAIL;
    goto error;
  }

  // Create media source for the specified device
  hr = IMFActivate_ActivateObject(devices[device_index], &IID_IMFMediaSource,
                                  (void **)&cam->device);
  log_info("IMFActivate_ActivateObject returned: 0x%08x", hr);

  if (FAILED(hr)) {
    log_error("CRITICAL: Failed to activate MF device: 0x%08x", hr);
    log_error("  0x80070005 = E_ACCESSDENIED (device in use)");
    log_error("  0xc00d3704 = Device already in use");
    log_error("  0xc00d3e85 = MF_E_VIDEO_RECORDING_DEVICE_INVALIDATED");
    result = SET_ERRNO(ERROR_WEBCAM_IN_USE,
                       "Media Foundation device %d is in use (HRESULT: 0x%08x)",
                       device_index, hr);
    goto error;
  }

  // The basic converter handles progressive camera YUV -> RGB without the
  // advanced processor's frame-rate conversion and temporal buffering.
  IMFAttributes *readerAttrs = NULL;
  hr = MFCreateAttributes(&readerAttrs, 1);
  if (FAILED(hr)) {
    log_error("Failed to create reader attributes: 0x%08x", hr);
    result = SET_ERRNO(
        ERROR_WEBCAM,
        "Failed to create reader attributes for device %d (HRESULT: 0x%08x)",
        device_index, hr);
    goto error;
  }

  hr = IMFAttributes_SetUINT32(readerAttrs,
                               &MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
  if (FAILED(hr)) {
    log_warn("Failed to set video processing attribute: 0x%08x", hr);
  }

  hr = IMFAttributes_SetUINT32(readerAttrs, &MF_LOW_LATENCY, TRUE);
  if (FAILED(hr))
    log_debug("Webcam source reader does not accept low-latency mode: 0x%08x",
              hr);

  hr = MFCreateSourceReaderFromMediaSource(cam->device, readerAttrs,
                                           &cam->reader);
  log_info(
      "MFCreateSourceReaderFromMediaSource returned: 0x%08x, readerAttrs=%p",
      hr, (void *)readerAttrs);

  if (readerAttrs) {
    IMFAttributes_Release(readerAttrs);
  }

  if (FAILED(hr)) {
    log_error("CRITICAL: Failed to create MF source reader: 0x%08x", hr);
    result = SET_ERRNO(ERROR_WEBCAM_IN_USE,
                       "Failed to create Media Foundation source reader for "
                       "device %d (HRESULT: 0x%08x)",
                       device_index, hr);
    goto error;
  }

  // IMPORTANT: Select the video stream first before configuring
  hr = IMFSourceReader_SetStreamSelection(
      cam->reader, (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
  log_info("SetStreamSelection (deselect all) returned: 0x%08x", hr);
  if (FAILED(hr)) {
    log_warn("Failed to deselect all streams: 0x%08x", hr);
  }

  hr = IMFSourceReader_SetStreamSelection(
      cam->reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);
  log_info("SetStreamSelection (select video) returned: 0x%08x", hr);
  if (FAILED(hr)) {
    log_error("Failed to select video stream: 0x%08x", hr);
    result = SET_ERRNO(
        ERROR_WEBCAM,
        "Failed to select video stream for device %d (HRESULT: 0x%08x)",
        device_index, hr);
    goto error;
  }

  // Prefer camera modes within the ASCII capture pixel budget, then their
  // highest advertised rate and the size closest to 640x480.
  IMFMediaType *bestType = NULL;
  UINT32 bestNumerator = 0, bestDenominator = 1;
  UINT64 bestDistance = UINT64_MAX;
  UINT64 bestSize = ((UINT64)640 << 32) | 480;
  for (DWORD index = 0;; index++) {
    IMFMediaType *nativeType = NULL;
    hr = IMFSourceReader_GetNativeMediaType(
        cam->reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, index,
        &nativeType);
    if (hr == MF_E_NO_MORE_TYPES)
      break;
    if (FAILED(hr)) {
      log_warn("Could not enumerate webcam format %lu: 0x%08x",
               (unsigned long)index, hr);
      break;
    }
    UINT64 nativeSize = 0, nativeRate = 0;
    if (SUCCEEDED(IMFMediaType_GetUINT64(nativeType, &MF_MT_FRAME_SIZE,
                                         &nativeSize)) &&
        SUCCEEDED(IMFMediaType_GetUINT64(nativeType, &MF_MT_FRAME_RATE,
                                         &nativeRate))) {
      UINT32 numerator = (UINT32)(nativeRate >> 32),
             denominator = (UINT32)nativeRate;
      UINT64 width = nativeSize >> 32, height = (UINT32)nativeSize;
      UINT64 pixels = width * height;
      UINT64 distance =
          pixels > 640 * 480 ? pixels - 640 * 480 : 640 * 480 - pixels;
      if (numerator && denominator) {
        log_dev("Webcam supported mode: %llux%llu at %.3f FPS",
                (unsigned long long)width, (unsigned long long)height,
                (double)numerator / denominator);
        UINT64 candidate = (UINT64)numerator * bestDenominator;
        UINT64 best = (UINT64)bestNumerator * denominator;
        bool within_budget = pixels <= 640 * 480;
        bool best_within_budget =
            (bestSize >> 32) * (UINT32)bestSize <= 640 * 480;
        if (!bestType || (within_budget && !best_within_budget) ||
            (within_budget == best_within_budget &&
             (candidate > best ||
              (candidate == best && distance < bestDistance)))) {
          if (bestType)
            IMFMediaType_Release(bestType);
          bestType = nativeType;
          nativeType = NULL;
          bestNumerator = numerator;
          bestDenominator = denominator;
          bestDistance = distance;
          bestSize = nativeSize;
        }
      }
    }
    if (nativeType)
      IMFMediaType_Release(nativeType);
  }
  if (bestType) {
    GUID subtype = {0};
    IMFMediaType_GetGUID(bestType, &MF_MT_SUBTYPE, &subtype);
    log_info("Selected webcam native subtype: 0x%08lx",
             (unsigned long)subtype.Data1);
    hr = IMFSourceReader_SetCurrentMediaType(
        cam->reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL,
        bestType);
    IMFMediaType_Release(bestType);
    if (FAILED(hr)) {
      log_warn("Could not select fastest webcam mode: 0x%08x", hr);
      bestNumerator = 0;
    } else {
      log_info("Requested webcam media mode: %.3f advertised FPS",
               (double)bestNumerator / bestDenominator);
    }
  }

  // Preserve native geometry so color conversion does not require a scaler.
  IMFMediaType *rgbType = NULL;
  hr = MFCreateMediaType(&rgbType);
  if (SUCCEEDED(hr)) {
    IMFMediaType_SetGUID(rgbType, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
    IMFMediaType_SetGUID(rgbType, &MF_MT_SUBTYPE, &MFVideoFormat_RGB32);
    if (bestNumerator) {
      IMFMediaType_SetUINT64(rgbType, &MF_MT_FRAME_RATE,
                             ((UINT64)bestNumerator << 32) | bestDenominator);
    }

    UINT64 frameSize = bestSize;
    hr = IMFMediaType_SetUINT64(rgbType, &MF_MT_FRAME_SIZE, frameSize);
    if (FAILED(hr)) {
      log_warn("Could not set native frame size: 0x%08x", hr);
    }

    // Use partial type - let MF fill in other details
    hr = IMFSourceReader_SetCurrentMediaType(
        cam->reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL, rgbType);
    IMFMediaType_Release(rgbType);

    if (SUCCEEDED(hr)) {
      log_info("Requested RGB32 output at native capture dimensions");
    } else {
      log_warn("Could not configure RGB32 webcam output: 0x%08x", hr);
      result = SET_ERRNO(ERROR_WEBCAM,
                         "Could not configure RGB32 webcam output: 0x%08x", hr);
      goto error;
    }
  }

  // Get actual media type and dimensions
  IMFMediaType *currentType = NULL;
  hr = IMFSourceReader_GetCurrentMediaType(
      cam->reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &currentType);
  if (SUCCEEDED(hr)) {
    UINT64 frameSize = 0;
    hr = IMFMediaType_GetUINT64(currentType, &MF_MT_FRAME_SIZE, &frameSize);
    if (SUCCEEDED(hr)) {
      cam->width = (int)(frameSize >> 32);
      cam->height = (int)(frameSize & 0xFFFFFFFF);
      UINT32 stride = 0;
      if (SUCCEEDED(IMFMediaType_GetUINT32(currentType, &MF_MT_DEFAULT_STRIDE,
                                           &stride)))
        cam->stride = (int)stride;
      else
        cam->stride = cam->width * 4;
      log_info("Media Foundation webcam opened: %dx%d stride=%d", cam->width,
               cam->height, cam->stride);
      UINT64 actualRate = 0;
      if (SUCCEEDED(IMFMediaType_GetUINT64(currentType, &MF_MT_FRAME_RATE,
                                           &actualRate)) &&
          (UINT32)actualRate) {
        cam->fps = (double)(actualRate >> 32) / (UINT32)actualRate;
        log_info("Webcam OS media type accepted: %.3f advertised FPS (delivery "
                 "measured during capture)",
                 cam->fps);
      }
    } else {
      // Default resolution if we can't get the actual size
      cam->width = 640;
      cam->height = 480;
      log_warn("Could not get frame size, using default 640x480");
    }
    IMFMediaType_Release(currentType);
  } else {
    cam->width = 640;
    cam->height = 480;
    log_warn("Could not get media type, using default 640x480");
  }

  if (!cam->stride)
    cam->stride = cam->width * 4;

  DWORD streamIndex, flags;
  LONGLONG timestamp;
  IMFSample *sample = NULL;

  hr = IMFSourceReader_ReadSample(cam->reader,
                                  (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM,
                                  0, // Regular synchronous read
                                  &streamIndex, &flags, &timestamp, &sample);

  if (FAILED(hr)) {
    log_error(
        "CRITICAL: Failed to read test frame during initialization: 0x%08x",
        hr);
    result =
        SET_ERRNO(ERROR_WEBCAM_IN_USE,
                  "Failed to read test frame from device %d (HRESULT: 0x%08x)",
                  device_index, hr);
    goto error;
  }

  // Clean up the test sample if we got one
  if (sample) {
    webcam_frame_clock_age(&cam->clock, timestamp, time_get_ns());
    IMFSample_Release(sample);
  }

  // Cleanup enumeration resources on success
  if (devices) {
    for (UINT32 i = 0; i < count; i++) {
      if (devices[i]) {
        IMFActivate_Release(devices[i]);
      }
    }
    CoTaskMemFree((void *)devices);
    devices = NULL;
  }
  if (attr) {
    IMFAttributes_Release(attr);
    attr = NULL;
  }

  *ctx = cam;

  /* Register webcam context with named registry */
  char device_name
      [VIDEO_WEBCAM_WINDOWS_WEBCAM_MEDIAFOUNDATION_DEVICE_NAME_BUFFER_SIZE];
  snprintf(device_name, sizeof(device_name), "device:%u", device_index);
  NAMED_REGISTER(cam, device_name, "webcam", "0x%tx", NULL);

  return ASCIICHAT_OK;

error:
  // Only cleanup devices and attr if they haven't been cleaned up yet
  if (devices) {
    for (UINT32 i = 0; i < count; i++) {
      if (devices[i]) {
        IMFActivate_Release(devices[i]);
      }
    }
    CoTaskMemFree((void *)devices);
  }
  if (attr) {
    IMFAttributes_Release(attr);
  }
  if (cam->reader) {
    IMFSourceReader_Release(cam->reader);
  }
  if (cam->device) {
    IMFMediaSource_Release(cam->device);
  }
  if (cam->mf_initialized) {
    MFShutdown();
  }
  if (cam->com_initialized) {
    CoUninitialize();
  }
  if (cam) {
    SAFE_FREE(cam);
  }
  return result;
}

void webcam_flush_context(webcam_context_t *ctx) {
  if (ctx && ctx->reader) {
    // Flush to cancel any pending ReadSample operations
    // This interrupts blocking synchronous reads in other threads
    HRESULT hr =
        IMFSourceReader_Flush(ctx->reader, (DWORD)MF_SOURCE_READER_ALL_STREAMS);
    if (FAILED(hr)) {
      log_warn("IMFSourceReader_Flush failed: 0x%08lx", hr);
    } else {
      log_debug("Flushed webcam source reader");
    }
  }
}

void webcam_cleanup_context(webcam_context_t *ctx) {
  if (ctx) {
    NAMED_UNREGISTER(ctx);

    if (ctx->reader) {
      // Flush before release to ensure no pending operations
      webcam_flush_context(ctx);
      IMFSourceReader_Release(ctx->reader);
      ctx->reader = NULL;
    }
    if (ctx->device) {
      IMFMediaSource_Release(ctx->device);
      ctx->device = NULL;
    }
    if (ctx->mf_initialized) {
      MFShutdown();
      ctx->mf_initialized = FALSE;
    }
    if (ctx->com_initialized) {
      CoUninitialize();
      ctx->com_initialized = FALSE;
    }
    // Free cached frame if it was allocated
    sws_freeContext(ctx->rgb_converter);
    ctx->rgb_converter = NULL;
    if (ctx->cached_frame) {
      image_destroy(ctx->cached_frame);
      ctx->cached_frame = NULL;
    }
    SAFE_FREE(ctx);
    log_debug("Windows Media Foundation webcam closed");
  }
}

image_t *webcam_read_context(webcam_context_t *ctx) {
  if (!ctx || !ctx->reader) {
    return NULL;
  }

  HRESULT hr;
  IMFSample *sample = NULL;
  DWORD streamIndex, flags;
  LONGLONG timestamp;
  uint64_t request_ns = time_get_ns();
  unsigned discarded = 0;

  // Timing diagnostic: measure ReadSample duration
  LARGE_INTEGER freq, start, end;
  QueryPerformanceFrequency(&freq);
read_latest:
  sample = NULL;
  QueryPerformanceCounter(&start);

  // Read a sample from the source reader
  // Use 0 for synchronous blocking read (DRAIN flag was wrong - that's for EOF)
  hr = IMFSourceReader_ReadSample(ctx->reader,
                                  (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM,
                                  0, // Regular synchronous read
                                  &streamIndex, &flags, &timestamp, &sample);

  QueryPerformanceCounter(&end);
  double elapsed_ms = ((double)(end.QuadPart - start.QuadPart)) * 1000.0 /
                      (double)freq.QuadPart;

  log_debug_every(
      5 * US_PER_SEC_INT,
      "ReadSample took %.2f ms (hr=0x%08x, flags=0x%08x, sample=%p)",
      elapsed_ms, hr, flags, sample);

  // Check for stream tick or other non-data flags
  if (SUCCEEDED(hr) && (flags & MF_SOURCE_READERF_STREAMTICK)) {
    log_info("Received stream tick, no sample yet");
    return NULL;
  }

  if (SUCCEEDED(hr) && (flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
    log_warn("End of stream reached");
    return NULL;
  }

  if (FAILED(hr)) {
    log_error("CRITICAL: Failed to read MF sample on FIRST attempt: 0x%08x",
              hr);
    log_error("  0x80070005 = E_ACCESSDENIED (device in use)");
    log_error("  0xc00d3704 = Device already in use");
    log_error("  0xc00d3e85 = MF_E_VIDEO_RECORDING_DEVICE_INVALIDATED");
    log_error("  0x80004005 = E_FAIL (generic failure)");
    log_error("  0xc00d36b2 = MF_E_INVALIDREQUEST");
    log_error("  0xc00d36c4 = MF_E_HW_MFT_FAILED_START_STREAMING");

    // Return NULL - device is likely in use
    return NULL;
  }

  if (!sample) {
    static int null_count = 0;
    null_count++;
    if (null_count <= 10) {
      // This is normal when using DRAIN flag - it means no sample ready yet
      if (null_count == 1) {
        log_info("No sample available yet (this is normal during startup)");
      }
    } else if (null_count > 50) {
      // Too many consecutive NULL samples - likely exclusive access issue
      log_error("Too many consecutive NULL samples (%d) - device likely in use",
                null_count);
    }
    return NULL;
  }

  uint64_t wall_ns = time_get_ns();
  double backlog_ms =
      (double)webcam_frame_clock_age(&ctx->clock, timestamp, wall_ns) /
      NS_PER_MS_INT;
  if (backlog_ms > 33.0) {
    // ReadSample consumes queued capture samples. Low-latency mode alone does
    // not discard samples left behind by throttling or expensive frame work.
    // Skip their RGB conversion and keep the input thread independently live.
    IMFSample_Release(sample);
    sample = NULL;
    ++discarded;
    if (discarded < 120 && time_get_ns() - request_ns < 100 * NS_PER_MS_INT)
      goto read_latest;
    // A clock running slower than monotonic time cannot catch up by draining.
    // Empty the reader before rebasing, so a new origin never hides queued
    // frames.
    HRESULT flushed = IMFSourceReader_Flush(
        ctx->reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM);
    if (SUCCEEDED(flushed))
      webcam_frame_clock_reset(&ctx->clock);
    if (!ctx->last_backlog_log_ns ||
        wall_ns - ctx->last_backlog_log_ns >= NS_PER_SEC_INT) {
      ctx->last_backlog_log_ns = wall_ns;
      log_debug("CAMERA_FRAME: device=%u backlog_ms=%.2f discarded=%u (drain "
                "budget exhausted, flush=0x%08lx)",
                ctx->device_index, backlog_ms, discarded, flushed);
    }
    return NULL;
  }
  UINT64 device_time;
  double device_age_ms = -1;
  if (SUCCEEDED(IMFSample_GetUINT64(sample, &MFSampleExtension_DeviceTimestamp,
                                    &device_time))) {
    LONGLONG system_time = MFGetSystemTime();
    if (system_time >= 0 && device_time <= (UINT64)system_time)
      device_age_ms = (double)((UINT64)system_time - device_time) / 10000.0;
  }
  double device_interval_ms =
      ctx->last_sample_timestamp >= 0 && timestamp >= ctx->last_sample_timestamp
          ? (double)(timestamp - ctx->last_sample_timestamp) / 10000.0
          : -1;
  ctx->last_sample_timestamp = timestamp;
  if (!ctx->last_frame_log_ns ||
      wall_ns - ctx->last_frame_log_ns >= NS_PER_SEC_INT) {
    ctx->last_frame_log_ns = wall_ns;
    log_debug("CAMERA_FRAME: device=%u backlog_ms=%.2f read_ms=%.2f "
              "discarded=%u device_age_ms=%.2f "
              "accepted_sample_interval_ms=%.2f",
              ctx->device_index, backlog_ms, elapsed_ms, discarded,
              device_age_ms, device_interval_ms);
  }

  // Get the media buffer from the sample
  IMFMediaBuffer *buffer = NULL;
  hr = IMFSample_ConvertToContiguousBuffer(sample, &buffer);
  if (FAILED(hr)) {
    static int buffer_fail_count = 0;
    buffer_fail_count++;
    log_debug("Failed to get contiguous buffer: 0x%08x (failure #%d)", hr,
              buffer_fail_count);

    if (buffer_fail_count > 20) {
      log_error("CRITICAL: Failed to get media buffer %d times - webcam likely "
                "in use",
                buffer_fail_count);
    }

    IMFSample_Release(sample);
    return NULL;
  }

  // Lock the buffer and get the data
  BYTE *bufferData = NULL;
  DWORD bufferLength = 0;
  hr = IMFMediaBuffer_Lock(buffer, &bufferData, NULL, &bufferLength);
  if (FAILED(hr)) {
    static int lock_fail_count = 0;
    lock_fail_count++;
    log_debug("Failed to lock MF buffer: 0x%08x (failure #%d)", hr,
              lock_fail_count);

    if (lock_fail_count > 20) {
      log_error("CRITICAL: Failed to lock media buffer %d times - webcam "
                "likely in use",
                lock_fail_count);
    }

    IMFMediaBuffer_Release(buffer);
    IMFSample_Release(sample);
    return NULL;
  }

  // Use cached frame dimensions from context (no need to query media type every
  // frame)
  UINT32 width = (UINT32)ctx->width;
  UINT32 height = (UINT32)ctx->height;

  // Check for integer overflow before multiplication (prevents heap
  // corruption). Check pixel count overflow
  size_t pixel_count_check = 0;
  if (checked_size_mul((size_t)width, (size_t)height, &pixel_count_check) !=
      ASCIICHAT_OK) {
    log_error("dimensions overflow: %u x %u", width, height);
    IMFMediaBuffer_Unlock(buffer);
    IMFMediaBuffer_Release(buffer);
    IMFSample_Release(sample);
    return NULL;
  }

  // Check pixel buffer size overflow
  size_t pixel_buffer_size = 0;
  if (checked_size_mul(pixel_count_check, sizeof(rgb_pixel_t),
                       &pixel_buffer_size) != ASCIICHAT_OK) {
    log_error("pixel buffer overflow: %zu pixels", pixel_count_check);
    IMFMediaBuffer_Unlock(buffer);
    IMFMediaBuffer_Release(buffer);
    IMFSample_Release(sample);
    return NULL;
  }

  // Allocate or reuse cached frame (allocated once, reused for each call)
  // This matches the documented API contract: "Subsequent calls reuse the same
  // buffer"
  if (!ctx->cached_frame || ctx->cached_frame->w != (int)width ||
      ctx->cached_frame->h != (int)height) {
    image_t *img = image_new((int)width, (int)height);
    if (!img) {
      IMFMediaBuffer_Unlock(buffer);
      IMFMediaBuffer_Release(buffer);
      IMFSample_Release(sample);
      return NULL;
    }
    image_destroy(ctx->cached_frame);
    ctx->cached_frame = img;
  }

  image_t *img = ctx->cached_frame;

  // Use FFmpeg's runtime-selected SIMD converter instead of a per-pixel C copy.
  // Keep the context across frames, including changes in capture dimensions.
  uint64_t converter_started_ns = time_get_ns();
  ctx->rgb_converter = sws_getCachedContext(
      ctx->rgb_converter, (int)width, (int)height, AV_PIX_FMT_BGRA, (int)width,
      (int)height, AV_PIX_FMT_RGB24, SWS_POINT, NULL, NULL, NULL);
  uint64_t converter_ready_ns = time_get_ns();
  size_t stride_bytes =
      (size_t)(ctx->stride < 0 ? -(int64_t)ctx->stride : ctx->stride);
  if (!ctx->rgb_converter || stride_bytes < (size_t)width * 4 ||
      bufferLength < stride_bytes * height) {
    IMFMediaBuffer_Unlock(buffer);
    IMFMediaBuffer_Release(buffer);
    IMFSample_Release(sample);
    SET_ERRNO(ERROR_WEBCAM, "Invalid webcam RGB buffer or converter");
    return NULL;
  }
  const uint8_t *first_row =
      bufferData + (ctx->stride < 0 ? stride_bytes * (height - 1) : 0);
  const uint8_t *input[4] = {first_row};
  const int input_stride[4] = {ctx->stride};
  uint8_t *output[4] = {(uint8_t *)img->pixels};
  const int output_stride[4] = {(int)width * 3};
  uint64_t convert_started_ns = time_get_ns();
  if (sws_scale(ctx->rgb_converter, input, input_stride, 0, (int)height, output,
                output_stride) != (int)height) {
    IMFMediaBuffer_Unlock(buffer);
    IMFMediaBuffer_Release(buffer);
    IMFSample_Release(sample);
    SET_ERRNO(ERROR_WEBCAM, "Could not convert webcam RGB buffer");
    return NULL;
  }
  uint64_t convert_done_ns = time_get_ns();
  if (convert_done_ns - convert_started_ns >= 50 * NS_PER_MS_INT)
    log_debug("CAMERA_CONVERT: device=%u width=%u height=%u convert_ms=%.2f",
              ctx->device_index, width, height,
              (double)(convert_done_ns - convert_started_ns) / NS_PER_MS_INT);

  uint64_t converted_ns = time_get_ns();
  // Unlock and cleanup
  IMFMediaBuffer_Unlock(buffer);
  uint64_t unlocked_ns = time_get_ns();
  IMFMediaBuffer_Release(buffer);
  uint64_t buffer_released_ns = time_get_ns();
  IMFSample_Release(sample);

  uint64_t complete_ns = time_get_ns();
  if (!ctx->last_copy_log_ns ||
      complete_ns - ctx->last_copy_log_ns >= NS_PER_SEC_INT) {
    ctx->last_copy_log_ns = complete_ns;
    log_debug("CAMERA_COPY: device=%u request_ns=%llu sample_ns=%llu "
              "complete_ns=%llu read_ms=%.2f copy_ms=%.2f "
              "device_age_ms=%.2f",
              ctx->device_index, (unsigned long long)request_ns,
              (unsigned long long)wall_ns, (unsigned long long)complete_ns,
              (double)(wall_ns - request_ns) / NS_PER_MS_INT,
              (double)(complete_ns - wall_ns) / NS_PER_MS_INT, device_age_ms);
    log_debug("CAMERA_COPY_STAGES: device=%u sample_ns=%llu setup_ms=%.3f "
              "converter_ms=%.3f conversion_ms=%.3f "
              "unlock_ms=%.3f buffer_release_ms=%.3f sample_release_ms=%.3f",
              ctx->device_index, (unsigned long long)wall_ns,
              (double)(converter_started_ns - wall_ns) / NS_PER_MS_INT,
              (double)(converter_ready_ns - converter_started_ns) /
                  NS_PER_MS_INT,
              (double)(converted_ns - converter_ready_ns) / NS_PER_MS_INT,
              (double)(unlocked_ns - converted_ns) / NS_PER_MS_INT,
              (double)(buffer_released_ns - unlocked_ns) / NS_PER_MS_INT,
              (double)(complete_ns - buffer_released_ns) / NS_PER_MS_INT);
  }
  return img;
}

double webcam_get_fps(webcam_context_t *ctx) { return ctx ? ctx->fps : 0.0; }

asciichat_error_t webcam_get_dimensions(webcam_context_t *ctx, int *width,
                                        int *height) {
  if (!ctx || !width || !height) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "invalid parameters");
  }

  *width = ctx->width;
  *height = ctx->height;
  return ASCIICHAT_OK;
}

asciichat_error_t webcam_list_devices(webcam_device_info_t **out_devices,
                                      unsigned int *out_count) {
  if (!out_devices || !out_count) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "invalid parameters");
  }

  *out_devices = NULL;
  *out_count = 0;

  IMFAttributes *attr = NULL;
  IMFActivate **mf_devices = NULL;
  UINT32 mf_count = 0;
  HRESULT hr;
  asciichat_error_t result = ASCIICHAT_OK;
  BOOL com_initialized = FALSE;
  BOOL mf_initialized = FALSE;

  // Capture Windows Media Foundation's initialization output
  LOG_IO("mf", {
    // Initialize COM
    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (SUCCEEDED(hr)) {
      com_initialized = TRUE;
    } else if (hr != RPC_E_CHANGED_MODE) {
      result =
          SET_ERRNO_SYS(ERROR_WEBCAM, "Failed to initialize COM: 0x%08x", hr);
      hr = E_FAIL;
    }

    // Initialize Media Foundation
    if (SUCCEEDED(hr)) {
      hr = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
      if (FAILED(hr)) {
        result = SET_ERRNO_SYS(
            ERROR_WEBCAM, "Failed to startup Media Foundation: 0x%08x", hr);
      } else {
        mf_initialized = TRUE;
      }
    }
  });

  if (FAILED(hr)) {
    goto cleanup;
  }

  // Create attribute store for device enumeration
  hr = MFCreateAttributes(&attr, 1);
  if (FAILED(hr)) {
    result = SET_ERRNO_SYS(ERROR_WEBCAM,
                           "Failed to create MF attributes: 0x%08x", hr);
    goto cleanup;
  }

  // Set the device type to video capture
  hr = IMFAttributes_SetGUID(attr, &MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
                             &MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
  if (FAILED(hr)) {
    result =
        SET_ERRNO_SYS(ERROR_WEBCAM, "Failed to set MF device type: 0x%08x", hr);
    goto cleanup;
  }

  // Enumerate video capture devices
  hr = MFEnumDeviceSources(attr, &mf_devices, &mf_count);
  if (FAILED(hr)) {
    result = SET_ERRNO_SYS(ERROR_WEBCAM,
                           "Failed to enumerate MF devices: 0x%08x", hr);
    goto cleanup;
  }

  if (mf_count == 0) {
    // No devices found - not an error, just return empty list
    goto cleanup;
  }

  // Allocate output array
  webcam_device_info_t *devices = SAFE_CALLOC(
      mf_count, sizeof(webcam_device_info_t), webcam_device_info_t *);
  if (!devices) {
    result = SET_ERRNO(ERROR_MEMORY, "Failed to allocate device info array");
    goto cleanup;
  }

  // Populate device info
  for (UINT32 i = 0; i < mf_count; i++) {
    devices[i].index = i;

    LPWSTR friendlyName = NULL;
    UINT32 nameLength = 0;

    hr = IMFActivate_GetAllocatedString(mf_devices[i],
                                        &MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME,
                                        &friendlyName, &nameLength);
    if (SUCCEEDED(hr) && friendlyName) {
      // Convert wide string to UTF-8
      int len = WideCharToMultiByte(CP_UTF8, 0, friendlyName, -1, NULL, 0, NULL,
                                    NULL);
      if (len > 0 && len < WEBCAM_DEVICE_NAME_MAX) {
        WideCharToMultiByte(CP_UTF8, 0, friendlyName, -1, devices[i].name,
                            WEBCAM_DEVICE_NAME_MAX, NULL, NULL);
      } else {
        SAFE_STRNCPY(devices[i].name, "<Unknown>", WEBCAM_DEVICE_NAME_MAX);
      }
      CoTaskMemFree(friendlyName);
    } else {
      SAFE_STRNCPY(devices[i].name, "<Unknown>", WEBCAM_DEVICE_NAME_MAX);
    }
  }

  *out_devices = devices;
  *out_count = mf_count;

cleanup:
  if (mf_devices) {
    for (UINT32 i = 0; i < mf_count; i++) {
      if (mf_devices[i]) {
        IMFActivate_Release(mf_devices[i]);
      }
    }
    CoTaskMemFree((void *)mf_devices);
  }
  if (attr) {
    IMFAttributes_Release(attr);
  }
  if (mf_initialized) {
    MFShutdown();
  }
  if (com_initialized) {
    CoUninitialize();
  }

  return result;
}

void webcam_free_device_list(webcam_device_info_t *devices) {
  SAFE_FREE(devices);
}

#endif
