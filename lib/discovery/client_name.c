/**
 * @file
 * @ingroup acds_strings
 */

/**
 * @weakgroup acds_strings
 * @{
 */

#include <ascii-chat/discovery/nouns.h>
#include <ascii-chat/network/client.h>
#include <ascii-chat/uthash.h>
#include <ascii-chat/util/random.h>
#include <stdio.h>
#include <string.h>

/**
 * @brief Generate a unique client name from the nouns wordlist
 *
 * Caller MUST hold write lock on g_client_manager_rwlock before calling.
 * This function iterates the existing clients hash to check for duplicate
 * names. Returns the full display name format (noun.counter (transport:port)).
 */
int generate_client_name(char *buffer, size_t buffer_size,
                         void *existing_clients_hash, int port, bool is_tcp) {
  if (!buffer || buffer_size < 1 || !nouns_count) {
    return -1;
  }

  const uint64_t stream = ascii_random_stream(UINT64_C(0x434c49454e544e));
  const uint64_t endpoint = ((uint64_t)(uint32_t)port << 1U) | (uint64_t)is_tcp;
  uint32_t noun_idx = ascii_random_at(stream, endpoint) % (uint32_t)nouns_count;
  const char *noun = nouns[noun_idx];

  if (!noun) {
    return -1;
  }

  const char *transport_name = is_tcp ? "tcp" : "webrtc";

  // Try to generate a unique name by appending a counter
  // Format: "noun.0 (tcp:48036)", "noun.1 (webrtc:52441)", etc.
  for (int counter = 0; counter < 100; counter++) {
    int written = snprintf(buffer, buffer_size, "%s.%d (%s:%d)", noun, counter,
                           transport_name, port);
    if (written < 0 || (size_t)written >= buffer_size) {
      return -1; // Buffer too small
    }

    // Check if this name already exists in the clients hash
    client_info_t *client, *tmp;
    int found = 0;

    HASH_ITER(hh, (client_info_t *)existing_clients_hash, client, tmp) {
      if (strcmp(client->display_name, buffer) == 0) {
        found = 1;
        break;
      }
    }

    if (!found) {
      // Name is unique, return it
      return 0;
    }
  }

  // Couldn't find a unique name after 100 tries
  // Fall back to numeric-only name as last resort
  snprintf(buffer, buffer_size, "client_%u (%s:%d)",
           ascii_random_at(stream, endpoint ^ UINT64_MAX) % 10000U,
           transport_name, port);
  return 0;
}

/** @} */
