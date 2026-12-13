# The pinned Whisper engine sets the requested audio context after language
# detection. Apply it first so the first live pass does not encode 30 seconds.
set(_source "${WHISPER_SOURCE_DIR}/src/whisper.cpp")
file(READ "${_source}" _whisper)
set(_context_block
    [=[    // overwrite audio_ctx, max allowed is hparams.n_audio_ctx
    if (params.audio_ctx > whisper_n_audio_ctx(ctx)) {
        WHISPER_LOG_ERROR("%s: audio_ctx is larger than the maximum allowed (%d > %d)\n", __func__, params.audio_ctx, whisper_n_audio_ctx(ctx));
        return -5;
    }
    state->exp_n_audio_ctx = params.audio_ctx;

]=])
set(_anchor "    // auto-detect language if not specified")
set(_patched "${_context_block}${_anchor}")
string(FIND "${_whisper}" "${_patched}" _already_applied)
if(_already_applied GREATER_EQUAL 0)
  return()
endif()
string(FIND "${_whisper}" "${_context_block}" _context_location)
string(FIND "${_whisper}" "${_anchor}" _anchor_location)
if(_anchor_location LESS 0 OR _context_location LESS _anchor_location)
  message(
    FATAL_ERROR
      "Cannot move the pinned Whisper audio context before language detection")
endif()
string(REPLACE "${_context_block}" "" _whisper "${_whisper}")
string(REPLACE "${_anchor}" "${_patched}" _whisper "${_whisper}")
file(WRITE "${_source}" "${_whisper}")
