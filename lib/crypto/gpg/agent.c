/**
 * @file
 * @ingroup crypto
 * @brief GPG agent connection and communication implementation via libassuan
 */

/**
 * @weakgroup crypto
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define CRYPTO_GPG_AGENT_SIGKEY_CMD_BUFFER_SIZE 128
#define CRYPTO_GPG_AGENT_SETHASH_CMD_BUFFER_SIZE 256

#include "rnp.h"
#include <ascii-chat/common.h>
#include <ascii-chat/crypto/gpg/agent.h>
#include <ascii-chat/crypto/keys.h>
#include <ascii-chat/crypto/sha1.h>
#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/util/string.h>
#include <assuan.h>
#include <gpg-error.h>
#include <libplatform/filesystem.h>
#include <libplatform/process.h>
#include <libplatform/system.h>
#include <libplatform/thread.h>
#include <recast/recast.h>

#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <unistd.h>
#else
#include <windows.h>
#endif

// Maximum accumulated data size from gpg-agent PKSIGN
#define GPG_AGENT_MAX_RESPONSE 8192
/* Assuan caps a command at 1002 bytes, including the newline. */
#define GPG_AGENT_COMMAND_CAPACITY 1002

struct gpg_agent {
  assuan_context_t ctx;
};

typedef struct {
  uint8_t data[GPG_AGENT_MAX_RESPONSE];
  size_t len;
  bool overflow;
} pksign_data_buffer_t;

static asciichat_error_t send_agent_option(assuan_context_t ctx,
                                           const char *name, const char *value,
                                           bool putenv) {
  if (!value || !*value)
    return ASCIICHAT_OK;

  char command[GPG_AGENT_COMMAND_CAPACITY];
  // OPTION values are literal, so a line break cannot be escaped losslessly.
  if (strpbrk(value, "\r\n"))
    return SET_ERRNO(ERROR_CONFIG, "Line break in GnuPG agent option %s", name);
  int len = safe_snprintf(command, sizeof(command), "OPTION %s%s=%s",
                          putenv ? "putenv=" : "", name, value);
  if (len < 0 || (size_t)len >= sizeof(command))
    return SET_ERRNO(ERROR_CONFIG, "GnuPG agent option %s is too long", name);

  gpg_error_t err =
      assuan_transact(ctx, command, NULL, NULL, NULL, NULL, NULL, NULL);
  if (err == 0)
    return ASCIICHAT_OK;
  // Older agents may lack putenv.
  if (putenv && gpg_err_code(err) == GPG_ERR_UNKNOWN_OPTION)
    return ASCIICHAT_OK;
  return SET_ERRNO(ERROR_CRYPTO, "GnuPG agent rejected option %s: %s", name,
                   gpg_strerror(err));
}

static const char *agent_locale(const char *category) {
  const char *value = SAFE_GETENV("LC_ALL");
  if (value && *value)
    return value;
  value = SAFE_GETENV(category);
  return value && *value ? value : SAFE_GETENV("LANG");
}

static asciichat_error_t send_agent_session(assuan_context_t ctx) {
  static const struct {
    const char *env;
    const char *option;
  } variables[] = {
      {"GPG_TTY", "ttyname"},
      {"TERM", "ttytype"},
      {"DISPLAY", "display"},
      {"XAUTHORITY", "xauthority"},
      {"XMODIFIERS", NULL},
      {"WAYLAND_DISPLAY", NULL},
      {"XDG_SESSION_TYPE", NULL},
      {"QT_QPA_PLATFORM", NULL},
      {"GTK_IM_MODULE", NULL},
      {"DBUS_SESSION_BUS_ADDRESS", NULL},
      {"QT_IM_MODULE", NULL},
      {"INSIDE_EMACS", NULL},
      {"PINENTRY_USER_DATA", "pinentry-user-data"},
      {"PINENTRY_GEOM_HINT", NULL},
  };
  for (size_t i = 0; i < ARRAY_SIZE(variables); ++i) {
    const char *value = SAFE_GETENV(variables[i].env);
#ifndef _WIN32
    char terminal[PLATFORM_MAX_PATH_LENGTH];
    if (i == 0 && (!value || !*value) &&
        ttyname_r(STDIN_FILENO, terminal, sizeof(terminal)) == 0)
      value = terminal;
#endif
    const char *name =
        variables[i].option ? variables[i].option : variables[i].env;
    asciichat_error_t result =
        send_agent_option(ctx, name, value, !variables[i].option);
    if (result != ASCIICHAT_OK)
      return result;
  }

  // Follow the environment's locale precedence without changing the process
  // locale.
  asciichat_error_t result =
      send_agent_option(ctx, "lc-ctype", agent_locale("LC_CTYPE"), false);
  if (result != ASCIICHAT_OK)
    return result;
  return send_agent_option(ctx, "lc-messages", agent_locale("LC_MESSAGES"),
                           false);
}

