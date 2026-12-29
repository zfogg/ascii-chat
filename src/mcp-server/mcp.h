/**
 * @weakgroup mcp_server
 * @{
 */

/**
 * @file
 * @ingroup mcp_server
 */

#pragma once

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define MCP_SERVER_MCP_ERROR_BUFFER_SIZE 2048

#include "../common/http_renderer.h"
#include <ascii-chat/common.h>
#include <ascii-chat/network/http/server/server.h>
#include <ascii-chat/otel.h>
#include <ascii-chat/util/string.h>
#include <libplatform/atomic.h>
#include <libplatform/cond.h>
#include <libplatform/filesystem.h>
#include <libplatform/mutex.h>
#include <libplatform/system.h>
#include <stdckdint.h>
#include <string.h>
#include <yyjson.h>

static inline yyjson_val *mcp_get(yyjson_val *obj, const char *name) {
  yyjson_obj_iter iter;
  return yyjson_obj_iter_init(obj, &iter) ? yyjson_obj_iter_get(&iter, name)
                                          : NULL;
}

#define MCP_MAX_INPUT_DEFAULT (24u * 1024u * 1024u)
#define MCP_UPLOAD_LIMIT_DEFAULT (1024u * 1024u * 1024u)
#define MCP_SESSION_ID_LENGTH 32

typedef enum { MCP_FILE, MCP_URL, MCP_WEBCAM, MCP_VISUALIZATION } mcp_tool_t;
typedef struct {
  bool hosted;
  bool restricted;
  const char *address;
  const char *address6;
  const char *tls_cert, *tls_key, *tls_password;
  unsigned max_jobs;
  size_t max_frames;
  size_t max_output_bytes;
  size_t upload_limit;
  const char *origin;
  int port;
  char downloads_dir[PLATFORM_MAX_PATH_LENGTH];
  const char *downloads_url_prefix;
  /**
   */
} mcp_policy_t;

/** JSON framing allowance plus room for an encoded upload. */
static inline size_t mcp_request_body_limit(const mcp_policy_t *policy) {
  const size_t overhead = 4096;
  size_t upload =
      policy->upload_limit ? policy->upload_limit : MCP_UPLOAD_LIMIT_DEFAULT;
  size_t groups = upload / 3 + (upload % 3 != 0);
  size_t body_limit;
  if (ckd_mul(&body_limit, groups, 4) ||
      ckd_add(&body_limit, body_limit, overhead) || body_limit == SIZE_MAX)
    return SIZE_MAX - 1;
  return body_limit > MCP_MAX_INPUT_DEFAULT ? body_limit
                                            : MCP_MAX_INPUT_DEFAULT;
}

/**
 * @brief When code needs to work with mcp policy, it keeps `hosted`,
 * `restricted`, `address`, `address6` here instead of scattering it across
 * globals. Initialization establishes the handles and sizes; teardown must
 * release any allocation, lock, thread, or callback context recorded in those
 * fields.
 */
/**
 * @brief For mcp render result, this is the live record that ties `text`,
 * `length`, `elapsed_ms`, `timed_out` together. The owning code creates it,
 * updates it while work is active, and releases its handles and pointed-to
 * storage before freeing the record.
 */
typedef struct mcp_job {
  struct mcp_server *server;
  yyjson_doc *message;
  yyjson_mut_doc *response;
  http_renderer_process_request_t request;
  mcp_tool_t tool;
  gotel_context_t telemetry_parent;
  http_renderer_job_t renderer_job;
  void *connection;
  char session_id[MCP_SESSION_ID_LENGTH + 1];
} mcp_job_t;

/**
 * @brief The useful part of mcp job is in `server`, `message`, `response`,
 * `request`: together they describe what is pending, who owns it, and how much
 * data is valid. Keep the object with its parent operation and use the parent
 * cleanup path.
 * @brief mcp server keeps the values that move through the subsystem: `policy`,
 * `jobs`, `output_mutex`, `shared_http`. In hosted HTTP mode, the HTTP I/O
 * loop has sole ownership of `jobs` while `shared_http` is running; external
 * threads (such as the status screen loop) read `active_jobs` atomically and
 * coordinate shutdown through `stopping`, `shutdown_mutex`, and
 * `shutdown_cond`.
 */
typedef struct mcp_server {
  mcp_policy_t policy;
  mcp_job_t *jobs;
  mutex_t output_mutex;
  mutex_t shutdown_mutex;
  cond_t shutdown_cond;
  http_server_t *shared_http;
  atomic_t active_jobs;
  atomic_t stopping;
  bool shutdown_done;
  bool initialized;
} mcp_server_t;

int mcp_server_main(void);
asciichat_error_t mcp_stdio_reserve(void);
void mcp_stdio_release(void);
yyjson_mut_val *mcp_tools_schema(yyjson_mut_doc *doc,
                                 const mcp_policy_t *policy);
asciichat_error_t mcp_request_parse(const mcp_policy_t *policy, mcp_tool_t tool,
                                    yyjson_val *arguments,
                                    http_renderer_process_request_t *out);
void mcp_request_destroy(http_renderer_process_request_t *request);
yyjson_mut_doc *mcp_dispatch(mcp_server_t *server, yyjson_doc *message,
                             void *connection, const char *session_id,
                             bool *pending);
yyjson_mut_doc *mcp_error(yyjson_val *id, int code, const char *message);
void mcp_jobs_reap(mcp_server_t *server, bool all);
void mcp_stdio_send(mcp_server_t *server, yyjson_mut_doc *response);
char *mcp_response_encode_toon(yyjson_mut_doc *response, size_t *length);
asciichat_error_t mcp_stdio_run(mcp_server_t *server);
asciichat_error_t mcp_http_run(mcp_server_t *server);
void mcp_http_wake(mcp_server_t *server);
extern const char *const mcp_output_formats[];
const char *mcp_output_mime(const char *extension);
bool mcp_download_name(const char *name, int64_t *expires);
void mcp_download_prune(const char *directory, int64_t now);
asciichat_error_t mcp_download_finalize(const mcp_policy_t *policy,
                                        yyjson_mut_doc *doc, int64_t now);

/** @} */
