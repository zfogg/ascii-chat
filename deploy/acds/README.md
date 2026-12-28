# Deploy ACDS and coturn

`./install.sh` deploys the production Compose stack to `3pee` over SSH. Use
`--host SSH_HOST` for another target. The installer expects Docker Compose,
Python 3, passwordless sudo for the SSH account, and public IPv4 and IPv6 on
the host.
The stack pulls `ghcr.io/zfogg/ascii-chat:latest` by default. If you built that
tag on `3pee`, pass `--local-image` to use it for this deployment.

## Credentials

Use `./install.sh --1password` with a signed-in `op` CLI. It reads the following
entries from the `ascii-chat` vault by default.

- `discovery.ascii-chat.com Master Key SSH and GPG Keys` attachments
  `add more/acds_identity` and `add more/acds_identity.sec.gpg`
- `ACDS Master SQLite Database Password` field `password`
- `ascii-chat production TURN credentials` field `notesPlain`

Override individual references with `ACDS_OP_SSH_REF`, `ACDS_OP_GPG_REF`,
`ACDS_OP_SQLITE_REF`, or `ACDS_OP_TURN_NOTE_REF`. Set `ACDS_OP_KEY_PASSWORD_REF`
if the selected identity has a passphrase. For other TURN credential layouts,
use `ACDS_OP_TURN_SECRET_REF` for REST authentication or set both
`ACDS_OP_TURN_USERNAME_REF` and `ACDS_OP_TURN_PASSWORD_REF`.

Each override takes an `op://ascii-chat/ITEM/FIELD` reference. The installer sends
the resolved values to the host over SSH and keeps them outside the checkout
and Docker image. To deploy without `op`, provision
`/opt/acds/credentials/identity/{ssh-key,gpg-key,database-password}` with
owner and group 1001 and mode 0600. Provision `credentials/turn-note` with
the ordered `Username:` and `Password:` pairs, `credentials/turn-secret`, or
`credentials/{turn-username,turn-password}` with root ownership and mode 0600.
Coturn accepts every pair from the note on the existing static TURN listener.
The separate REST listener issues time-limited credentials to discovery clients.
When no explicit TURN secret is supplied, its secret is derived from the private
SSH identity; preserve that identity to restore the same relay configuration.
The identity mount holds both key formats. ACDS uses one Ed25519
identity per process and selects the SSH key by default. The Compose setting
`ACDS_IDENTITY_FILE=gpg-key` selects the GPG identity for deployments that use it.

The installer retains a root-only backup before encrypting a plaintext
database. Preserve the database password together with encrypted database backups.

## Endpoints

- Native discovery uses `discovery-service.ascii-chat.com:27225`.
- WebSocket discovery uses `wss://discovery-service.ascii-chat.com/acds`.
- Browser call Pushover relay uses `https://discovery-service.ascii-chat.com/ring`.
- STUN and static TURN use `discovery.ascii-chat.com:3478` with UDP relay
  ports 49160–49259. Discovery's REST TURN listener uses port 3479 and UDP
  relay ports 49300–49399.

Set DNS-only A and AAAA records for `discovery-service.ascii-chat.com` and allow
TCP 80, 443, 27225, 3478 and 3479, along with UDP 3478, 3479, 49160–49259
and 49300–49399, at the host's network firewall. Caddy obtains the public TLS
certificate for `discovery-service.ascii-chat.com`. The public key website at
`discovery.ascii-chat.com` is hosted separately on Vercel.

## Identity Verification Enforcement

`compose.production.yml` passes `--require-client-verify` to `discovery-service`.
Clients must send the HMAC-SHA256 verification proof in `KEY_EXCHANGE_RESP`
(computed after verifying the server identity key against the official SSH/GPG
keys from `discovery.ascii-chat.com`). Note that:

- **Rollout**: Rebuild and deploy updated CLI releases and browser `client.wasm`
  artifacts before enabling `--require-client-verify` on `3pee`, or older
  clients will be rejected during the handshake.
- **Threat model**: Because `server_identity_key` is transmitted in
  `KEY_EXCHANGE_INIT`, this proof rejects honest clients that skip verification
  (e.g., `--discovery-insecure` or older builds), but cannot prevent a
  deliberately modified client from echoing the wire key into the HMAC.
