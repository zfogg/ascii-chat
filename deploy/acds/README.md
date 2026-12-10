# Deploy ACDS and coturn

`./install.sh` deploys the production Compose stack to `3pee` over SSH. Use
`--host SSH_HOST` for another target. The installer expects Docker Compose,
passwordless sudo for the SSH account, and public IPv4 and IPv6 on the host.

## Credentials

Use `./install.sh --1password` with a signed-in `op` CLI. Point the following
environment variables at the fields or attachments in the `ascii-chat` vault:

- `ACDS_OP_SSH_REF` for the production Ed25519 OpenSSH private key
- `ACDS_OP_GPG_REF` for the production GPG private key
- `ACDS_OP_SQLITE_REF` for the encrypted SQLite password
- `ACDS_OP_KEY_PASSWORD_REF` if the selected private key has a passphrase
- `ACDS_OP_TURN_SECRET_REF` for TURN REST authentication, or the pair
  `ACDS_OP_TURN_USERNAME_REF` and `ACDS_OP_TURN_PASSWORD_REF`

Each value is an `op://ascii-chat/ITEM/FIELD` reference. The installer sends
the resolved values to the host over SSH and keeps them outside the checkout
and Docker image. To deploy without `op`, provision
`/opt/acds/credentials/identity/{ssh-key,gpg-key,database-password}` with
owner and group 1001 and mode 0600, plus either `credentials/turn-secret`
or `credentials/{turn-username,turn-password}` with root ownership and
mode 0600. The identity mount holds both key formats. ACDS uses one Ed25519
identity per process and selects the SSH key by default. The Compose setting
`ACDS_IDENTITY_FILE=gpg-key` selects the GPG identity for deployments that use it.

The installer retains a root-only backup before encrypting a plaintext
database. Preserve the database password together with encrypted database backups.

## Endpoints

- Native discovery uses `discovery.ascii-chat.com:27225`.
- WebSocket discovery uses `wss://discovery.ascii-chat.com/acds`.
- STUN and TURN use `discovery.ascii-chat.com:3478` with UDP relay
  ports 49160–49259.

Set DNS-only A and AAAA records for `discovery.ascii-chat.com` and allow
TCP 80, 443, 27225 and 3478, along with UDP 3478 and 49160–49259, at the
host's network firewall. Caddy obtains the public TLS certificate and preserves
the discovery documentation site via the Vercel origin.
