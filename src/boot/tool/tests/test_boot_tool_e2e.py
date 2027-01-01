#!/usr/bin/env python3
"""End-to-end tests driving the real embr_boot_tool against embr_boot_sim_server over TCP."""

from __future__ import annotations

import os
import queue
import socket
import struct
import subprocess
import tempfile
import threading
import unittest
from pathlib import Path

BOARD_ID = 0x0F411E01
LOAD_ADDRESS = 0x08010200
RAM_START = 0x20000000


def _find_binary(env_var: str, rel_dir: str, name: str) -> Path:
    from_env = os.environ.get(env_var)
    if from_env and Path(from_env).is_file():
        return Path(from_env)
    repo_root = Path(__file__).resolve().parents[4]
    for pattern in (
        f"build/*/{rel_dir}/{name}",
        f"build/*/{rel_dir}/{name}.exe",
        f"build/*/{rel_dir}/*/{name}.exe",
    ):
        matches = sorted(repo_root.glob(pattern))
        if matches:
            return matches[0]
    raise FileNotFoundError(f"{name} not found (set {env_var})")


def _make_good_app_body(size: int = 4096, salt: int = 1) -> bytes:
    """Builds a valid Black Pill GOOD model-app body (matches SimDevice::makeAppBody)."""
    aligned = max(size, 0x200) & ~3
    body = bytearray(
        (((i * 29) + salt) ^ (i >> 9)) & 0xFF for i in range(aligned)
    )
    struct.pack_into("<I", body, 0x00, RAM_START + 0x18000)
    struct.pack_into("<I", body, 0x04, LOAD_ADDRESS + 0x101)
    struct.pack_into("<I", body, 0x1C, 0x444F4F47)  # "GOOD"
    return bytes(body)


def _parse_kv(line: str) -> dict[str, str]:
    result: dict[str, str] = {}
    for token in line.strip().split():
        if "=" in token:
            k, v = token.split("=", 1)
            result[k] = v
    return result


class _SimServer:
    """Context manager running embr_boot_sim_server until stdin closes."""

    def __init__(self, binary: Path, key_path: Path | None = None, seed: int = 1) -> None:
        self._binary = binary
        self._key_path = key_path
        self._seed = seed
        self._proc: subprocess.Popen[str] | None = None
        self.port: int = 0

    def __enter__(self) -> _SimServer:
        cmd = [str(self._binary), "--seed", str(self._seed)]
        if self._key_path is not None:
            cmd += ["--key", str(self._key_path)]
        self._proc = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        assert self._proc.stdout is not None
        line_q: queue.Queue[str] = queue.Queue()

        def _read_first() -> None:
            assert self._proc is not None and self._proc.stdout is not None
            line_q.put(self._proc.stdout.readline())

        reader = threading.Thread(target=_read_first, daemon=True)
        reader.start()
        try:
            line = line_q.get(timeout=15.0).strip()
        except queue.Empty as exc:
            self._stop()
            raise TimeoutError("embr_boot_sim_server did not print port=<n>") from exc
        if not line.startswith("port="):
            stderr = self._stop()
            raise RuntimeError(
                f"embr_boot_sim_server printed {line!r} (stderr={stderr!r})"
            )
        self.port = int(line.split("=", 1)[1])
        return self

    def _stop(self) -> str:
        if self._proc is None:
            return ""
        proc = self._proc
        self._proc = None
        stderr = ""
        try:
            if proc.stdin is not None and not proc.stdin.closed:
                proc.stdin.close()
            try:
                _, stderr = proc.communicate(timeout=10.0)
            except subprocess.TimeoutExpired:
                proc.kill()
                _, stderr = proc.communicate(timeout=5.0)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait(timeout=5.0)
        return stderr

    def __exit__(self, *_: object) -> None:
        self._stop()


class _DroppingTcpProxy:
    """Forwards one TCP connection and drops it after @p drop_after client bytes."""

    def __init__(self, target_port: int, drop_after: int) -> None:
        self._target_port = target_port
        self._drop_after = drop_after
        self._listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self._listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self._listener.bind(("127.0.0.1", 0))
        self._listener.listen(1)
        self._listener.settimeout(15.0)
        self.port = self._listener.getsockname()[1]
        self.dropped = threading.Event()
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._run, daemon=True)
        self._thread.start()

    def _run(self) -> None:
        client: socket.socket | None = None
        upstream: socket.socket | None = None
        try:
            client, _ = self._listener.accept()
            upstream = socket.create_connection(("127.0.0.1", self._target_port), timeout=5.0)
            client.settimeout(0.1)
            upstream.settimeout(0.1)

            def _pump_down() -> None:
                assert client is not None and upstream is not None
                while not self._stop.is_set() and not self.dropped.is_set():
                    try:
                        data = upstream.recv(4096)
                    except socket.timeout:
                        continue
                    except OSError:
                        break
                    if not data:
                        break
                    try:
                        client.sendall(data)
                    except OSError:
                        break

            down = threading.Thread(target=_pump_down, daemon=True)
            down.start()

            forwarded = 0
            while not self._stop.is_set():
                try:
                    data = client.recv(1024)
                except socket.timeout:
                    continue
                except OSError:
                    break
                if not data:
                    break
                remaining = self._drop_after - forwarded
                if remaining <= len(data):
                    if remaining > 0:
                        upstream.sendall(data[:remaining])
                    self.dropped.set()
                    break
                upstream.sendall(data)
                forwarded += len(data)
            down.join(timeout=2.0)
        except OSError:
            pass
        finally:
            for sock in (client, upstream, self._listener):
                if sock is not None:
                    try:
                        sock.close()
                    except OSError:
                        pass

    def close(self) -> None:
        self._stop.set()
        self._thread.join(timeout=5.0)


