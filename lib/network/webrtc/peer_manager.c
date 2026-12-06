/**
 * @file
 * @ingroup webrtc
 * @brief WebRTC peer connection manager implementation
 *
 * Implements WebRTC peer connection management for session participants.
 * Handles role-based SDP exchange (creator accepts offers, joiner initiates)
 * and integrates WebRTC DataChannels with ACIP transport layer.
 *
 * @author Zachary Fogg <me@zfo.gg>
 * @date January 2026
 */

/**
 * @weakgroup webrtc
 * @{
 */

/* Storage capacities in elements; text buffers include the terminating NUL. */
#define NETWORK_WEBRTC_PEER_MANAGER_REMOTE_ICE_UFRAG_BUFFER_SIZE 257
#define NETWORK_WEBRTC_PEER_MANAGER_INCOMING_ICE_UFRAG_BUFFER_SIZE 257
#define NETWORK_WEBRTC_PEER_MANAGER_HEX_BUFFER_SIZE 64
#define NETWORK_WEBRTC_PEER_MANAGER_ASCII_BUFFER_SIZE 20

#include <ascii-chat/crypto/sizes.h>
#include <ascii-chat/log/log.h>
#include <ascii-chat/network/acip/security.h>
#include <ascii-chat/network/acip/transport.h>
#include <ascii-chat/network/webrtc/peer_manager.h>
#include <ascii-chat/uthash.h>
#include <ascii-chat/util/endian.h>
#include <ascii-chat/util/time.h>
#include <libplatform/mutex.h>
#include <libplatform/system.h>
#include <libplatform/thread.h>
#include <options/options.h>
#include <string.h>

/**
 * @brief webrtc peer manager is intentionally a small, concrete record. Fields
 * such as `role`, `config`, `signaling`, `peers` give callers the identity and
 * current value they need. It is normally borrowed from, or owned by, the
 * surrounding subsystem—not independently managed.
 * @brief Hash-table record for one negotiated WebRTC participant
 *
 * The record is keyed by `participant_id` and owns the peer's libdatachannel
 * objects, security handoff, pending transport, and signaling state.  The
 * manager protects records with `peers_mutex`; callbacks receive the record
 * as their user pointer and it is freed only after the peer is removed.
 */
typedef struct {
  uint8_t
      participant_id[SESSION_ID_SIZE]; ///< Remote participant UUID (hash key)
  uint8_t session_id[SESSION_ID_SIZE]; ///< Session UUID
  webrtc_peer_connection_t *pc;        ///< WebRTC peer connection
  webrtc_data_channel_t *dc;           ///< WebRTC data channel
  acip_security_t *security; ///< Owned until transferred to the transport
  atomic_t security_ready;
  atomic_t handshake_started_ns;
  atomic_ptr_t pending_transport; ///< Owned until authenticated and handed to
                                  ///< the application
  bool is_connected;              ///< DataChannel opened
  bool remote_sdp_attempted; ///< A remote description was applied or attempted
  bool remote_description_set; ///< libdatachannel has installed the remote SDP
                               ///< and ICE transport
  char remote_ice_ufrag
      [NETWORK_WEBRTC_PEER_MANAGER_REMOTE_ICE_UFRAG_BUFFER_SIZE]; ///< ICE
                                                                  ///< generation
                                                                  ///< currently
                                                                  ///< installed
                                                                  ///< on this
                                                                  ///< peer
  bool gathering_timeout_reported; ///< ICE gathering timed out while trickle
                                   ///< candidates may still connect
  struct webrtc_peer_manager *manager; ///< Back-reference to manager
  UT_hash_handle hh;                   ///< uthash handle
  /**
   */
} peer_entry_t;

/**
 * @brief Hash-table record for one negotiated WebRTC participant
 */
typedef struct pending_ice_candidate {
  uint8_t participant_id[SESSION_ID_SIZE];
  char *candidate;
  char *mid;
  struct pending_ice_candidate *next;
} pending_ice_candidate_t;

/**
 * @brief For pending ice candidate, this is the live record that ties
 * `candidate`, `mid`, `next` together. The owning code creates it, updates it
 * while work is active, and releases its handles and pointed-to storage before
 * freeing the record.
 * @brief WebRTC peer manager structure
 */
typedef struct webrtc_peer_manager {
  webrtc_peer_role_t role;                ///< Session role
  webrtc_peer_manager_config_t config;    ///< Manager configuration
  webrtc_signaling_callbacks_t signaling; ///< Signaling callbacks
  peer_entry_t *peers;                    ///< Hash table of peer connections
  mutex_t peers_mutex;                    ///< Protect peers hash table
  mutex_t signaling_mutex; ///< Serialize SDP and ICE updates for each peer
  pending_ice_candidate_t
      *pending_ice; ///< ICE delivered before the peer's remote SDP
  size_t pending_ice_count;
  thread_id_t
      owner_thread; ///< Thread responsible for delivering ready transports
} webrtc_peer_manager_t;

