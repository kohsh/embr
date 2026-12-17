# Embr Link Channel

**Component** (C11; host and WebAssembly). An encrypted, authenticated
byte stream between a host and its network clients, under a product's own
protocol:

- The client sends a hello (the product's magic and an ephemeral X25519
  key); the host answers with its ephemeral and long-term keys. Keys for
  each direction come from both Diffie-Hellman results and the transcript
  (keyed BLAKE2b), so only the holder of the host's key can read the
  client, and a past session stays secret if that key leaks later.
- Records after that carry XChaCha20-Poly1305 with counting nonces: an
  altered, replayed, dropped or reordered record fails the channel.
- `embrLinkChannelFingerprint()` gives a host key's fingerprint, for
  pairing links to pin and people to compare.

A product names its protocol with an `embrLinkChannelIdentity_t`: the
8-byte magic its hellos start with (pick bytes that never start its plain
protocol, so a host can serve both) and a label mixed into the keys. Two
products' channels never accept each other.

No allocation, clock or random source of its own: callers pass 32 random
bytes in. Primitives are from Monocypher. This is the one Embr Link module
an Emscripten build gets, for a web client.

Used by [Link Pairing](../pairing/README.md) and
[Link Secure](../secure/README.md).

API: [`embr_link_channel`](https://kohsh.github.io/embr/group__embr__link__channel.html).