static assuan_context_t connect_agent_path(const char *path) {
  if (!path || !*path)
    return NULL;

  (void)gpg_err_init();
  (void)assuan_sock_init();

  assuan_context_t ctx = NULL;
  gpg_error_t err = assuan_new(&ctx);
  if (err != 0 || !ctx) {
    log_debug("assuan_new failed: %s", gpg_strerror(err));
    return NULL;
  }
  defer_named(release_ctx, assuan_release(ctx));

  err = assuan_socket_connect(ctx, path, ASSUAN_INVALID_PID, 0);
  if (err != 0) {
    log_debug("assuan_socket_connect(%s) failed: %s", path, gpg_strerror(err));
    return NULL;
  }

  defer_cancel(release_ctx);
  return ctx;
}

static void gnupg_socket_suffix(const char *home, size_t hash_bytes,
                                char suffix[27]) {
  static const char alphabet[] = "ybndrfg8ejkmcpqxot1uwisza345h769";
  uint8_t hash[SHA1_DIGEST_LENGTH];
  SHA1_CTX sha;
  SHA1Init(&sha);
  SHA1Update(&sha, home, (unsigned int)strlen(home));
  SHA1Final(hash, &sha);

  suffix[0] = 'd';
  suffix[1] = '.';
  unsigned bits = 0;
  unsigned value = 0;
  size_t position = 2;
  for (size_t index = 0; index < hash_bytes; index++) {
    value = (value << 8) | hash[index];
    bits += 8;
    while (bits >= 5) {
      bits -= 5;
      suffix[position++] = alphabet[(value >> bits) & 31];
    }
    value &= (1U << bits) - 1;
  }
  suffix[position] = '\0';
}

#ifdef _WIN32
static bool normalize_windows_agent_home(const char *home, char *normalized) {
  wchar_t wide[PLATFORM_MAX_PATH_LENGTH];
  wchar_t absolute[PLATFORM_MAX_PATH_LENGTH];
  if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, home, -1, wide,
                           PLATFORM_MAX_PATH_LENGTH))
    return false;
  DWORD length =
      GetFullPathNameW(wide, PLATFORM_MAX_PATH_LENGTH, absolute, NULL);
  if (!length || length >= PLATFORM_MAX_PATH_LENGTH ||
      !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, absolute, -1,
                           normalized, PLATFORM_MAX_PATH_LENGTH, NULL, NULL))
    return false;
  for (char *c = normalized; *c; ++c) {
    if (*c == '\\')
      *c = '/';
    else if (*c >= 'A' && *c <= 'Z')
      *c = (char)(*c - 'A' + 'a');
  }
  size_t size = strlen(normalized);
  while (size > 3 && normalized[size - 1] == '/')
    normalized[--size] = '\0';
  return true;
}

static assuan_context_t connect_windows_agent_runtime(const char *home) {
  const char *roaming = SAFE_GETENV("APPDATA");
  char normalized[PLATFORM_MAX_PATH_LENGTH];
  if (!normalize_windows_agent_home(home, normalized))
    return NULL;

  char default_home[PLATFORM_MAX_PATH_LENGTH];
  char normalized_default[PLATFORM_MAX_PATH_LENGTH];
  int len = roaming ? safe_snprintf(default_home, sizeof(default_home),
                                    "%s/gnupg", roaming)
                    : -1;
  bool use_default =
      len >= 0 && (size_t)len < sizeof(default_home) &&
      normalize_windows_agent_home(default_home, normalized_default) &&
      strcmp(normalized, normalized_default) == 0;

  char subdir[27] = "";
  // Match GnuPG's ten-byte hash of the normalized Windows home path.
  if (!use_default)
    gnupg_socket_suffix(normalized, 10, subdir);
  const char *local = SAFE_GETENV("LOCALAPPDATA");
  if (!local || !*local)
    return NULL;
  char path[PLATFORM_MAX_PATH_LENGTH];
  len = safe_snprintf(path, sizeof(path), "%s/gnupg/%s%sS.gpg-agent", local,
                      subdir, *subdir ? "/" : "");
  if (len < 0 || (size_t)len >= sizeof(path))
    return NULL;
  return connect_agent_path(path);
}
#else
static assuan_context_t connect_configured_agent(const char *home) {
  // Let GnuPG interpret installation-specific gpgconf.ctl settings, including
  // variable substitutions. Standard paths and the explicit override never
  // need the helper, and listing the socket does not start the agent.
  const char *argv[] = {"gpgconf",     "--homedir",    home,
                        "--list-dirs", "agent-socket", NULL};
  char path[PLATFORM_MAX_PATH_LENGTH] = {0};
  if (platform_execute_subprocess(argv[0], argv, path, sizeof(path), NULL,
                                  NULL) != 0 ||
      path[0] != '/')
    return NULL;
  path[strcspn(path, "\r\n")] = '\0';
  return connect_agent_path(path);
}
#endif