#define MAX_PENDING_ICE_CANDIDATES 64

static void free_pending_ice_candidate(pending_ice_candidate_t *candidate) {
  if (!candidate) {
    return;
  }
  SAFE_FREE(candidate->candidate);
  SAFE_FREE(candidate->mid);
  SAFE_FREE(candidate);
}

static asciichat_error_t
queue_pending_ice_candidate(webrtc_peer_manager_t *manager,
                            const uint8_t participant_id[SESSION_ID_SIZE],
                            const char *candidate, const char *mid) {
  if (manager->pending_ice_count >= MAX_PENDING_ICE_CANDIDATES) {
    return SET_ERRNO(ERROR_NETWORK,
                     "Too many ICE candidates arrived before remote SDP");
  }

  pending_ice_candidate_t *pending =
      SAFE_CALLOC(1, sizeof(*pending), pending_ice_candidate_t *);
  if (!pending) {
    return SET_ERRNO(ERROR_MEMORY, "Failed to queue early ICE candidate");
  }
  memcpy(pending->participant_id, participant_id,
         sizeof(pending->participant_id));
  SAFE_STRDUP(pending->candidate, candidate);
  SAFE_STRDUP(pending->mid, mid);
  if (!pending->candidate || !pending->mid) {
    free_pending_ice_candidate(pending);
    return SET_ERRNO(ERROR_MEMORY, "Failed to copy early ICE candidate");
  }

  pending_ice_candidate_t **tail = &manager->pending_ice;
  while (*tail) {
    tail = &(*tail)->next;
  }
  *tail = pending;
  manager->pending_ice_count++;
  return ASCIICHAT_OK;
}

static asciichat_error_t
apply_pending_ice_candidates(webrtc_peer_manager_t *manager,
                             peer_entry_t *peer) {
  pending_ice_candidate_t **link = &manager->pending_ice;
  while (*link) {
    pending_ice_candidate_t *pending = *link;
    if (memcmp(pending->participant_id, peer->participant_id,
               sizeof(peer->participant_id)) != 0) {
      link = &pending->next;
      continue;
    }

    asciichat_error_t result =
        webrtc_add_remote_candidate(peer->pc, pending->candidate, pending->mid);
    if (result != ASCIICHAT_OK) {
      // A candidate queued before a retry offer can belong to the previous ICE
      // generation. Discard that candidate, but keep processing the new SDP and
      // the remaining trickled candidates.
      log_warn("Discarding queued ICE candidate rejected by the new SDP: %s",
               asciichat_error_format(NULL, result));
    }

    *link = pending->next;
    manager->pending_ice_count--;
    free_pending_ice_candidate(pending);
  }
  return ASCIICHAT_OK;
}

static bool extract_ice_ufrag(const char *sdp, char *ufrag, size_t capacity) {
  if (!sdp || !ufrag || capacity == 0) {
    return false;
  }

  static const char prefix[] = "a=ice-ufrag:";
  const char *value = strstr(sdp, prefix);
  if (!value) {
    ufrag[0] = '\0';
    return false;
  }

  value += sizeof(prefix) - 1;
  size_t length = strcspn(value, "\r\n");
  if (length == 0 || length >= capacity) {
    ufrag[0] = '\0';
    return false;
  }

  memcpy(ufrag, value, length);
  ufrag[length] = '\0';
  return true;
}

// =============================================================================
// Helper Functions
// =============================================================================

/**
 * @brief Find peer by participant_id
 * @note Caller must hold peers_mutex
 */
static peer_entry_t *
find_peer_locked(webrtc_peer_manager_t *manager,
                 const uint8_t participant_id[SESSION_ID_SIZE]) {
  peer_entry_t *peer = NULL;
  HASH_FIND(hh, manager->peers, participant_id, 16, peer);
  return peer;
}

/**
 * @brief Add peer to hash table
 * @note Caller must hold peers_mutex
 */
static void add_peer_locked(webrtc_peer_manager_t *manager,
                            peer_entry_t *peer) {
  HASH_ADD(hh, manager->peers, participant_id, 16, peer);
}

/**
 * @brief Remove and free peer entry
 * @note Caller must hold peers_mutex
 */
static void remove_peer_locked(webrtc_peer_manager_t *manager,
                               peer_entry_t *peer) {
  if (!peer) {
    return;
  }

  HASH_DEL(manager->peers, peer);
  acip_transport_t *pending =
      atomic_ptr_exchange(&peer->pending_transport, NULL);
  if (pending)
    acip_transport_destroy(pending);

  if (peer->dc) {
    webrtc_datachannel_destroy(peer->dc);
  }
  if (peer->pc) {
    webrtc_peer_connection_destroy(peer->pc);
  }

  if (peer->security) {
    acip_security_cleanup(peer->security);
    SAFE_FREE(peer->security);
  }
  SAFE_FREE(peer);
}

