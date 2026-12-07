/**
 * @file
 * @ingroup crypto
 * @brief GPG agent connection and communication implementation
 */

/**
 * @weakgroup crypto
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define CRYPTO_GPG_AGENT_SIGKEY_CMD_BUFFER_SIZE 128
#define CRYPTO_GPG_AGENT_SETHASH_CMD_BUFFER_SIZE 256

#include "rnp_backend.h"
#include <ascii-chat/common.h>
#include <ascii-chat/crypto/gpg/agent.h>
#include <ascii-chat/crypto/keys.h>
#include <ascii-chat/crypto/sha1.h>
#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/util/string.h>
#include <libplatform/filesystem.h>
#include <libplatform/socket.h>

#include <libplatform/system.h>

#include <ctype.h>
#include <errno.h>
#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#else
#include <windows.h>
#endif

// Maximum response size from gpg-agent
#define GPG_AGENT_MAX_RESPONSE 8192

/**
 * Read a line from gpg-agent (Assuan protocol)
 * Returns: 0 on success, -1 on error
 */
static int read_agent_line(socket_t pipe, char *buf, size_t buf_size,
                           size_t *line_len) {
  size_t pos = 0;
  while (pos < buf_size - 1) {
    char c;
    ssize_t n = socket_recv(pipe, &c, 1, 0);
    if (n <= 0) {
      if (n == 0) {
        log_error("GPG agent connection closed");
      } else {
        log_error("Error reading from GPG agent");
      }
      return -1;
    }

    if (c == '\n') {
      buf[pos] = '\0';
      if (line_len)
        *line_len = pos;
      return 0;
    }

    buf[pos++] = c;
  }

  log_error("GPG agent response too long");
  return -1;
}

/**
 * Send a command to gpg-agent
 */
static int send_agent_command(socket_t pipe, const char *command) {
  size_t len = strlen(command);
  char *cmd_with_newline;
  cmd_with_newline = SAFE_MALLOC(len + 2, char *);
  if (!cmd_with_newline) {
    log_error("Failed to allocate memory for command");
    return -1;
  }

  memcpy(cmd_with_newline, command, len);
  cmd_with_newline[len] = '\n';
  cmd_with_newline[len + 1] = '\0';

  ssize_t sent = socket_send(pipe, cmd_with_newline, len + 1, 0);
  SAFE_FREE(cmd_with_newline);

  if (sent != (ssize_t)(len + 1)) {
    log_error("Failed to send command to GPG agent");
    return -1;
  }

  return 0;
}

/**
 * Check if response is OK
 */
static bool is_ok_response(const char *line) {
  return strncmp(line, "OK", 2) == 0;
}

static socket_t connect_agent_path(const char *path) {
#ifdef _WIN32
  /* GnuPG's native Windows Assuan endpoint is a file containing a decimal
   * loopback port, a newline, and a 16-byte authentication nonce. */
  wchar_t wide[PLATFORM_MAX_PATH_LENGTH];
  if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide,
                           PLATFORM_MAX_PATH_LENGTH))
    return INVALID_SOCKET_VALUE;
  FILE *file = NULL;
  if (_wfopen_s(&file, wide, L"rb") != 0 || !file)
    return INVALID_SOCKET_VALUE;
  char port_text[16];
  uint8_t nonce[16];
  bool found = fgets(port_text, sizeof(port_text), file) &&
               fread(nonce, 1, sizeof(nonce), file) == sizeof(nonce);
  fclose(file);
  if (!found)
    return INVALID_SOCKET_VALUE;
  char *end = NULL;
  unsigned long port = strtoul(port_text, &end, 10);
  if (!port || port > UINT16_MAX || end == port_text ||
      (*end != '\n' && *end != '\r'))
    return INVALID_SOCKET_VALUE;
  struct sockaddr_in address = {0};
  address.sin_family = AF_INET;
  address.sin_port = htons((uint16_t)port);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socket_t socket = socket_create("gnupg_agent", AF_INET, SOCK_STREAM, 0);
#else
  struct sockaddr_un address = {0};
  if (strlen(path) >= sizeof(address.sun_path))
    return INVALID_SOCKET_VALUE;
  address.sun_family = AF_UNIX;
  memcpy(address.sun_path, path, strlen(path) + 1);
  socket_t socket = socket_create("gnupg_agent", AF_UNIX, SOCK_STREAM, 0);
