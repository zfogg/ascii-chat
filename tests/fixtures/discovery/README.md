# Discovery database fixtures

These databases have the same synthetic data before the application upgrades the
legacy key table. Expected contents include two sessions, one participant, one
rate event, a revoked legacy identity, an active typed identity with a policy
row, and one transport with its host.

**Public test-only password** `FixtureOnly!7ChaCha`. Never reuse it outside
tests. The current fixture uses the XChaCha20-Poly1305 page codec from
ascii-chat's SQLite3MC 2.7.1 provider. The legacy encrypted fixture uses the
built-in ChaCha20 cipher with legacy mode off, page authentication on and
64,007 PBKDF2 iterations.

Build the matching SQLite3MC shell from the pinned 2.7.1 amalgamation and
build the ascii-chat `test-discovery-database-query` target. Run
`uv run --frozen python tests/fixtures/discovery/generate.py /path/to/sqlite3mc /path/to/test-discovery-database-query`.
The generator prints checksums. Random salts and nonces change the encrypted
checksum on regeneration. Run tests on copies of the fixtures.

| Committed file | SHA-256 |
| --- | --- |
| `legacy-plaintext.db` | `f7791516ecb146dd385ea67ce35209c28772e679758155a37857d1df63d91492` |
| `legacy-encrypted.db` | `3cb4267510b52adec3cb45d110c83f63591138a01decccc552991e953f1008d1` |
| `xchacha20-encrypted.db` | `00718bcd5a81039408727ebb8651df51d8f13f9e238a73fa7912fac9aa226a87` |