// =============================================================================
// WebRTC Callbacks
// =============================================================================

static void on_peer_security_ready(acip_transport_t *transport,
                                   void *user_data) {
  peer_entry_t *peer = user_data;
  atomic_store_bool(&peer->security_ready, true);
  (void)transport;
}

asciichat_error_t
webrtc_peer_manager_dispatch_ready(webrtc_peer_manager_t *manager) {
  if (!manager)
    return ASCIICHAT_OK;
  if (!thread_equal(manager->owner_thread, thread_self()))
    return SET_ERRNO(
        ERROR_INVALID_STATE,
        "Ready transport dispatch requires the manager owner thread");
  if (!manager->config.on_transport_ready)
    return ASCIICHAT_OK;
  for (;;) {
    acip_transport_t *transport = NULL;
    uint8_t participant_id[SESSION_ID_SIZE];
    mutex_lock(&manager->peers_mutex);
    peer_entry_t *peer, *tmp;
    HASH_ITER(hh, manager->peers, peer, tmp) {
      if (!atomic_load_bool(&peer->security_ready))
        continue;
      transport = atomic_ptr_exchange(&peer->pending_transport, NULL);
      if (transport) {
        memcpy(participant_id, peer->participant_id, sizeof(participant_id));
        peer->is_connected = true;
        break;
      }
    }
    mutex_unlock(&manager->peers_mutex);
    if (!transport)
      return ASCIICHAT_OK;
    manager->config.on_transport_ready(transport, participant_id,
                                       manager->config.user_data);
  }
}

/**
 * @brief DataChannel open callback - wrap in ACIP transport
 */
static void on_datachannel_open(webrtc_data_channel_t *dc, void *user_data) {
  peer_entry_t *peer = (peer_entry_t *)user_data;

  log_info("WebRTC DataChannel opened for participant");

  // Get manager to access crypto context
  webrtc_peer_manager_t *manager = peer->manager;
  if (!manager) {
    log_error("No manager found for peer");
    return;
  }

  // For CREATOR role (server), peer->dc is NULL because the DataChannel is
  // received, not created Update peer->dc from the dc parameter passed to this
  // callback
  if (!peer->dc) {
    peer->dc = dc;
    log_debug("Updated peer->dc from DataChannel callback (dc=%p)",
              (void *)peer->dc);
  }

  acip_security_t *security = peer->security;
  if (!security)
    return;
  acip_transport_t *transport = acip_webrtc_transport_create_secure(
      peer->pc, peer->dc, security, on_peer_security_ready, peer);
  if (!transport) {
    return;
  }
  peer->security = NULL;
  atomic_ptr_store(&peer->pending_transport, transport);
  atomic_store_u64(&peer->handshake_started_ns, time_get_ns());
  if (atomic_load_bool(&peer->security_ready)) {
    on_peer_security_ready(transport, peer);
    return;
  }
  asciichat_error_t result = security->handshake.is_server
                                 ? ASCIICHAT_OK
                                 : acip_security_start(security, transport);
  if (result != ASCIICHAT_OK) {
    log_error("Cannot start WebRTC peer security: %s",
              asciichat_error_format(NULL, result));
    webrtc_peer_connection_close(peer->pc);
  }
}

/**
 * @brief Local SDP callback - send to remote peer via ACDS
 */
static void on_local_description(webrtc_peer_connection_t *pc, const char *sdp,
                                 const char *type, void *user_data) {
  (void)pc; // Unused
  peer_entry_t *peer = (peer_entry_t *)user_data;
  webrtc_peer_manager_t *manager = peer->manager;

  if (!manager || !manager->signaling.send_sdp) {
    log_error("No signaling callback registered for SDP");
    return;
  }

  log_debug("peer->session_id=%02x%02x%02x%02x..., "
            "peer->participant_id=%02x%02x%02x%02x...",
            peer->session_id[0], peer->session_id[1], peer->session_id[2],
            peer->session_id[3], peer->participant_id[0],
            peer->participant_id[1], peer->participant_id[2],
            peer->participant_id[3]);

  log_debug("Sending SDP %s to remote peer via ACDS", type);

  asciichat_error_t result =
      manager->signaling.send_sdp(peer->session_id, peer->participant_id, type,
                                  sdp, manager->signaling.user_data);

  if (result != ASCIICHAT_OK) {
    log_error("Failed to send SDP via signaling: %s",
              asciichat_error_format(NULL, result));
  }
}

/**
 * @brief Local ICE candidate callback - send to remote peer via ACDS
 */
