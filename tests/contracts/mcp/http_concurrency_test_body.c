#include "../../../src/mcp-server/mcp.h"
#include "../../catch2_c_assertions.h"
#include <ascii-chat/options/colorscheme.h>
#include <ascii-chat/options/rcu.h>
#include <ascii-chat/util/endian.h>
#include <ascii-chat/util/time.h>
#include <libplatform/atomic.h>
#include <libplatform/socket.h>
#include <libplatform/thread.h>
#include <options/registry/core.h>
#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <uv.h>

#ifdef _WIN32
void windows_service_ready(void) {}
#endif

static atomic_t g_render_mode_mixed;
static atomic_t g_render_sleep_ms;
static atomic_t g_renders_started;
static atomic_t g_renders_completed;
static atomic_t g_renders_cancelled;

void http_renderer_process(http_renderer_process_request_t *request,
                           atomic_t *cancelled,
                           http_renderer_process_result_t *result) {
  (void)request;
  memset(result, 0, sizeof(*result));
  uint64_t seq = atomic_fetch_add_u64(&g_renders_started, 1);
  uint64_t sleep_ms = atomic_load_u64(&g_render_sleep_ms);
  if (atomic_load_bool(&g_render_mode_mixed))
    sleep_ms = (seq % 2 == 0) ? 1 : 150;

  uint64_t elapsed = 0;
  while (elapsed < sleep_ms) {
    if (cancelled && atomic_load_bool(cancelled)) {
      atomic_fetch_add_u64(&g_renders_cancelled, 1);
      SAFE_STRNCPY(result->error, "Render cancelled", sizeof(result->error));
      result->elapsed_ms = elapsed;
      return;
    }
    uv_sleep(1);
    elapsed += 1;
  }
  if (cancelled && atomic_load_bool(cancelled)) {
    atomic_fetch_add_u64(&g_renders_cancelled, 1);
    SAFE_STRNCPY(result->error, "Render cancelled", sizeof(result->error));
    result->elapsed_ms = elapsed;
    return;
  }
  static const char frame[] = "ascii-frame";
  result->text = SAFE_MALLOC(sizeof(frame), char *);
  if (result->text) {
    memcpy(result->text, frame, sizeof(frame));
    result->length = sizeof(frame) - 1;
  }
  result->elapsed_ms = elapsed;
  atomic_fetch_add_u64(&g_renders_completed, 1);
}

void http_renderer_process_result_destroy(
    http_renderer_process_result_t *result) {
  if (!result)
    return;
  for (size_t i = 0; i < result->frame_count; ++i) {
    SAFE_FREE(result->frames[i].text);
    SAFE_FREE(result->frames[i].path);
  }
  SAFE_FREE(result->frames);
  SAFE_FREE(result->text);
  SAFE_FREE(result->base64);
  memset(result, 0, sizeof(*result));
}

void mcp_http_concurrency_test_setup(void) {
  log_init(NULL, LOG_ERROR, false, false);
  log_set_terminal_output(false);
  errno_suppress(true);
  REQUIRE(socket_init() == 0);
  REQUIRE(sodium_init() >= 0);
  REQUIRE(options_state_init() == ASCIICHAT_OK);
  REQUIRE(colorscheme_init() == ASCIICHAT_OK);
  registry_init_size();
  atomic_store_bool(&g_render_mode_mixed, false);
  atomic_store_u64(&g_render_sleep_ms, 2);
  atomic_store_u64(&g_renders_started, 0);
  atomic_store_u64(&g_renders_completed, 0);
  atomic_store_u64(&g_renders_cancelled, 0);
}

void mcp_http_concurrency_test_teardown(void) {
  options_state_destroy();
  CLEAR_ERRNO_ALL();
  log_destroy();
}

