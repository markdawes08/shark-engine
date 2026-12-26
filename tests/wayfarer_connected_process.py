"""Exercise the local Wayfarer development host and connected HUD process."""

import argparse
import json
from pathlib import Path
import subprocess
import sys
import time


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
    client_log = args.output / "client.log"
    with server_log.open("w", encoding="utf-8") as output:
        server = subprocess.Popen(
            [str(args.server.resolve()), str(args.output.resolve()), str(fixtures), "10000"],
            stdout=output,
            stderr=subprocess.STDOUT,
        )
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
            identity = startup["accounts"][0]
            command = [
                str(args.client.resolve()), "--package", str(args.package.resolve()),
                "--ca", str(fixtures / "ca.pem"),
                "--certificate", str(fixtures / "session/client-a.pem"),
                "--key", str(fixtures / "session/client-a-key.pem"),
                "--dns", startup["dns"], "--port", str(startup["port"]),
                "--account", identity["account"], "--character", identity["character"],
                "--device", args.device, "--duration-ms", "4000", "--hidden",
                "--validation", "--ui-focus",
            ]
            result = subprocess.run(command, capture_output=True, text=True, timeout=15, check=False)
            client_log.write_text(result.stdout + result.stderr, encoding="utf-8")
            if result.returncode:
                raise RuntimeError(f"Client failed with exit {result.returncode}: {result.stderr}")
            if not result.stdout.strip():
                raise RuntimeError("Client exited without a report")
            report = json.loads(result.stdout.strip().splitlines()[-1])
            if not (
                report["entered"]
                and not report["recovered"]
                and report["frames"] > 0
                and report["combat_updates"] > 0
                and report["confirmed_tick"] > report["initial_confirmed_tick"]
                and report["focus_suppressed_frames"] > 0
                and report["ui_captured_frames"] > 0
                and report["movement_commands"] == 0
                and report["quest_observed"]
                and not report["movement_failed"]
                and report["validation_warnings"] == 0
                and report["validation_errors"] == 0
                and report["validation_dropped"] == 0
            ):
                raise RuntimeError(f"Connected HUD observations were incomplete: {report}")
            code = server.wait(timeout=15)
            if code:
                raise RuntimeError(f"Server failed with exit {code}")
            print(json.dumps(report))
        finally:
            if server.poll() is None:
                server.terminate()
                try:
                    server.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    server.kill()
                    server.wait(timeout=5)


if __name__ == "__main__":
    try:
        main()
    except (KeyError, OSError, RuntimeError, subprocess.TimeoutExpired, ValueError) as error:
        print(f"Wayfarer connected process test failed: {error}", file=sys.stderr)
        sys.exit(1)
