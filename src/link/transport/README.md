# Embr Link Transport

**Component** (C++20, host). Asynchronous byte streams behind one
interface, `embr::link::ITransport`: callbacks for connect, disconnect and
received bytes, a thread-safe `send()`, and `flush()` for an orderly
shutdown.

- `TcpClientTransport`: connects to `HOST:PORT`, optionally reconnecting.
- `TcpServerTransport`: listens and serves one client at a time.
- `TcpListener`: accepts many clients, up to a cap, and hands each out as
  its own single-use `ITransport`.
- `InMemoryTransport`: a connected pair in one process, for tests, with
  simulated disconnects and fault injection.

Each transport runs its I/O on its own thread; callbacks arrive there.

Used by [Link Serial](../serial/README.md) and
[Embr Boot Update](../../boot/update/README.md).

API: [`embr_link_transport`](https://kohsh.github.io/embr/group__embr__link__transport.html).