static void on_local_candidate(webrtc_peer_connection_t *pc,
                               const char *candidate, const char *mid,
                               void *user_data) {
  (void)pc; // Unused
  peer_entry_t *peer = (peer_entry_t *)user_data;
  webrtc_peer_manager_t *manager = peer->manager;

  if (!manager || !manager->signaling.send_ice) {
    log_error("No signaling callback registered for ICE");
    return;
  }

  // Filter out host candidates if --webrtc-skip-host is enabled (for testing
  // STUN/TURN)
  if (GET_OPTION(webrtc_skip_host) && strstr(candidate, "typ host") != NULL) {
    log_debug("Skipping host candidate (--webrtc-skip-host enabled): '%s'",
              candidate);
    return;
  }

  log_debug("Sending ICE candidate to remote peer via ACDS");
  log_debug("  [1] libdatachannel gave us candidate: '%s' (len=%zu)", candidate,
            strlen(candidate));
  log_debug("  [1] libdatachannel gave us mid: '%s' (len=%zu)", mid,
            strlen(mid));

  asciichat_error_t result =
      manager->signaling.send_ice(peer->session_id, peer->participant_id,
                                  candidate, mid, manager->signaling.user_data);

  if (result != ASCIICHAT_OK) {
    log_error("Failed to send ICE candidate via signaling: %s",
              asciichat_error_format(NULL, result));
  }
}

/**
 * @brief WebRTC state change callback
 */
static void on_state_change(webrtc_peer_connection_t *pc, webrtc_state_t state,
                            void *user_data) {
  (void)user_data;
  (void)pc;

  const char *state_str = "UNKNOWN";
  switch (state) {
  case WEBRTC_STATE_NEW:
    state_str = "NEW";
    break;
  case WEBRTC_STATE_CONNECTING:
    state_str = "CONNECTING";
    break;
  case WEBRTC_STATE_CONNECTED:
    state_str = "CONNECTED";
    break;
  case WEBRTC_STATE_DISCONNECTED:
    state_str = "DISCONNECTED";
    break;
  case WEBRTC_STATE_FAILED:
    state_str = "FAILED";
    break;
  case WEBRTC_STATE_CLOSED:
    state_str = "CLOSED";
    break;
  }

  log_debug("WebRTC peer connection state: %s", state_str);
}

// =============================================================================
// Peer Connection Creation
// =============================================================================

/**
 * @brief Create peer connection for remote participant
 * @note Caller must hold peers_mutex
 */
static asciichat_error_t create_peer_connection_locked(
    webrtc_peer_manager_t *manager, const uint8_t session_id[SESSION_ID_SIZE],
    const uint8_t participant_id[SESSION_ID_SIZE], peer_entry_t **peer_out) {
  // Check if peer already exists
  peer_entry_t *existing = find_peer_locked(manager, participant_id);
  if (existing) {
    *peer_out = existing;
    return ASCIICHAT_OK;
  }

  // Allocate peer entry
  peer_entry_t *peer = SAFE_CALLOC(1, sizeof(peer_entry_t), peer_entry_t *);
  if (!peer) {
    return SET_ERRNO(ERROR_MEMORY, "Failed to allocate peer entry");
  }

  memcpy(peer->participant_id, participant_id, SESSION_ID_SIZE);
  memcpy(peer->session_id, session_id, SESSION_ID_SIZE);
  peer->pc = NULL;
  peer->dc = NULL;
  peer->is_connected = false;
  peer->remote_sdp_attempted = false;
  peer->remote_description_set = false;
  peer->gathering_timeout_reported = false;
  peer->manager = manager;
  peer->security = SAFE_CALLOC(1, sizeof(acip_security_t), acip_security_t *);
  if (!peer->security) {
    SAFE_FREE(peer);
    return SET_ERRNO(ERROR_MEMORY, "Cannot allocate peer security");
  }
  asciichat_error_t security_result = acip_security_init_options(
      peer->security, manager->role == WEBRTC_ROLE_CREATOR, true, NULL);
  if (security_result != ASCIICHAT_OK) {
    SAFE_FREE(peer->security);
    SAFE_FREE(peer);
    return security_result;
  }

  // Create WebRTC configuration
  webrtc_config_t webrtc_config = {
      .bind_address = manager->config.bind_address,
      .stun_servers = manager->config.stun_servers,
      .stun_count = manager->config.stun_count,
      .turn_servers = manager->config.turn_servers,
      .turn_count = manager->config.turn_count,
      .relay_only = manager->config.relay_only,
      .port_forwarding = GET_OPTION(enable_upnp),
      .turn_username = manager->config.turn_username,
      .turn_credential = manager->config.turn_credential,
      .on_state_change = on_state_change,
      .on_local_description = on_local_description,
      .on_local_candidate = on_local_candidate,
      .on_datachannel_open = on_datachannel_open,
      .on_datachannel_message = NULL, // Handled by transport layer
      .on_datachannel_error = NULL,   // Handled by transport layer
      .user_data = peer,              // Pass peer for callbacks
  };

  // Create peer connection
  asciichat_error_t result =
      webrtc_create_peer_connection(&webrtc_config, &peer->pc);
  if (result != ASCIICHAT_OK) {
    if (peer->security) {
      acip_security_cleanup(peer->security);
      SAFE_FREE(peer->security);
    }
    SAFE_FREE(peer);
    return SET_ERRNO(result, "Failed to create WebRTC peer connection");
  }

  // The joiner creates the negotiated channel before making its offer. The
  // creator waits for the remote offer; webrtc_set_remote_description creates
  // its matching channel after applying that offer to avoid offer glare.
  if (manager->role == WEBRTC_ROLE_JOINER) {
    result = webrtc_create_datachannel(peer->pc, "acip", &peer->dc);
    if (result != ASCIICHAT_OK) {
      webrtc_peer_connection_destroy(peer->pc);
      if (peer->security) {
        acip_security_cleanup(peer->security);
        SAFE_FREE(peer->security);
      }
      SAFE_FREE(peer);
      return SET_ERRNO(result, "Failed to create WebRTC data channel");
    }

    webrtc_datachannel_callbacks_t dc_callbacks = {
        .on_open = on_datachannel_open,
        .on_close = NULL,
        .on_error = NULL,
        .on_message = NULL, // Handled by transport
        .user_data = peer,
    };

    result = webrtc_datachannel_set_callbacks(peer->dc, &dc_callbacks);
    if (result != ASCIICHAT_OK) {
      webrtc_datachannel_destroy(peer->dc);
      webrtc_peer_connection_destroy(peer->pc);
      if (peer->security) {
        acip_security_cleanup(peer->security);
        SAFE_FREE(peer->security);
      }
      SAFE_FREE(peer);
      return SET_ERRNO(result, "Failed to set datachannel callbacks");
    }
  }

  // Add to hash table
  add_peer_locked(manager, peer);

  log_debug("Created WebRTC peer connection for participant (role: %s)",
            manager->role == WEBRTC_ROLE_CREATOR ? "creator" : "joiner");

  *peer_out = peer;
  return ASCIICHAT_OK;
}

