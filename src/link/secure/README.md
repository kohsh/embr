# Embr Link Secure

**Component** (C++20, host). The [Link Channel](../channel/README.md)
around any `embr::link::ITransport`, so the protocol above still sees its
plain frames:

- `SecureHostTransport`: the host's end, with its `HostKey`. It reads the
  client's first bytes: the identity's magic starts the channel, anything
  else is a plain client, let through unless encryption is required.
- `SecureClientTransport`: a client's end. It pins the host key's
  fingerprint (from a pairing link) and reports itself connected only once
  the host has proved that key; a wrong key is a disconnect, and nothing is
  sent.

Sends are queued in order and made with no lock held, so two ends whose
transports deliver synchronously never deadlock.

API: [`embr_link_secure`](https://kohsh.github.io/embr/group__embr__link__secure.html).