class BootToolE2ETest(unittest.TestCase):
    tool: Path
    server: Path

    @classmethod
    def setUpClass(cls) -> None:
        cls.tool = _find_binary("EMBR_BOOT_TOOL", "src/boot/tool", "embr_boot_tool")
        cls.server = _find_binary("EMBR_BOOT_SIM_SERVER", "src/boot/tests", "embr_boot_sim_server")

    def _run_tool(self, args: list[str], timeout: float = 30.0) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [str(self.tool), *args],
            capture_output=True,
            text=True,
            timeout=timeout,
            check=False,
        )

    def _keygen(self, path: Path) -> str:
        proc = self._run_tool(["keygen", "--out", str(path)])
        self.assertEqual(proc.returncode, 0, proc.stderr)
        kv = _parse_kv(proc.stdout)
        self.assertIn("public_key", kv)
        return kv["public_key"]

    def _pack(
        self,
        bin_path: Path,
        out_path: Path,
        *,
        version: str = "1.2.3",
        key_path: Path | None = None,
        board_id: int = BOARD_ID,
        load_address: int = LOAD_ADDRESS,
        git_sha: str | None = None,
    ) -> subprocess.CompletedProcess[str]:
        args = [
            "pack",
            "--in", str(bin_path),
            "--out", str(out_path),
            "--version", version,
            "--board-id", hex(board_id),
            "--load-address", hex(load_address),
        ]
        if key_path is not None:
            args += ["--key", str(key_path)]
        if git_sha is not None:
            args += ["--git-sha", git_sha]
        proc = self._run_tool(args)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        return proc

    def test_keygen_pubkey_pack_and_inspect(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            # keygen to stdout
            stdout_key = self._run_tool(["keygen"])
            self.assertEqual(stdout_key.returncode, 0, stdout_key.stderr)
            self.assertIn("seed=", stdout_key.stdout)
            self.assertIn("public_key=", stdout_key.stdout)

            # keygen to file + pubkey
            key_a = root / "a.key"
            key_b = root / "b.key"
            pub_a = self._keygen(key_a)
            self._keygen(key_b)
            pubkey_proc = self._run_tool(["pubkey", "--key", str(key_a)])
            self.assertEqual(pubkey_proc.returncode, 0, pubkey_proc.stderr)
            self.assertEqual(_parse_kv(pubkey_proc.stdout)["public_key"], pub_a)

            # pack + inspect (valid, wrong key, unsigned)
            app_bin = root / "app.bin"
            app_bin.write_bytes(_make_good_app_body(2048))
            signed_pkg = root / "signed.embr"
            unsigned_pkg = root / "unsigned.embr"

            self._pack(app_bin, signed_pkg, version="1.2.3", key_path=key_a, git_sha="deadbeef")
            self._pack(app_bin, unsigned_pkg, version="0.9.0")

            insp_ok = self._run_tool(["inspect", str(signed_pkg), "--key", str(key_a)])
            self.assertEqual(insp_ok.returncode, 0, insp_ok.stderr)
            self.assertIn("version=1.2.3", insp_ok.stdout)
            self.assertIn("signed=yes", insp_ok.stdout)
            self.assertIn("signature=valid", insp_ok.stdout)

            insp_bad = self._run_tool(["inspect", str(signed_pkg), "--key", str(key_b)])
            self.assertEqual(insp_bad.returncode, 0, insp_bad.stderr)
            self.assertIn("signature=invalid", insp_bad.stdout)

            insp_uns = self._run_tool(["inspect", str(unsigned_pkg)])
            self.assertEqual(insp_uns.returncode, 0, insp_uns.stderr)
            self.assertIn("signed=no", insp_uns.stdout)
            self.assertNotIn("signature=", insp_uns.stdout)

    def test_info_signed_update_and_reboot(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            key = root / "board.key"
            self._keygen(key)
            app_bin = root / "app.bin"
            app_bin.write_bytes(_make_good_app_body(4096))
            pkg = root / "good.embr"
            self._pack(app_bin, pkg, version="2.3.4", key_path=key)

            with _SimServer(self.server, key_path=key) as srv:
                port_spec = f"tcp:127.0.0.1:{srv.port}"

                info = self._run_tool(["info", "--port", port_spec])
                self.assertEqual(info.returncode, 0, info.stderr)
                kv = _parse_kv(info.stdout)
                self.assertTrue(kv["protocol"].startswith("1."))
                self.assertEqual(kv["board_id"], hex(BOARD_ID))
                self.assertEqual(kv["state"], "idle")

                upd = self._run_tool(["update", str(pkg), "--port", port_spec, "--no-reboot"])
                self.assertEqual(upd.returncode, 0, upd.stdout + upd.stderr)
                self.assertIn("progress stage=writing", upd.stdout)
                self.assertIn("result=ok", upd.stdout)
                self.assertIn("error=none", upd.stdout)
                self.assertIn("resumed=no", upd.stdout)

                info_after = self._run_tool(["info", "--port", port_spec])
                self.assertEqual(info_after.returncode, 0, info_after.stderr)
                self.assertEqual(_parse_kv(info_after.stdout)["app_version"], "2.3.4")

                stay = self._run_tool(["reboot", "--stay", "--port", port_spec])
                self.assertEqual(stay.returncode, 0, stay.stderr)
                self.assertEqual(stay.stdout.strip(), "status=OK")

                # Bootloader is still reachable after reboot --stay.
                info_stay = self._run_tool(["info", "--port", port_spec])
                self.assertEqual(info_stay.returncode, 0, info_stay.stderr)

                go_app = self._run_tool(["reboot", "--port", port_spec])
                self.assertEqual(go_app.returncode, 0, go_app.stderr)
                self.assertEqual(go_app.stdout.strip(), "status=OK")

    def test_refused_packages_wrong_key_and_wrong_board(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            board_key = root / "board.key"
            wrong_key = root / "wrong.key"
            self._keygen(board_key)
            self._keygen(wrong_key)

            app_bin = root / "app.bin"
            app_bin.write_bytes(_make_good_app_body(2048))
            wrong_sig_pkg = root / "wrong_sig.embr"
            wrong_board_pkg = root / "wrong_board.embr"
            self._pack(app_bin, wrong_sig_pkg, version="1.0.0", key_path=wrong_key)
            self._pack(
                app_bin, wrong_board_pkg, version="1.0.0",
                key_path=board_key, board_id=0x12345678,
            )

            with _SimServer(self.server, key_path=board_key) as srv:
                port_spec = f"tcp:127.0.0.1:{srv.port}"

                bad_sig = self._run_tool(["update", str(wrong_sig_pkg), "--port", port_spec])
                self.assertEqual(bad_sig.returncode, 1)
                self.assertIn("result=error", bad_sig.stdout)
                self.assertIn("error=bad-signature", bad_sig.stdout)

                host_chk = self._run_tool(["update", str(wrong_board_pkg), "--port", port_spec])
                self.assertEqual(host_chk.returncode, 1)
                self.assertIn("error=wrong-board", host_chk.stdout)

                dev_chk = self._run_tool([
                    "update", str(wrong_board_pkg), "--port", port_spec, "--no-host-checks",
                ])
                self.assertEqual(dev_chk.returncode, 1)
                self.assertIn("error=wrong-board", dev_chk.stdout)
                self.assertIn("device_status=WRONG_BOARD", dev_chk.stdout)

    def test_dropped_link_mid_update_and_resume(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            key = root / "board.key"
            self._keygen(key)
            app_bin = root / "big_app.bin"
            app_bin.write_bytes(_make_good_app_body(32768, salt=7))
            pkg = root / "big.embr"
            self._pack(app_bin, pkg, version="3.0.1", key_path=key)

            with _SimServer(self.server, key_path=key) as srv:
                proxy = _DroppingTcpProxy(srv.port, drop_after=6000)
                try:
                    dropped = self._run_tool([
                        "update", str(pkg),
                        "--port", f"tcp:127.0.0.1:{proxy.port}",
                        "--response-timeout-ms", "200",
                        "--no-reboot",
                    ])
                finally:
                    proxy.close()

                self.assertTrue(proxy.dropped.is_set(), "proxy did not trigger a mid-upload drop")
                self.assertEqual(dropped.returncode, 1)
                self.assertIn("result=error", dropped.stdout)
                self.assertIn("error=transport", dropped.stdout)

                resumed = self._run_tool([
                    "update", str(pkg),
                    "--port", f"tcp:127.0.0.1:{srv.port}",
                    "--no-reboot",
                ])
                self.assertEqual(resumed.returncode, 0, resumed.stdout + resumed.stderr)
                self.assertIn("result=ok", resumed.stdout)
                self.assertIn("resumed=yes", resumed.stdout)

                info = self._run_tool(["info", "--port", f"tcp:127.0.0.1:{srv.port}"])
                self.assertEqual(info.returncode, 0, info.stderr)
                self.assertEqual(_parse_kv(info.stdout)["app_version"], "3.0.1")

    def test_cli_help_and_errors(self) -> None:
        help_proc = self._run_tool(["--help"])
        self.assertEqual(help_proc.returncode, 0)
        self.assertIn("keygen", help_proc.stdout)

        bad_cmd = self._run_tool(["not-a-command"])
        self.assertNotEqual(bad_cmd.returncode, 0)

        no_port = self._run_tool(["info"])
        self.assertEqual(no_port.returncode, 1)
        self.assertIn("result=error", no_port.stdout)


if __name__ == "__main__":
    unittest.main()