// =============================================================================
// Public API
// =============================================================================

asciichat_error_t webrtc_peer_manager_create(
    const webrtc_peer_manager_config_t *config,
    const webrtc_signaling_callbacks_t *signaling_callbacks,
    webrtc_peer_manager_t **manager_out) {
  if (!config || !signaling_callbacks || !manager_out) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters");
  }
  *manager_out = NULL;

  if (!signaling_callbacks->send_sdp || !signaling_callbacks->send_ice) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Signaling callbacks required");
  }
  if (config->relay_only && config->turn_count == 0) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Relay only requires a TURN server with credentials");
  }

  // Allocate manager
  webrtc_peer_manager_t *manager =
      SAFE_MALLOC(sizeof(webrtc_peer_manager_t), webrtc_peer_manager_t *);
  if (!manager) {
    return SET_ERRNO(ERROR_MEMORY, "Failed to allocate peer manager");
  }

  memcpy(&manager->config, config, sizeof(*config));
  memcpy(&manager->signaling, signaling_callbacks,
         sizeof(*signaling_callbacks));
  manager->role = config->role;
  manager->owner_thread = thread_self();
  manager->peers = NULL;
  manager->pending_ice = NULL;
  manager->pending_ice_count = 0;

  if (mutex_init(&manager->peers_mutex, "peers") != 0) {
    SAFE_FREE(manager);
    return SET_ERRNO(ERROR_INTERNAL, "Failed to initialize peers mutex");
  }
  if (mutex_init(&manager->signaling_mutex, "webrtc_signaling") != 0) {
    mutex_destroy(&manager->peers_mutex);
    SAFE_FREE(manager);
    return SET_ERRNO(ERROR_INTERNAL,
                     "Failed to initialize WebRTC signaling mutex");
  }

  log_info("Created WebRTC peer manager (role: %s)",
           manager->role == WEBRTC_ROLE_CREATOR ? "creator" : "joiner");

  *manager_out = manager;
  return ASCIICHAT_OK;
}

void webrtc_peer_manager_destroy(webrtc_peer_manager_t *manager) {
  if (!manager) {
    return;
  }

  mutex_lock(&manager->signaling_mutex);
  mutex_lock(&manager->peers_mutex);

  // Close all peer connections
  peer_entry_t *peer = NULL, *tmp = NULL;
  HASH_ITER(hh, manager->peers, peer, tmp) {
    remove_peer_locked(manager, peer);
  }

  mutex_unlock(&manager->peers_mutex);
  pending_ice_candidate_t *pending = manager->pending_ice;
  while (pending) {
    pending_ice_candidate_t *next = pending->next;
    free_pending_ice_candidate(pending);
    pending = next;
  }
  mutex_unlock(&manager->signaling_mutex);
  mutex_destroy(&manager->signaling_mutex);
  mutex_destroy(&manager->peers_mutex);

  SAFE_FREE(manager);

  log_debug("Destroyed WebRTC peer manager");
}