#endif
  if (socket == INVALID_SOCKET_VALUE)
    return socket;
  if (socket_connect(socket, (const struct sockaddr *)&address, sizeof(address))
#ifdef _WIN32
      || socket_send(socket, nonce, sizeof(nonce), 0) != sizeof(nonce)
#endif
  ) {
    socket_close(socket);
    return INVALID_SOCKET_VALUE;
  }
  return socket;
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

static socket_t connect_windows_agent_runtime(const char *home) {
  const char *roaming = SAFE_GETENV("APPDATA");
  char normalized[PLATFORM_MAX_PATH_LENGTH];
  if (!normalize_windows_agent_home(home, normalized))
    return INVALID_SOCKET_VALUE;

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
    return INVALID_SOCKET_VALUE;
  char path[PLATFORM_MAX_PATH_LENGTH];
  len = safe_snprintf(path, sizeof(path), "%s/gnupg/%s%sS.gpg-agent", local,
                      subdir, *subdir ? "/" : "");
  if (len < 0 || (size_t)len >= sizeof(path))
    return INVALID_SOCKET_VALUE;
  return connect_agent_path(path);
}
#endif

intptr_t gpg_agent_connect(void) {
  const char *explicit_socket = SAFE_GETENV("ASCII_CHAT_GPG_AGENT_SOCKET");
  socket_t pipe = INVALID_SOCKET_VALUE;
  if (explicit_socket && *explicit_socket) {
    pipe = connect_agent_path(explicit_socket);
  } else {
    char home[PLATFORM_MAX_PATH_LENGTH];
    char path[PLATFORM_MAX_PATH_LENGTH];
    if (openpgp_gnupg_home(home, sizeof(home)) != ASCIICHAT_OK)
      return -1;
    int n = safe_snprintf(path, sizeof(path), "%s/S.gpg-agent", home);
    if (n >= 0 && (size_t)n < sizeof(path))
      pipe = connect_agent_path(path);

#ifdef _WIN32
    if (pipe == INVALID_SOCKET_VALUE)
      pipe = connect_windows_agent_runtime(home);
#else
    if (pipe == INVALID_SOCKET_VALUE) {
      char canonical[PLATFORM_MAX_PATH_LENGTH];
      const char *resolved = realpath(home, canonical);
      char suffix[27];
      gnupg_socket_suffix(resolved ? resolved : home, 15, suffix);
      char run[64];
      safe_snprintf(run, sizeof(run), "/run/user/%lu", (unsigned long)getuid());
      char alt_run[64];
      safe_snprintf(alt_run, sizeof(alt_run), "/var/run/user/%lu",
                    (unsigned long)getuid());
      const char *locations[] = {run, alt_run};
      const char *configured_home = SAFE_GETENV("GNUPGHOME");
      const char *subdir = configured_home && *configured_home ? suffix : "";
      for (size_t index = 0; index < sizeof(locations) / sizeof(*locations);
           index++) {
        n = safe_snprintf(path, sizeof(path), "%s/gnupg/%s%sS.gpg-agent",
                          locations[index], subdir, *subdir ? "/" : "");
        if (n >= 0 && (size_t)n < sizeof(path))
          pipe = connect_agent_path(path);
        if (pipe != INVALID_SOCKET_VALUE)
          break;
      }
    }
#endif
  }
  if (pipe == INVALID_SOCKET_VALUE) {
    SET_ERRNO(ERROR_NOT_FOUND, "Cannot connect to the GnuPG agent socket");
    return -1;
  }

  // Read initial greeting
  char response[GPG_AGENT_MAX_RESPONSE];
  if (read_agent_line(pipe, response, sizeof(response), NULL) != 0) {
    log_error("Failed to read GPG agent greeting");
    socket_close(pipe);
    return -1;
  }

  if (!is_ok_response(response)) {
    log_error("Unexpected GPG agent greeting: %s", response);
    socket_close(pipe);
    return -1;
  }

  log_debug("Connected to GPG agent successfully");

  return (intptr_t)pipe;
}

