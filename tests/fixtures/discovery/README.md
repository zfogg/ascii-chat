# Discovery database fixtures

These databases have the same synthetic data before the application upgrades the
legacy key table. Expected contents include two sessions, one participant, one
rate event, a revoked legacy identity, an active typed identity with a policy
row, and one transport with its host.

**Public test-only password** `FixtureOnly!7ChaCha`. Never reuse it outside
tests. The encrypted fixture uses SQLite3MC 2.7.1 (SQLite 3.54.1), ChaCha20 with
legacy mode off, Poly1305 authentication on and 64,007 PBKDF2 iterations.

Build the matching shell from the pinned 2.7.1 amalgamation, then run
`uv run --frozen python tests/fixtures/discovery/generate.py /path/to/sqlite3mc`.
The generator prints checksums. Random salts and nonces change the encrypted
checksum on regeneration. Run tests on copies of the fixtures.

| Committed file | SHA-256 |
| --- | --- |
| `legacy-plaintext.db` | `f7791516ecb146dd385ea67ce35209c28772e679758155a37857d1df63d91492` |
| `legacy-encrypted.db` | `3cb4267510b52adec3cb45d110c83f63591138a01decccc552991e953f1008d1` |