asciichat_error_t webrtc_peer_manager_handle_sdp(webrtc_peer_manager_t *manager,
                                                 const acip_webrtc_sdp_t *sdp) {
  if (!manager || !sdp) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters");
  }

  // Extract SDP string and type
  const uint8_t *sdp_data = (const uint8_t *)(sdp + 1); // After header
  const char *sdp_type = (sdp->sdp_type == 0) ? "offer" : "answer";
  uint16_t sdp_len = NET_TO_HOST_U16(sdp->sdp_len);

  // ACDS can deliver ICE immediately after SDP. Keep both operations ordered
  // until libdatachannel has installed the remote description and ICE
  // transport.
  mutex_lock(&manager->signaling_mutex);

  // Allocate null-terminated buffer for SDP string (libdatachannel requires C
  // string)
  char *sdp_str = SAFE_MALLOC(sdp_len + 1, char *);
  if (!sdp_str) {
    mutex_unlock(&manager->signaling_mutex);
    return SET_ERRNO(ERROR_MEMORY, "Failed to allocate remote SDP buffer");
  }
  memcpy(sdp_str, sdp_data, sdp_len);
  sdp_str[sdp_len] = '\0'; // Null-terminate

  char incoming_ice_ufrag
      [NETWORK_WEBRTC_PEER_MANAGER_INCOMING_ICE_UFRAG_BUFFER_SIZE] = {0};
  bool has_incoming_ice_ufrag = extract_ice_ufrag(sdp_str, incoming_ice_ufrag,
                                                  sizeof(incoming_ice_ufrag));

  log_debug("Handling incoming SDP %s from remote peer (len=%u)", sdp_type,
            sdp_len);

  mutex_lock(&manager->peers_mutex);

  // Find or create peer connection
  peer_entry_t *peer;

  // Special case: If receiving an answer and we're a joiner, we may have
  // created a peer with broadcast ID (00000000...) and need to update it to the
  // real sender_id
  if (sdp->sdp_type == 1 && manager->role == WEBRTC_ROLE_JOINER) {
    static const uint8_t broadcast_id[SESSION_ID_SIZE] = {0};
    peer = find_peer_locked(manager, broadcast_id);
    if (peer) {
      log_debug("Updating broadcast peer with real participant_id from answer");
      // Remove from hash with old ID
      HASH_DEL(manager->peers, peer);
      // Update to real participant_id
      memcpy(peer->participant_id, sdp->sender_id, SESSION_ID_SIZE);
      // Re-add with new ID
      HASH_ADD(hh, manager->peers, participant_id, 16, peer);
    }
  }

  // libdatachannel cannot apply an ICE restart to an existing peer connection.
  // Repeated signaling can also redeliver the same offer, which must not be
  // mistaken for a new ICE generation or applied twice.
  if (sdp->sdp_type == 0 && manager->role == WEBRTC_ROLE_CREATOR) {
    peer_entry_t *existing = find_peer_locked(manager, sdp->sender_id);
    if (existing && existing->remote_sdp_attempted && existing->pc) {
      webrtc_state_t state = webrtc_get_state(existing->pc);
      bool comparable_ice_generation =
          has_incoming_ice_ufrag && existing->remote_ice_ufrag[0] != '\0';
      bool new_ice_generation =
          comparable_ice_generation &&
          strcmp(incoming_ice_ufrag, existing->remote_ice_ufrag) != 0;
      bool terminal_state =
          state == WEBRTC_STATE_FAILED || state == WEBRTC_STATE_CLOSED;
      if (!terminal_state && comparable_ice_generation && !new_ice_generation &&
          existing->remote_description_set) {
        log_debug(
            "Ignoring duplicate WebRTC offer for existing ICE generation");
        mutex_unlock(&manager->peers_mutex);
        SAFE_FREE(sdp_str);
        mutex_unlock(&manager->signaling_mutex);
        return ASCIICHAT_OK;
      }
      if (terminal_state || new_ice_generation) {
        log_info("Replacing WebRTC peer for %s",
                 new_ice_generation ? "new ICE generation"
                                    : "terminal connection state");
        remove_peer_locked(manager, existing);
      }
    }
  }

  asciichat_error_t result = create_peer_connection_locked(
      manager, sdp->session_id, sdp->sender_id, &peer);
  if (result != ASCIICHAT_OK) {
    mutex_unlock(&manager->peers_mutex);
    SAFE_FREE(sdp_str);
    mutex_unlock(&manager->signaling_mutex);
    return SET_ERRNO(result, "Failed to create peer connection for SDP");
  }

  if (sdp->sdp_type == 0 && manager->role == WEBRTC_ROLE_CREATOR) {
    peer->remote_sdp_attempted = true;
  }

  mutex_unlock(&manager->peers_mutex);

  // Set remote SDP
  result = webrtc_set_remote_description(peer->pc, sdp_str, sdp_type);
  SAFE_FREE(sdp_str); // Free after use

  if (result != ASCIICHAT_OK) {
    mutex_unlock(&manager->signaling_mutex);
    return SET_ERRNO(result, "Failed to set remote SDP");
  }

  // A peer entry can be created before its offer arrives (for example when
  // ACDS reports a participant join). Do not treat that entry as ready for
  // trickle ICE until libdatachannel has accepted its remote description.
  peer->remote_description_set = true;
  if (sdp->sdp_type == 0 && has_incoming_ice_ufrag) {
    memcpy(peer->remote_ice_ufrag, incoming_ice_ufrag,
           strlen(incoming_ice_ufrag) + 1);
  }

  result = apply_pending_ice_candidates(manager, peer);
  if (result != ASCIICHAT_OK) {
    mutex_unlock(&manager->signaling_mutex);
    return SET_ERRNO(result,
                     "Failed to apply ICE candidates queued before remote SDP");
  }

  // If this is an offer and we're the creator, generate answer automatically
  // (libdatachannel triggers on_local_description callback with answer)
  if (sdp->sdp_type == 0 && manager->role == WEBRTC_ROLE_CREATOR) {
    log_debug("Offer received, answer will be generated automatically");
  }

  mutex_unlock(&manager->signaling_mutex);
  return ASCIICHAT_OK;
}

