# OpenPGP test fixtures

These keys were generated for tests only. Both identities use reserved
example.invalid addresses. The passphrase for the protected key is
ascii-chat-fixture. The keybox contains both certificates, and the private
key directory contains the corresponding GnuPG G10 software keys.
message.sig was produced by GnuPG for the text in the integration test.

The binary exports contain the same packets as the armored files. The browser
Playwright tests use `secret.asc` and `secret.pgp` for protected-key imports.
GnuPG keyboxd imported the public export into its SQLite database.
