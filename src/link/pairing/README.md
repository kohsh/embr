# Embr Link Pairing

**Component** (C++20, host). Pairing network clients with a host:

- `PairingStore`: a six-digit pairing code (valid five minutes, five wrong
  tries cancel it), the paired clients and their 256-bit access tokens,
  kept only as SHA-256 hashes; approve a client without a code; revoke one
  or all. With a file, the paired clients persist across restarts (text,
  readable only by the user, replaced atomically). `setKeepUnreadable(true)`
  keeps a file that couldn't be read as `<file>.unreadable`, instead of
  losing it with the next pairing.
- `HostKey`: the host's long-term channel key, made from the OS random
  generator and kept in its own file, with its fingerprint.
- `Sha256`, `Hex` and `SecureRandom` (the OS random generator), which the
  two use.

Each file's first word is a tag the product supplies (`"acme-pairing"`,
`"acme-host-key"`), so a product keeps its users' existing files, and one
product never reads another's.

Used by [Link Secure](../secure/README.md) and [Embr Boot Update](../../boot/update/README.md) (for `Sha256` and `Hex` in `ReleaseCatalog`).

API: [`embr_link_pairing`](https://kohsh.github.io/embr/group__embr__link__pairing.html).
