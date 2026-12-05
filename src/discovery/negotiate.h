/**
 * @file discovery/negotiate.h
 * @brief Host negotiation logic for discovery mode
 * @ingroup discovery
 *
 * Determines the initial native TCP role from local bootstrap observations.
 * Ongoing host recovery uses the shared measured handoff policy at ACDS.
 */

#pragma once

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define DISCOVERY_NEGOTIATE_HOST_ADDRESS_BUFFER_SIZE 64

#include "nat.h"
#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/discovery/session.h>
#include <libplatform/socket.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Negotiation state
 */
typedef enum {
  NEGOTIATE_STATE_INIT,          ///< Initial state
  NEGOTIATE_STATE_DETECTING_NAT, ///< Running NAT detection
  NEGOTIATE_STATE_WAITING_PEER,  ///< Waiting for peer's NAT quality
  NEGOTIATE_STATE_COMPARING,     ///< Comparing qualities
  NEGOTIATE_STATE_WE_HOST,       ///< We won, becoming host
  NEGOTIATE_STATE_THEY_HOST,     ///< They won, connecting as client
  NEGOTIATE_STATE_FAILED,        ///< Negotiation failed
  NEGOTIATE_STATE_COMPLETE       ///< Negotiation complete
} negotiate_state_t;

/**
 * @brief Host negotiation context
 */
typedef struct {
  // Session info
  uint8_t session_id[SESSION_ID_SIZE];
  uint8_t participant_id[SESSION_ID_SIZE];
  bool is_initiator; ///< Did we create this session?

  // NAT qualities
  nat_quality_t our_quality;  ///< Our NAT quality
  nat_quality_t peer_quality; ///< Peer's NAT quality (when received)
  bool peer_quality_received; ///< Have we received peer's quality?

  // State
  negotiate_state_t state;
  asciichat_error_t error;

  // Result
  bool we_are_host;                                                ///< True if we should become host
  char host_address[DISCOVERY_NEGOTIATE_HOST_ADDRESS_BUFFER_SIZE]; ///< Host's address (ours
                                                                   ///< if we_are_host)
  uint16_t host_port;                                              ///< Host's port
  uint8_t connection_type;                                         ///< acip_connection_type_t
  /**
   */
} negotiate_ctx_t;

/**
 * @brief negotiate ctx is intentionally a small, concrete record. Fields such
 * as `is_initiator`, `our_quality`, `peer_quality`, `peer_quality_received`
 * give callers the identity and current value they need. It is normally
 * borrowed from, or owned by, the surrounding subsystem—not independently
 * managed.
 * @brief Initialize negotiation context
 * @param ctx Context to initialize
 * @param session_id Session UUID
 * @param participant_id Our participant UUID
 * @param is_initiator True if we created the session
 */
void negotiate_init(negotiate_ctx_t *ctx, const uint8_t session_id[SESSION_ID_SIZE], const uint8_t participant_id[SESSION_ID_SIZE], bool is_initiator);

/**
 * @brief Determine negotiation result
 *
 * Called once bootstrap observations are available.
 * Sets we_are_host and related fields.
 *
 * @param ctx Negotiation context
 * @return ASCIICHAT_OK on success
 */
asciichat_error_t negotiate_determine_result(negotiate_ctx_t *ctx);

#ifdef __cplusplus
}
#endif