asciichat_error_t webrtc_peer_manager_handle_ice(webrtc_peer_manager_t *manager,
                                                 const acip_webrtc_ice_t *ice) {
  if (!manager || !ice) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters");
  }

  // Extract ICE candidate and mid (both are null-terminated in the packet)
  const char *candidate = (const char *)(ice + 1); // After header
  size_t candidate_str_len = strlen(candidate);
  const char *mid =
      candidate + candidate_str_len + 1; // After candidate + null terminator

  log_debug("Handling incoming ICE candidate from remote peer (mid=%s)", mid);
  log_debug("  [3] After ACDS recv - candidate: '%s' (len=%zu)", candidate,
            strlen(candidate));
  log_debug("  [3] After ACDS recv - mid: '%s' (len=%zu)", mid, strlen(mid));
  log_debug("  [3] After ACDS recv - header.candidate_len=%u",
            NET_TO_HOST_U16(ice->candidate_len));

  // Hex dump first 100 bytes of payload for debugging
  const uint8_t *payload = (const uint8_t *)(ice + 1);
  log_debug("  [3] Hex dump of payload (first 100 bytes):");
  for (int i = 0; i < 100 && i < (int)candidate_str_len + 20; i += 16) {
    char hex[NETWORK_WEBRTC_PEER_MANAGER_HEX_BUFFER_SIZE] = {0};
    char ascii[NETWORK_WEBRTC_PEER_MANAGER_ASCII_BUFFER_SIZE] = {0};
    for (int j = 0; j < 16 && (i + j) < 100; j++) {
      snprintf(hex + j * 3, sizeof(hex) - j * 3, "%02x ", payload[i + j]);
      ascii[j] =
          (payload[i + j] >= 32 && payload[i + j] < 127) ? payload[i + j] : '.';
    }
    log_debug("    [%04x] %-48s %s", i, hex, ascii);
  }

  // Do not pass a candidate to libdatachannel until a preceding SDP packet has
  // finished installing the remote ICE transport.
  mutex_lock(&manager->signaling_mutex);
  mutex_lock(&manager->peers_mutex);

  // Find peer connection
  peer_entry_t *peer = find_peer_locked(manager, ice->sender_id);
  if (!peer || !peer->remote_description_set) {
    mutex_unlock(&manager->peers_mutex);
    asciichat_error_t result =
        queue_pending_ice_candidate(manager, ice->sender_id, candidate, mid);
    mutex_unlock(&manager->signaling_mutex);
    if (result == ASCIICHAT_OK) {
      log_debug(
          "Queued ICE candidate received before remote SDP was installed");
    }
    return result;
  }

  mutex_unlock(&manager->peers_mutex);

  // Add remote ICE candidate
  asciichat_error_t result =
      webrtc_add_remote_candidate(peer->pc, candidate, mid);
  if (result != ASCIICHAT_OK) {
    mutex_unlock(&manager->signaling_mutex);
    return SET_ERRNO(result, "Failed to add remote ICE candidate");
  }

  mutex_unlock(&manager->signaling_mutex);
  return ASCIICHAT_OK;
}

