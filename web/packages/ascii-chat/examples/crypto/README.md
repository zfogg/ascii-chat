# Inspect public keys

Run `npm install` and `npm run dev`. Inspect the sample key, paste another
OpenSSH or OpenPGP Ed25519 public key, or import one from a file. The React
hook uses the package's crypto WASM parser in a worker. Public key files and
fingerprints are handled locally in the browser.

Run `npx playwright install chromium` and `npm test` for the browser checks.
