/**
 * @file
 * @ingroup webrtc
 */

/**
 * @weakgroup webrtc
 * @{
 */

#include <ascii-chat/network/webrtc/config.h>
#include <ascii-chat/util/string.h>
#include <libplatform/compiler.h>
#include <libplatform/system.h>
#include <libplatform/terminal.h>
#include <options/options.h>
#include <string.h>

asciichat_error_t
webrtc_turn_servers_parse(const char *csv_urls, const char *username,
                          const char *credential, turn_server_t *servers,
                          size_t capacity, size_t *count_out) {
  if (!csv_urls || !username || !credential || !servers || !count_out ||
      capacity == 0)
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid TURN server configuration");

  *count_out = 0;
  if (!csv_urls[0] || !username[0] || !credential[0])
    return ASCIICHAT_OK;

  char copy[OPTIONS_BUFF_SIZE];
  SAFE_STRNCPY(copy, csv_urls, sizeof(copy));
  char *saveptr = NULL;
  char *token = platform_strtok_r(copy, ",", &saveptr);
  while (token && *count_out < capacity) {
    while (*token == ' ' || *token == '\t')
      token++;
    size_t len = strlen(token);
    while (len && (token[len - 1] == ' ' || token[len - 1] == '\t'))
      token[--len] = '\0';
    if (len >= sizeof(servers[*count_out].url))
      return SET_ERRNO(ERROR_INVALID_PARAM, "TURN URL is too long");
    if (len) {
      turn_server_t *server = &servers[*count_out];
      server->url_len = (uint8_t)len;
      SAFE_STRNCPY(server->url, token, sizeof(server->url));
      /* The full credentials are supplied separately to the peer manager.
       * Keep these fixed-width wire fields terminated even when they cannot
       * hold that full username (for example, a TURN REST username). */
      size_t username_len = strlen(username);
      if (username_len >= sizeof(server->username))
        username_len = sizeof(server->username) - 1;
      memcpy(server->username, username, username_len);
      server->username[username_len] = '\0';
      server->username_len = (uint8_t)strlen(server->username);
      size_t credential_len = strlen(credential);
      if (credential_len >= sizeof(server->credential))
        credential_len = sizeof(server->credential) - 1;
      memcpy(server->credential, credential, credential_len);
      server->credential[credential_len] = '\0';
      server->credential_len = (uint8_t)strlen(server->credential);
      (*count_out)++;
    }
    token = platform_strtok_r(NULL, ",", &saveptr);
  }
  return ASCIICHAT_OK;
}

/** @} */
