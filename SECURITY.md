# Security

## Reporting a vulnerability

Please don't open a public issue. Use
[Report a vulnerability](https://github.com/kohsh/embr/security/advisories/new)
on this repository's Security tab: only the maintainer sees it.

Say which version and board or host it affects, what an attacker could do, and
how to reproduce it. A failing input for one of the fuzz targets is ideal.

This is a small project without a fixed response time. You will be credited in
the advisory unless you'd rather not be.

## Supported versions

Fixes go into the latest release. Older ones aren't patched.

## What matters most here

- **The bootloader:** anything that gets an image to run without a valid
  signature or the user's consent, or that leaves a device unable to recover.
- **Embr Link:** the encrypted channel, pairing, and the parsers that read
  bytes from a network or a cable.
- **Update packages:** what the host tools accept from a file or a download.

The bootloader doesn't defend against someone with a debug probe attached to
the board. Its design and limits are in
[the boot design](docs/design/embr_boot_design.md).

Each release has an SBOM and signed build provenance (see the
[README](README.md#licence)).