gpg_agent_t *gpg_agent_connect(void) {
  const char *explicit_socket = SAFE_GETENV("ASCII_CHAT_GPG_AGENT_SOCKET");
  assuan_context_t ctx = NULL;
  if (explicit_socket && *explicit_socket) {
    ctx = connect_agent_path(explicit_socket);
  } else {
    char home[PLATFORM_MAX_PATH_LENGTH];
    char path[PLATFORM_MAX_PATH_LENGTH];
    if (openpgp_gnupg_home(home, sizeof(home)) != ASCIICHAT_OK)
      return NULL;
#ifdef _WIN32
    // Modern Gpg4win places S.gpg-agent in %LOCALAPPDATA%\gnupg rather than
    // %APPDATA%\gnupg, so probe the Windows runtime location first when
    // GNUPGHOME is not explicitly set.
    const char *configured_home = SAFE_GETENV("GNUPGHOME");
    if (!configured_home || !*configured_home) {
      ctx = connect_windows_agent_runtime(home);
    }
    if (!ctx) {
      int n = safe_snprintf(path, sizeof(path), "%s/S.gpg-agent", home);
      if (n >= 0 && (size_t)n < sizeof(path))
        ctx = connect_agent_path(path);
    }
    if (!ctx && configured_home && *configured_home)
      ctx = connect_windows_agent_runtime(home);
#else
    int n = safe_snprintf(path, sizeof(path), "%s/S.gpg-agent", home);
    if (n >= 0 && (size_t)n < sizeof(path))
      ctx = connect_agent_path(path);
    if (!ctx) {
      char canonical[PLATFORM_MAX_PATH_LENGTH];
      const char *resolved = realpath(home, canonical);
      char suffix[27];
      gnupg_socket_suffix(resolved ? resolved : home, 15, suffix);
      const char *locations[] = {"/run", "/var/run", "/run/gnupg",
                                 "/var/run/gnupg"};
      const char *configured_home = SAFE_GETENV("GNUPGHOME");
      const char *subdir = configured_home && *configured_home ? suffix : "";
      const char *user_home = platform_get_home_dir();
      if (*subdir && user_home) {
        char default_home[PLATFORM_MAX_PATH_LENGTH];
        int length = safe_snprintf(default_home, sizeof(default_home),
                                   "%s/.gnupg", user_home);
        if (length > 0 && (size_t)length < sizeof(default_home) &&
            realpath(default_home, path) &&
            strcmp(resolved ? resolved : home, path) == 0)
          subdir = "";
      }
      for (size_t index = 0; index < ARRAY_SIZE(locations); index++) {
        n = safe_snprintf(path, sizeof(path),
                          "%s/user/%lu/gnupg/%s%sS.gpg-agent", locations[index],
                          (unsigned long)getuid(), subdir, *subdir ? "/" : "");
        if (n >= 0 && (size_t)n < sizeof(path))
          ctx = connect_agent_path(path);
        if (ctx)
          break;
      }
      if (!ctx)
        ctx = connect_configured_agent(home);
    }
#endif
  }
  if (!ctx) {
    SET_ERRNO(ERROR_NOT_FOUND, "Cannot connect to the GnuPG agent socket");
    return NULL;
  }
  defer_named(release_ctx, assuan_release(ctx));

  if (send_agent_session(ctx) != ASCIICHAT_OK) {
    return NULL;
  }

  gpg_agent_t *agent = SAFE_CALLOC(1, sizeof(*agent), gpg_agent_t *);
  if (!agent) {
    SET_ERRNO(ERROR_MEMORY, "Failed to allocate GnuPG agent handle");
    return NULL;
  }

  agent->ctx = ctx;
  defer_cancel(release_ctx);
  log_debug("Connected to GPG agent successfully");
  return agent;
}