void gpg_agent_disconnect(intptr_t handle_as_int) {
  if (handle_as_int < 0) {
    SET_ERRNO(ERROR_INVALID_PARAM, "Invalid GnuPG agent socket");
    return;
  }
  socket_close((socket_t)handle_as_int);
}

asciichat_error_t gpg_agent_sign(intptr_t handle_as_int, const char *keygrip,
                                 const uint8_t *message, size_t message_len,
                                 uint8_t *signature_out,
                                 size_t *signature_len_out) {
  if (handle_as_int < 0 || !keygrip || strlen(keygrip) != 40 ||
      strspn(keygrip, "0123456789abcdefABCDEF") != 40 || !message ||
      !message_len || !signature_out || !signature_len_out)
    return SET_ERRNO(
        ERROR_INVALID_PARAM,
        "Invalid GnuPG socket, keygrip, message, or signature output");

  socket_t handle = (socket_t)handle_as_int;
  char response[GPG_AGENT_MAX_RESPONSE];

  // 1. Set the key to use (SIGKEY command)
  char sigkey_cmd[CRYPTO_GPG_AGENT_SIGKEY_CMD_BUFFER_SIZE];
  safe_snprintf(sigkey_cmd, sizeof(sigkey_cmd), "SIGKEY %s", keygrip);
  if (send_agent_command(handle, sigkey_cmd) != 0) {
    return SET_ERRNO(ERROR_CRYPTO, "Failed to send SIGKEY command");
  }

  if (read_agent_line(handle, response, sizeof(response), NULL) != 0) {
    return SET_ERRNO(ERROR_CRYPTO, "Failed to read SIGKEY response");
  }

  if (!is_ok_response(response)) {
    return SET_ERRNO(ERROR_CRYPTO, "SIGKEY failed: %s", response);
  }

  // 2. For EdDSA/Ed25519, GPG agent requires SETHASH with a hash algorithm
  // GPG agent doesn't support --inquire for SETHASH - the command syntax is:
  //   SETHASH (--hash=<name>)|(<algonumber>) <hexstring>
  // For Ed25519, we hash the message with SHA512 (algo 10) first

  // Hash the message with SHA512 using libsodium
  uint8_t hash[crypto_hash_sha512_BYTES];
  crypto_hash_sha512(hash, message, message_len);

  // Build SETHASH command with SHA512 hash (algo 10)
  // Format: "SETHASH 10 <128 hex chars for 64-byte SHA512 hash>"
  char sethash_cmd[CRYPTO_GPG_AGENT_SETHASH_CMD_BUFFER_SIZE];
  int offset = safe_snprintf(sethash_cmd, sizeof(sethash_cmd), "SETHASH 10 ");
  for (size_t i = 0; i < crypto_hash_sha512_BYTES; i++) {
    offset +=
        safe_snprintf(sethash_cmd + offset,
                      sizeof(sethash_cmd) - (size_t)offset, "%02X", hash[i]);
  }

  log_debug("Sending SETHASH command with SHA512 hash");
  if (send_agent_command(handle, sethash_cmd) != 0) {
    return SET_ERRNO(ERROR_CRYPTO, "Failed to send SETHASH command");
  }

  // Read SETHASH response
  if (read_agent_line(handle, response, sizeof(response), NULL) != 0) {
    return SET_ERRNO(ERROR_CRYPTO, "Failed to read SETHASH response");
  }

  if (!is_ok_response(response)) {
    return SET_ERRNO(ERROR_CRYPTO, "SETHASH failed: %s", response);
  }

  // 3. Request signature using PKSIGN
  if (send_agent_command(handle, "PKSIGN") != 0) {
    return SET_ERRNO(ERROR_CRYPTO, "Failed to send PKSIGN command");
  }

  // Read status lines before the signature data. ERR ends the command.
  bool found_data = false;
  size_t response_len = 0;
  for (int attempts = 0; attempts < 20; attempts++) {
    if (read_agent_line(handle, response, sizeof(response), &response_len) !=
        0) {
      return SET_ERRNO(ERROR_CRYPTO, "Failed to read PKSIGN response");
    }

    log_debug("PKSIGN response line %d (%zu bytes)", attempts + 1,
              response_len);

    // Skip status lines (S INQUIRE_MAXLEN, etc)
    if (response[0] == 'S' && response[1] == ' ') {
      log_debug("Skipping PKSIGN status line: %s", response);
      continue;
    }

    if (strncmp(response, "ERR", 3) == 0)
      return SET_ERRNO(ERROR_CRYPTO, "GnuPG agent rejected signing: %s",
                       response);

    // Check if it's a data line (D followed by space)
    if (response[0] == 'D' && response[1] == ' ') {
      log_debug("Found signature data line");
      found_data = true;
      break;
    }

    // Check for OK (success without data would be unexpected)
    if (strncmp(response, "OK", 2) == 0) {
      return SET_ERRNO(ERROR_INVALID_SIGNATURE,
                       "GnuPG agent returned no signature data");
    }

    // Check if GPG agent is sending another INQUIRE (shouldn't happen)
    if (strncmp(response, "INQUIRE", 7) == 0) {
      return SET_ERRNO(ERROR_CRYPTO, "Unexpected INQUIRE after PKSIGN: %s",
                       response);
    }

    // Unknown response type
    log_warn("Unexpected PKSIGN response (attempt %d): %s", attempts + 1,
             response);
  }

  if (!found_data) {
    return SET_ERRNO(ERROR_CRYPTO,
                     "Expected D line from PKSIGN after %d attempts", 20);
  }

  // Assuan escapes binary bytes as %HH. Decode before reading canonical
  // S-expression fields.
  uint8_t decoded[GPG_AGENT_MAX_RESPONSE];
  size_t decoded_len = 0;
  for (size_t input = 2; input < response_len; ++input) {
    if (decoded_len == sizeof(decoded)) {
      return SET_ERRNO(ERROR_CRYPTO,
                       "GPG agent signature response exceeds buffer");
    }
    if (response[input] == '%') {
      if (response_len - input < 3 ||
          !isxdigit((unsigned char)response[input + 1]) ||
          !isxdigit((unsigned char)response[input + 2])) {
        return SET_ERRNO(ERROR_CRYPTO,
                         "Invalid percent escape in GPG agent signature");
      }
      char hex[3] = {response[input + 1], response[input + 2], 0};
      decoded[decoded_len++] = (uint8_t)strtoul(hex, NULL, 16);
      input += 2;
    } else {
      decoded[decoded_len++] = (uint8_t)response[input];
    }
  }
  static const char prefix[] = "(7:sig-val(5:eddsa(1:r32:";
  static const char separator[] = ")(1:s32:";
  static const char suffix[] = ")))";
  const size_t prefix_len = sizeof(prefix) - 1;
  const size_t separator_len = sizeof(separator) - 1;
  const size_t expected_len =
      prefix_len + 32 + separator_len + 32 + sizeof(suffix) - 1;
  if (decoded_len != expected_len || memcmp(decoded, prefix, prefix_len) != 0 ||
      memcmp(decoded + prefix_len + 32, separator, separator_len) != 0 ||
      memcmp(decoded + expected_len - (sizeof(suffix) - 1), suffix,
             sizeof(suffix) - 1) != 0) {
    return SET_ERRNO(ERROR_CRYPTO,
                     "Invalid Ed25519 signature S-expression from GPG agent");
  }
  // Read final OK
  if (read_agent_line(handle, response, sizeof(response), &response_len) != 0) {
    return SET_ERRNO(ERROR_CRYPTO, "Failed to read final PKSIGN response");
  }

  if (!is_ok_response(response)) {
    return SET_ERRNO(ERROR_CRYPTO, "PKSIGN final response not OK: %s",
                     response);
  }

  memcpy(signature_out, decoded + prefix_len, ED25519_SIGNATURE_PART_SIZE);
  memcpy(signature_out + ED25519_SIGNATURE_PART_SIZE,
         decoded + prefix_len + 32 + separator_len,
         ED25519_SIGNATURE_PART_SIZE);
  *signature_len_out = ED25519_SIGNATURE_SIZE;

  return ASCIICHAT_OK;
}

bool gpg_agent_is_available(void) {
  intptr_t sock = gpg_agent_connect();
  if (sock < 0) {
    return false;
  }
  gpg_agent_disconnect(sock);
  return true;
}

/** @} */
