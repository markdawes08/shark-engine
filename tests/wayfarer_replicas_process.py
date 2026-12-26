"""Exercise two local connected clients and their live replica views."""

import argparse
import json
from pathlib import Path
import subprocess
import sys
import time


def stop(process):
    if process.poll() is not None:
        return
    process.terminate()
    try:
        process.wait(timeout=5)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait(timeout=5)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--server", required=True, type=Path)
    parser.add_argument("--client", required=True, type=Path)
    parser.add_argument("--package", required=True, type=Path)
    parser.add_argument("--fixtures", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--device", required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    fixtures = args.fixtures.resolve()
    server_log = args.output / "server.log"
    with server_log.open("w", encoding="utf-8") as output:
        server = subprocess.Popen(
            [str(args.server.resolve()), str(args.output.resolve()), str(fixtures), "35000"],
            stdout=output,
            stderr=subprocess.STDOUT,
        )
        clients = []
        try:
            deadline = time.monotonic() + 15
            startup = None
            while time.monotonic() < deadline:
                if server.poll() is not None:
                    raise RuntimeError("Server exited before publishing its startup record")
                text = server_log.read_text(encoding="utf-8")
                if "\n" in text:
                    startup = json.loads(text.splitlines()[0])
                    break
                time.sleep(0.05)
            if startup is None:
                raise RuntimeError("Server startup timed out")
            accounts = startup["accounts"]
            if len(accounts) != 2 or accounts[0]["account"] == accounts[1]["account"] or (
                accounts[0]["character"] == accounts[1]["character"]
            ):
                raise RuntimeError("Server did not provide two distinct players")

            # Certificate A cannot list account B's roster. Run this client to
            # completion before the valid clients so GPU use stays serialized.
            rejected_command = [
                str(args.client.resolve()),
                "--package", str(args.package.resolve()),
                "--ca", str(fixtures / "ca.pem"),
                "--certificate", str(fixtures / "session/client-a.pem"),
                "--key", str(fixtures / "session/client-a-key.pem"),
                "--dns", startup["dns"], "--port", str(startup["port"]),
                "--account", accounts[1]["account"], "--character", accounts[1]["character"],
                "--device", args.device, "--duration-ms", "10000", "--hidden", "--validation",
            ]
            rejected = subprocess.Popen(rejected_command, stdout=subprocess.PIPE,
                                        stderr=subprocess.PIPE, text=True)
            clients.append(rejected)
            rejected_timeout = False
            try:
                rejected_stdout, rejected_stderr = rejected.communicate(timeout=15)
            except subprocess.TimeoutExpired:
                rejected_timeout = True
                stop(rejected)
                rejected_stdout, rejected_stderr = rejected.communicate(timeout=5)
            (args.output / "rejected-client.stdout.log").write_text(rejected_stdout, encoding="utf-8")
            (args.output / "rejected-client.stderr.log").write_text(rejected_stderr, encoding="utf-8")
            (args.output / "rejected-client-exit.json").write_text(
                json.dumps({"returncode": rejected.returncode, "timed_out": rejected_timeout},
                           indent=2), encoding="utf-8")
            if (rejected_timeout or rejected.returncode != 1 or
                    "Server rejected character entry" not in rejected_stderr):
                raise RuntimeError(f"Mismatched account did not receive entry rejection: "
                                   f"exit={rejected.returncode}, timeout={rejected_timeout}, "
                                   f"stderr={rejected_stderr}")
            clients.clear()
            for index, letter in enumerate(("a", "b")):
                identity = accounts[index]
                command = [
                    str(args.client.resolve()),
                    "--package", str(args.package.resolve()),
                    "--ca", str(fixtures / "ca.pem"),
                    "--certificate", str(fixtures / f"session/client-{letter}.pem"),
                    "--key", str(fixtures / f"session/client-{letter}-key.pem"),
                    "--dns", startup["dns"], "--port", str(startup["port"]),
                    "--account", identity["account"], "--character", identity["character"],
                    "--device", args.device, "--duration-ms", "11000" if index == 0 else "6000", "--hidden",
                    "--validation", "--ui-focus" if index == 0 else "--test-movement",
                ]
                clients.append(subprocess.Popen(command, stdout=subprocess.PIPE,
                                                stderr=subprocess.PIPE, text=True))
            results = []
            for index, client in enumerate(clients):
                timed_out = False
                try:
                    stdout, stderr = client.communicate(timeout=20)
                except subprocess.TimeoutExpired:
                    timed_out = True
                    stop(client)
                    stdout, stderr = client.communicate(timeout=5)
                (args.output / f"client-{index}.log").write_text(stdout + stderr, encoding="utf-8")
                results.append((client.returncode, timed_out, stdout, stderr))
            (args.output / "client-exits.json").write_text(
                json.dumps([{"returncode": code, "timed_out": timeout}
                            for code, timeout, _, _ in results], indent=2),
                encoding="utf-8",
            )
            reports = []
            failures = []
            for index, (code, timed_out, stdout, stderr) in enumerate(results):
                if timed_out or code:
                    failures.append(f"Client {index} exited {code} (timeout={timed_out}): {stderr}")
                    continue
                if not stdout.strip():
                    failures.append(f"Client {index} exited without a report")
                    continue
                try:
                    report = json.loads(stdout.strip().splitlines()[-1])
                except ValueError as error:
                    failures.append(f"Client {index} emitted invalid JSON: {error}")
                    continue
                if not (report["entered"] and not report["recovered"] and report["frames"] > 0
                        and report["combat_updates"] > 0
                        and report["confirmed_tick"] > report["initial_confirmed_tick"]
                        and report["quest_observed"]
                        and not report["movement_failed"] and report["validation_warnings"] == 0
                        and report["validation_errors"] == 0 and report["validation_dropped"] == 0
                        and report["replication_updates"] > 0 and report["replica_peak"] >= 2
                        and report["replica_draws"] > 0):
                    failures.append(f"Client {index} observations were incomplete: {report}")
                if index == 0 and not (report["focus_suppressed_frames"] > 0
                                       and report["ui_captured_frames"] > 0
                                       and report["movement_commands"] == 0
                                       and report["replica_position_changes"] > 0):
                    failures.append(f"Client 0 did not observe peer movement: {report}")
                if index == 1 and report["movement_commands"] <= 0:
                    failures.append(f"Client 1 did not send movement: {report}")
                reports.append(report)
            if failures:
                raise RuntimeError("; ".join(failures))
            if reports[0]["replica_final"] != 1:
                raise RuntimeError(f"Client 0 did not observe the peer leave: {reports[0]}")
            if server.wait(timeout=40):
                raise RuntimeError(f"Server failed with exit {server.returncode}")
            print(json.dumps(reports))
        finally:
            for client in clients:
                stop(client)
            stop(server)


if __name__ == "__main__":
    try:
        main()
    except (IndexError, KeyError, OSError, RuntimeError, subprocess.TimeoutExpired, ValueError) as error:
        print(f"Wayfarer replica process test failed: {error}", file=sys.stderr)
        sys.exit(1)