static uint16_t pick_loopback_port(void) {
  socket_t probe = socket_create("mcp-port-probe", AF_INET, SOCK_STREAM, 0);
  REQUIRE(probe != INVALID_SOCKET_VALUE);
  struct sockaddr_in addr;
  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  addr.sin_port = 0;
  REQUIRE(socket_bind(probe, (struct sockaddr *)&addr, sizeof(addr)) == 0);
  socklen_t len = (socklen_t)sizeof(addr);
  REQUIRE(socket_getsockname(probe, (struct sockaddr *)&addr, &len) == 0);
  uint16_t port = NET_TO_HOST_U16(addr.sin_port);
  socket_close(probe);
  REQUIRE(port != 0);
  return port;
}

static bool send_all(socket_t sock, const char *data, size_t len) {
  size_t sent = 0;
  while (sent < len) {
    ssize_t n = socket_send(sock, data + sent, len - sent, 0);
    if (n <= 0)
      return false;
    sent += (size_t)n;
  }
  return true;
}

typedef struct {
  int status;
  bool got_response;
  bool busy_error;
  bool ok_frame;
} http_call_result_t;

static http_call_result_t send_mcp_render_request(uint16_t port, uint64_t id) {
  http_call_result_t out = {0};
  socket_t sock = socket_create("mcp-http-client", AF_INET, SOCK_STREAM, 0);
  if (sock == INVALID_SOCKET_VALUE)
    return out;
  struct sockaddr_in addr;
  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  addr.sin_port = HOST_TO_NET_U16(port);
  if (socket_connect(sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
    socket_close(sock);
    return out;
  }
  (void)socket_set_timeout(sock, 5 * NS_PER_SEC_INT);
  char body[256];
  int body_len = safe_snprintf(
      body, sizeof(body),
      "{\"jsonrpc\":\"2.0\",\"id\":%llu,\"method\":\"tools/call\","
      "\"params\":{\"name\":\"render_file\","
      "\"arguments\":{\"options\":{\"test-pattern\":true}}}}",
      (unsigned long long)id);
  if (body_len <= 0 || (size_t)body_len >= sizeof(body)) {
    socket_close(sock);
    return out;
  }
  char req[768];
  int req_len = safe_snprintf(req, sizeof(req),
                              "POST /mcp HTTP/1.1\r\n"
                              "Host: 127.0.0.1:%u\r\n"
                              "Content-Type: application/json\r\n"
                              "Accept: text/toon, text/event-stream\r\n"
                              "Connection: close\r\n"
                              "Content-Length: %d\r\n"
                              "\r\n"
                              "%s",
                              (unsigned)port, body_len, body);
  if (req_len <= 0 || (size_t)req_len >= sizeof(req) ||
      !send_all(sock, req, (size_t)req_len)) {
    socket_close(sock);
    return out;
  }
  char resp[4096];
  size_t total = 0;
  while (total + 1 < sizeof(resp)) {
    ssize_t n = socket_recv(sock, resp + total, sizeof(resp) - 1 - total, 0);
    if (n <= 0)
      break;
    total += (size_t)n;
  }
  resp[total] = '\0';
  socket_close(sock);
  if (total >= 12 && strncmp(resp, "HTTP/1.", 7) == 0) {
    out.got_response = true;
    out.status = atoi(resp + 9);
    out.busy_error = strstr(resp, "-32000") != NULL;
    out.ok_frame = strstr(resp, "ascii-frame") != NULL;
  }
  return out;
}

static bool wait_for_listener_ready(uint16_t port, uint64_t timeout_ms) {
  uint64_t deadline = time_get_ns() + timeout_ms * NS_PER_MS_INT;
  while (time_get_ns() < deadline) {
    socket_t sock = socket_create("mcp-probe", AF_INET, SOCK_STREAM, 0);
    if (sock != INVALID_SOCKET_VALUE) {
      struct sockaddr_in addr;
      memset(&addr, 0, sizeof(addr));
      addr.sin_family = AF_INET;
      addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
      addr.sin_port = HOST_TO_NET_U16(port);
      if (socket_connect(sock, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
        socket_close(sock);
        return true;
      }
      socket_close(sock);
    }
    uv_sleep(2);
  }
  return false;
}

typedef struct {
  mcp_server_t *server;
  asciichat_error_t result;
} server_thread_ctx_t;

static void *server_thread_main(void *arg) {
  server_thread_ctx_t *ctx = arg;
  ctx->result = mcp_http_run(ctx->server);
  return NULL;
}

typedef struct {
  mcp_server_t *server;
  atomic_t *done;
  uint64_t max_observed;
  uint64_t reads;
  bool overflow_seen;
} tui_observer_ctx_t;

static void *tui_observer_main(void *arg) {
  tui_observer_ctx_t *ctx = arg;
  uint64_t limit = ctx->server->policy.max_jobs;
  while (!atomic_load_bool(ctx->done)) {
    uint64_t active = atomic_load_u64(&ctx->server->active_jobs);
    ctx->reads++;
    if (active > limit)
      ctx->overflow_seen = true;
    if (active > ctx->max_observed)
      ctx->max_observed = active;
    uv_sleep(0);
  }
  return NULL;
}

typedef struct {
  uint16_t port;
  uint64_t id_base;
  unsigned iterations;
  atomic_t *stop;
  unsigned ok_200;
  unsigned frame_ok;
  unsigned busy_200;
  unsigned status_503;
  unsigned unexpected_status;
  unsigned transport_errors;
} client_worker_ctx_t;

static void *client_worker_main(void *arg) {
  client_worker_ctx_t *ctx = arg;
  for (unsigned i = 0; i < ctx->iterations; ++i) {
    if (ctx->stop && atomic_load_bool(ctx->stop))
      break;
    http_call_result_t r =
        send_mcp_render_request(ctx->port, ctx->id_base + i + 1);
    if (!r.got_response) {
      ctx->transport_errors++;
      if (ctx->stop)
        break;
    } else if (r.status == 200) {
      ctx->ok_200++;
      if (r.ok_frame)
        ctx->frame_ok++;
      else if (r.busy_error)
        ctx->busy_200++;
      else
        ctx->unexpected_status++;
    } else if (r.status == 503) {
      ctx->status_503++;
      if (ctx->stop)
        break;
    } else {
      ctx->unexpected_status++;
    }
  }
  return NULL;
}

void mcp_http_concurrency_test_concurrent_admission_completion_and_active_count(
    void) {
  const unsigned max_jobs = 3;
  const unsigned num_clients = 6;
  const unsigned per_client = 12;

  uint16_t port = pick_loopback_port();
  mcp_job_t jobs[3];
  memset(jobs, 0, sizeof(jobs));
  mcp_server_t server;
  memset(&server, 0, sizeof(server));
  server.policy = (mcp_policy_t){.hosted = true,
                                 .restricted = false,
                                 .address = "127.0.0.1",
                                 .port = (int)port,
                                 .max_jobs = max_jobs,
                                 .max_frames = 1,
                                 .max_output_bytes = 1024u * 1024u,
                                 .upload_limit = MCP_UPLOAD_LIMIT_DEFAULT};
  server.jobs = jobs;
  REQUIRE(mutex_init(&server.output_mutex, "mcp.test.output") == 0);

  atomic_store_bool(&g_render_mode_mixed, false);
  atomic_store_u64(&g_render_sleep_ms, 3);
  atomic_store_u64(&g_renders_started, 0);
  atomic_store_u64(&g_renders_completed, 0);
  atomic_store_u64(&g_renders_cancelled, 0);

  server_thread_ctx_t server_ctx = {.server = &server,
                                    .result = ERROR_INVALID_STATE};
  platform_thread_t server_thread;
  REQUIRE(platform_thread_create(&server_thread, "mcp-http-srv",
                                 server_thread_main, &server_ctx) == 0);
  REQUIRE(wait_for_listener_ready(port, 5000));

  atomic_t observer_done;
  memset(&observer_done, 0, sizeof(observer_done));
  tui_observer_ctx_t observer_ctx = {.server = &server, .done = &observer_done};
  platform_thread_t observer_thread;
  REQUIRE(platform_thread_create(&observer_thread, "mcp-tui-obs",
                                 tui_observer_main, &observer_ctx) == 0);

  platform_thread_t client_threads[6];
  client_worker_ctx_t client_ctxs[6];
  memset(client_ctxs, 0, sizeof(client_ctxs));
  for (unsigned c = 0; c < num_clients; ++c) {
    client_ctxs[c].port = port;
    client_ctxs[c].id_base = (uint64_t)(c + 1) * 1000u;
    client_ctxs[c].iterations = per_client;
    REQUIRE(platform_thread_create(&client_threads[c], "mcp-http-cli",
                                   client_worker_main, &client_ctxs[c]) == 0);
  }
  for (unsigned c = 0; c < num_clients; ++c)
    thread_join(&client_threads[c], NULL);

  atomic_store_bool(&observer_done, true);
  thread_join(&observer_thread, NULL);

  atomic_store_bool(&server.stopping, true);
  thread_join(&server_thread, NULL);

  REQUIRE(server_ctx.result == ASCIICHAT_OK);
  REQUIRE(server.shared_http == NULL);
  REQUIRE(server.shutdown_done);
  REQUIRE(atomic_load_u64(&server.active_jobs) == 0);
  REQUIRE(!observer_ctx.overflow_seen);
  REQUIRE(observer_ctx.reads > 0);
  REQUIRE(observer_ctx.max_observed > 0);
  REQUIRE(observer_ctx.max_observed <= max_jobs);

  unsigned total_ok = 0;
  unsigned total_frames = 0;
  unsigned total_busy = 0;
  unsigned total_unexpected = 0;
  unsigned total_transport_err = 0;
  for (unsigned c = 0; c < num_clients; ++c) {
    total_ok += client_ctxs[c].ok_200;
    total_frames += client_ctxs[c].frame_ok;
    total_busy += client_ctxs[c].busy_200;
    total_unexpected += client_ctxs[c].unexpected_status;
    total_transport_err += client_ctxs[c].transport_errors;
  }
  REQUIRE(total_unexpected == 0);
  REQUIRE(total_transport_err == 0);
  REQUIRE(total_ok == num_clients * per_client);
  REQUIRE(total_frames > 0);
  REQUIRE(total_frames + total_busy == total_ok);
  REQUIRE(atomic_load_u64(&g_renders_completed) == total_frames);

  for (unsigned i = 0; i < max_jobs; ++i) {
    REQUIRE(!server.jobs[i].renderer_job.started);
    REQUIRE(server.jobs[i].connection == NULL);
    REQUIRE(server.jobs[i].message == NULL);
    REQUIRE(server.jobs[i].response == NULL);
  }
  mutex_destroy(&server.output_mutex);
}

void mcp_http_concurrency_test_coordinated_shutdown_under_concurrent_admission_and_completion(
    void) {
  const unsigned rounds = 4;
  const unsigned max_jobs = 4;
  const unsigned num_clients = 8;
  uint64_t total_started = 0;
  uint64_t total_cancelled = 0;

  for (unsigned round = 0; round < rounds; ++round) {
    uint16_t port = pick_loopback_port();
    mcp_job_t jobs[4];
    memset(jobs, 0, sizeof(jobs));
    mcp_server_t server;
    memset(&server, 0, sizeof(server));
    server.policy = (mcp_policy_t){.hosted = true,
                                   .restricted = false,
                                   .address = "127.0.0.1",
                                   .port = (int)port,
                                   .max_jobs = max_jobs,
                                   .max_frames = 1,
                                   .max_output_bytes = 1024u * 1024u,
                                   .upload_limit = MCP_UPLOAD_LIMIT_DEFAULT};
    server.jobs = jobs;
    REQUIRE(mutex_init(&server.output_mutex, "mcp.test.output") == 0);

    atomic_store_bool(&g_render_mode_mixed, true);
    atomic_store_u64(&g_render_sleep_ms, 150);
    atomic_store_u64(&g_renders_started, 0);
    atomic_store_u64(&g_renders_completed, 0);
    atomic_store_u64(&g_renders_cancelled, 0);

    server_thread_ctx_t server_ctx = {.server = &server,
                                      .result = ERROR_INVALID_STATE};
    platform_thread_t server_thread;
    REQUIRE(platform_thread_create(&server_thread, "mcp-http-srv",
                                   server_thread_main, &server_ctx) == 0);
    REQUIRE(wait_for_listener_ready(port, 5000));

    atomic_t observer_done;
    memset(&observer_done, 0, sizeof(observer_done));
    tui_observer_ctx_t observer_ctx = {.server = &server,
                                       .done = &observer_done};
    platform_thread_t observer_thread;
    REQUIRE(platform_thread_create(&observer_thread, "mcp-tui-obs",
                                   tui_observer_main, &observer_ctx) == 0);

    atomic_t clients_stop;
    memset(&clients_stop, 0, sizeof(clients_stop));
    platform_thread_t client_threads[8];
    client_worker_ctx_t client_ctxs[8];
    memset(client_ctxs, 0, sizeof(client_ctxs));
    for (unsigned c = 0; c < num_clients; ++c) {
      client_ctxs[c].port = port;
      client_ctxs[c].id_base =
          (uint64_t)(round + 1) * 100000u + (uint64_t)(c + 1) * 1000u;
      client_ctxs[c].iterations = 50;
      client_ctxs[c].stop = &clients_stop;
      REQUIRE(platform_thread_create(&client_threads[c], "mcp-http-cli",
                                     client_worker_main, &client_ctxs[c]) == 0);
    }

    // Wait until concurrent admissions and active renders are in flight.
    uint64_t wait_deadline = time_get_ns() + 5 * NS_PER_SEC_INT;
    while (time_get_ns() < wait_deadline) {
      if (atomic_load_u64(&server.active_jobs) >= 2 &&
          atomic_load_u64(&g_renders_started) >= 4)
        break;
      uv_sleep(1);
    }
    REQUIRE(atomic_load_u64(&g_renders_started) > 0);

    // Trigger shutdown while admissions, completions, and TUI reads race.
    atomic_store_bool(&server.stopping, true);
    thread_join(&server_thread, NULL);

    atomic_store_bool(&clients_stop, true);
    for (unsigned c = 0; c < num_clients; ++c)
      thread_join(&client_threads[c], NULL);

    atomic_store_bool(&observer_done, true);
    thread_join(&observer_thread, NULL);

    REQUIRE(server_ctx.result == ASCIICHAT_OK);
    REQUIRE(server.shared_http == NULL);
    REQUIRE(server.shutdown_done);
    REQUIRE(atomic_load_u64(&server.active_jobs) == 0);
    REQUIRE(!observer_ctx.overflow_seen);
    REQUIRE(observer_ctx.max_observed <= max_jobs);

    for (unsigned i = 0; i < max_jobs; ++i) {
      REQUIRE(!server.jobs[i].renderer_job.started);
      REQUIRE(server.jobs[i].connection == NULL);
      REQUIRE(server.jobs[i].message == NULL);
      REQUIRE(server.jobs[i].response == NULL);
    }

    total_started += atomic_load_u64(&g_renders_started);
    total_cancelled += atomic_load_u64(&g_renders_cancelled);
    mutex_destroy(&server.output_mutex);
  }

  REQUIRE(total_started >= rounds * 2);
  REQUIRE(total_cancelled > 0);
}