static bool gpg_agent_try_launch(void) {
  // Never spawn a system gpg-agent when the caller explicitly pinned a socket.
  const char *explicit_socket = SAFE_GETENV("ASCII_CHAT_GPG_AGENT_SOCKET");
  if (explicit_socket && *explicit_socket) {
    return false;
  }

  char home[PLATFORM_MAX_PATH_LENGTH];
  if (openpgp_gnupg_home(home, sizeof(home)) != ASCIICHAT_OK) {
    return false;
  }

#ifdef _WIN32
  // Prefer native Gpg4win gpgconf.exe over PATH (which may resolve to MSYS2
  // gpgconf that mangles Windows drive paths).
  static const char *const candidates[] = {
      "C:\\Program Files (x86)\\GnuPG\\bin\\gpgconf.exe",
      "C:\\Program Files\\GnuPG\\bin\\gpgconf.exe",
      "gpgconf",
  };
  for (size_t i = 0; i < ARRAY_SIZE(candidates); ++i) {
    if (i < 2 && !platform_is_regular_file(candidates[i])) {
      continue;
    }
    const char *argv[] = {candidates[i], "--homedir", home,
                          "--launch",    "gpg-agent", NULL};
    if (platform_execute_subprocess(argv[0], argv, NULL, 0, NULL, NULL) == 0) {
      log_debug("Launched gpg-agent via %s for homedir %s", candidates[i],
                home);
      return true;
    }
  }
  return false;
#else
  const char *argv[] = {"gpgconf",  "--homedir", home,
                        "--launch", "gpg-agent", NULL};
  if (platform_execute_subprocess(argv[0], argv, NULL, 0, NULL, NULL) == 0) {
    log_debug("Launched gpg-agent via gpgconf for homedir %s", home);
    return true;
  }
  return false;
#endif
}

gpg_agent_t *gpg_agent_connect_or_launch(void) {
  asciichat_errno_scope_t first_try = errno_scope_begin();
  gpg_agent_t *agent = gpg_agent_connect();
  if (agent) {
    errno_scope_end(first_try, ASCIICHAT_ERRNO_DISMISSED);
    return agent;
  }
  errno_scope_end(first_try, ASCIICHAT_ERRNO_DISMISSED);

  if (!gpg_agent_try_launch()) {
    SET_ERRNO(ERROR_NOT_FOUND, "Cannot connect to or launch gpg-agent");
    return NULL;
  }

  // Wait briefly for the freshly launched gpg-agent socket to become ready.
  for (int attempt = 0; attempt < 10; ++attempt) {
    asciichat_errno_scope_t retry = errno_scope_begin();
    agent = gpg_agent_connect();
    if (agent) {
      errno_scope_end(retry, ASCIICHAT_ERRNO_DISMISSED);
      return agent;
    }
    errno_scope_end(retry, ASCIICHAT_ERRNO_DISMISSED);
    platform_sleep_us(100000); // 100ms
  }

  SET_ERRNO(ERROR_NOT_FOUND,
            "Launched gpg-agent but could not connect to its socket");
  return NULL;
}

void gpg_agent_disconnect(gpg_agent_t *agent) {
  if (!agent) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Invalid GnuPG agent handle");
    return;
  }
  if (agent->ctx) {
    assuan_release(agent->ctx);
    agent->ctx = NULL;
  }
  SAFE_FREE(agent);
}