asciichat_error_t
webrtc_peer_manager_connect(webrtc_peer_manager_t *manager,
                            const uint8_t session_id[SESSION_ID_SIZE],
                            const uint8_t participant_id[SESSION_ID_SIZE]) {
  if (!manager || !session_id || !participant_id) {
    return SET_ERRNO(ERROR_INVALID_PARAM, "Invalid parameters");
  }

  if (manager->role != WEBRTC_ROLE_JOINER) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Only joiners can initiate connections");
  }

  log_debug(
      "session_id=%02x%02x%02x%02x..., participant_id=%02x%02x%02x%02x...",
      session_id[0], session_id[1], session_id[2], session_id[3],
      participant_id[0], participant_id[1], participant_id[2],
      participant_id[3]);

  mutex_lock(&manager->peers_mutex);

  // Create peer connection
  peer_entry_t *peer;
  asciichat_error_t result =
      create_peer_connection_locked(manager, session_id, participant_id, &peer);
  if (result != ASCIICHAT_OK) {
    mutex_unlock(&manager->peers_mutex);
    return SET_ERRNO(result, "Failed to create peer connection");
  }

  mutex_unlock(&manager->peers_mutex);

  // Note: SDP offer is automatically created by libdatachannel when
  // rtcCreateDataChannel() is called The on_local_description callback will be
  // triggered automatically with the offer No need to manually call
  // webrtc_create_offer() - doing so causes "Unexpected local description"
  // error

  log_info("Initiated WebRTC connection to participant (offer auto-created by "
           "DataChannel)");

  return ASCIICHAT_OK;
}

bool webrtc_peer_manager_get_state(
    webrtc_peer_manager_t *manager,
    const uint8_t participant_id[SESSION_ID_SIZE], webrtc_state_t *state_out) {
  if (!manager || !participant_id || !state_out) {
    return false;
  }

  mutex_lock(&manager->peers_mutex);
  peer_entry_t *peer = find_peer_locked(manager, participant_id);
  bool found = peer && peer->pc;
  if (found) {
    *state_out = webrtc_get_state(peer->pc);
  }
  mutex_unlock(&manager->peers_mutex);
  return found;
}

asciichat_error_t
webrtc_peer_manager_remove_peer(webrtc_peer_manager_t *manager,
                                const uint8_t participant_id[SESSION_ID_SIZE]) {
  if (!manager || !participant_id) {
    return SET_ERRNO(ERROR_INVALID_PARAM,
                     "Peer manager and participant ID are required");
  }

  // SDP and ICE handlers retain peer pointers after releasing peers_mutex.
  // Serialize removal with those handlers before freeing the peer wrappers.
  mutex_lock(&manager->signaling_mutex);
  mutex_lock(&manager->peers_mutex);
  peer_entry_t *peer = find_peer_locked(manager, participant_id);
  if (peer) {
    remove_peer_locked(manager, peer);
  }
  mutex_unlock(&manager->peers_mutex);
  mutex_unlock(&manager->signaling_mutex);
  return ASCIICHAT_OK;
}

int webrtc_peer_manager_check_gathering_timeouts(webrtc_peer_manager_t *manager,
                                                 uint32_t timeout_ms) {
  if (!manager) {
    return 0;
  }

  int timeout_count = 0;
  peer_entry_t *peer = NULL, *tmp = NULL;

  mutex_lock(&manager->signaling_mutex);
  mutex_lock(&manager->peers_mutex);

  // Iterate through all peers and check for gathering timeout
  HASH_ITER(hh, manager->peers, peer, tmp) {
    if (!peer || !peer->pc) {
      continue;
    }

    // Trickle ICE can connect before gathering completes. Report a slow gather,
    // but keep the peer alive until libdatachannel reports a failed connection.
    webrtc_state_t connection_state = webrtc_get_state(peer->pc);
    bool gathering_timed_out =
        webrtc_is_gathering_timed_out(peer->pc, timeout_ms);
    if (gathering_timed_out && !peer->gathering_timeout_reported) {
      peer->gathering_timeout_reported = true;
      if (manager->config.on_gathering_timeout) {
        manager->config.on_gathering_timeout(peer->participant_id, timeout_ms,
                                             timeout_ms,
                                             manager->config.user_data);
      }
      log_warn("ICE gathering exceeded %ums; keeping peer alive while trickle "
               "ICE continues",
               timeout_ms);
    }

    uint64_t handshake_started = atomic_load_u64(&peer->handshake_started_ns);
    bool handshake_expired =
        handshake_started && !atomic_load_bool(&peer->security_ready) &&
        time_elapsed_ns(handshake_started, time_get_ns()) > 30 * NS_PER_SEC_INT;
    if (handshake_expired || connection_state == WEBRTC_STATE_FAILED ||
        connection_state == WEBRTC_STATE_CLOSED) {
      webrtc_gathering_state_t state = webrtc_get_gathering_state(peer->pc);

      log_error("WebRTC negotiation failed for peer "
                "(participant_id=%02x%02x%02x%02x..., timeout=%ums, "
                "gathering=%d, connection=%d)",
                peer->participant_id[0], peer->participant_id[1],
                peer->participant_id[2], peer->participant_id[3], timeout_ms,
                state, connection_state);

      // Remove and close peers whose ICE connection has actually failed.
      remove_peer_locked(manager, peer);
      timeout_count++;

      log_info("Closed and removed timed-out peer connection (count: %d)",
               timeout_count);
    }
  }

  mutex_unlock(&manager->peers_mutex);
  mutex_unlock(&manager->signaling_mutex);

  return timeout_count;
}

/** @} */
