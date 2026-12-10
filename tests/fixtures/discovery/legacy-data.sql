-- The legacy session_keys table predates typed identities. Keep one session
-- without a policy marker to exercise legacy import, and one with a policy.
CREATE TABLE session_keys (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  session_string TEXT NOT NULL REFERENCES sessions(session_string) ON DELETE CASCADE,
  identity_pubkey BLOB NOT NULL,
  key_version INTEGER NOT NULL,
  added_at INTEGER NOT NULL,
  revoked INTEGER DEFAULT 0,
  UNIQUE(session_string, identity_pubkey)
);
INSERT INTO sessions (session_string, session_id, host_pubkey, password_hash,
                      current_participants, created_at, expires_at, last_activity_at, host_established)
VALUES ('fixture-storage-canary', X'01010101010101010101010101010101', zeroblob(32),
        'fixture-password-hash', 1, 1700000000, 4102444800, 1700000100, 1),
       ('fixture-policy-marker', X'02020202020202020202020202020202', zeroblob(32),
        NULL, 0, 1700000001, 4102444800, 1700000101, 0);
INSERT INTO participants VALUES (X'03030303030303030303030303030303',
                                'fixture-storage-canary', zeroblob(32), 1700000001);
INSERT INTO rate_events (ip_address, event_type, timestamp)
VALUES ('192.0.2.15', 'fixture-rate-event', 1700000002);
INSERT INTO session_keys (session_string, identity_pubkey, key_version, added_at, revoked)
VALUES ('fixture-storage-canary', zeroblob(32), 7, 1700000003, 1);
INSERT INTO session_key_policy VALUES ('fixture-policy-marker', 1);
INSERT INTO session_identity_keys VALUES
  ('fixture-policy-marker', 'ed25519', zeroblob(32), 2, 1700000004, 0);
INSERT INTO session_transports VALUES
  (X'01010101010101010101010101010101', X'7472616E73706F72742D63616E617279');
INSERT INTO session_transport_hosts VALUES
  (X'01010101010101010101010101010101', X'03030303030303030303030303030303');