asciichat_error_t gpg_agent_sign(gpg_agent_t *agent, const char *keygrip,
                                 const uint8_t *message, size_t message_len,
                                 uint8_t *signature_out,
                                 size_t *signature_len_out) {
  if (!agent || !agent->ctx || !keygrip || strlen(keygrip) != 40 ||
      strspn(keygrip, "0123456789abcdefABCDEF") != 40 || !message ||
      !message_len || !signature_out || !signature_len_out)
    return SET_ERRNO(
        ERROR_INVALID_PARAM,
        "Invalid GnuPG agent, keygrip, message, or signature output");

  // 1. Set the key to use (SIGKEY command)
  char sigkey_cmd[CRYPTO_GPG_AGENT_SIGKEY_CMD_BUFFER_SIZE];
  safe_snprintf(sigkey_cmd, sizeof(sigkey_cmd), "SIGKEY %s", keygrip);
  gpg_error_t err = assuan_transact(agent->ctx, sigkey_cmd, NULL, NULL, NULL,
                                    NULL, NULL, NULL);
  if (err != 0) {
    return SET_ERRNO(ERROR_CRYPTO, "SIGKEY failed: %s", gpg_strerror(err));
  }

  // 2. For EdDSA/Ed25519, GPG agent requires SETHASH with SHA512 (algo 10)
  uint8_t hash[crypto_hash_sha512_BYTES];
  crypto_hash_sha512(hash, message, message_len);

  char sethash_cmd[CRYPTO_GPG_AGENT_SETHASH_CMD_BUFFER_SIZE];
  int offset = safe_snprintf(sethash_cmd, sizeof(sethash_cmd), "SETHASH 10 ");
  for (size_t i = 0; i < crypto_hash_sha512_BYTES; i++) {
    offset +=
        safe_snprintf(sethash_cmd + offset,
                      sizeof(sethash_cmd) - (size_t)offset, "%02X", hash[i]);
  }

  log_debug("Sending SETHASH command with SHA512 hash");
  err = assuan_transact(agent->ctx, sethash_cmd, NULL, NULL, NULL, NULL, NULL,
                        NULL);
  if (err != 0) {
    return SET_ERRNO(ERROR_CRYPTO, "SETHASH failed: %s", gpg_strerror(err));
  }

  // 3. Request signature using PKSIGN
  pksign_data_buffer_t data_buf = {0};
  closure(pksign_data_cb, gpg_error_t,
          (void *opaque, const void *buffer, size_t length), (ref(data_buf)), {
            (void)opaque;
            if (!buffer || length == 0) {
              return 0;
            }
            if (length > sizeof(data_buf.data) - data_buf.len) {
              data_buf.overflow = true;
              return gpg_error(GPG_ERR_BUFFER_TOO_SHORT);
            }
            memcpy(data_buf.data + data_buf.len, buffer, length);
            data_buf.len += length;
            return 0;
          });
  err = assuan_transact(agent->ctx, "PKSIGN", pksign_data_cb, NULL, NULL, NULL,
                        NULL, NULL);
  if (err != 0) {
    if (data_buf.overflow) {
      return SET_ERRNO(ERROR_CRYPTO,
                       "GPG agent signature response exceeds buffer");
    }
    return SET_ERRNO(ERROR_CRYPTO, "GnuPG agent rejected signing: %s",
                     gpg_strerror(err));
  }

  if (data_buf.len == 0) {
    return SET_ERRNO(ERROR_INVALID_SIGNATURE,
                     "GnuPG agent returned no signature data");
  }

  uint8_t parsed[ED25519_SIGNATURE_SIZE];
  asciichat_error_t parse_rc =
      gpg_parse_ed25519_sig_sexp(data_buf.data, data_buf.len, parsed);
  if (parse_rc != ASCIICHAT_OK) {
    return parse_rc;
  }

  memcpy(signature_out, parsed, ED25519_SIGNATURE_SIZE);
  *signature_len_out = ED25519_SIGNATURE_SIZE;
  return ASCIICHAT_OK;
}

bool gpg_agent_is_available(void) {
  gpg_agent_t *agent = gpg_agent_connect();
  if (!agent) {
    return false;
  }
  gpg_agent_disconnect(agent);
  return true;
}

bool gpg_agent_has_key(const char *keygrip) {
  if (!keygrip || strlen(keygrip) != 40 ||
      strspn(keygrip, "0123456789abcdefABCDEF") != 40) {
    return false;
  }

  gpg_agent_t *agent = gpg_agent_connect_or_launch();
  if (!agent) {
    return false;
  }
  defer(gpg_agent_disconnect(agent));

  char cmd[64];
  safe_snprintf(cmd, sizeof(cmd), "HAVEKEY %s", keygrip);
  gpg_error_t err =
      assuan_transact(agent->ctx, cmd, NULL, NULL, NULL, NULL, NULL, NULL);
  return err == 0;
}

/** @} */
