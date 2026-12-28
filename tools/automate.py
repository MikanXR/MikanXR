#!/usr/bin/env python3
# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

"""Client for the Mikan automation command server.

Connects to the loopback automation port of a running Mikan.exe, sends each
positional argument as one command, and prints each framed reply.

The server is off by default. Launch the editor with -automationServer, or turn
on Automation Server in the project settings panel.

    python tools/automate.py "app info"
    python tools/automate.py "app resume" sleep:1 "screenshot compositor"
    python tools/automate.py "until:app info:stage Compositor" "property get ..."

Client-side arguments (not sent to the server):
    ready                        wait until the server answers "app info"
    sleep:<s>                    pause that many seconds instead of the default delay
    until:<command>:<expected>   poll the command until a reply line starts with
                                 the expected text (fails after --timeout seconds)

Exits nonzero if the connection cannot be opened, a reply times out, or an
until condition never becomes true.
"""

import argparse
import socket
import sys
import time

DEFAULT_PORT = 21120
CONNECT_RETRY_SECONDS = 0.25


class AutomationClient:
    def __init__(self, port, connect_timeout, reply_timeout):
        self.reply_timeout = reply_timeout
        deadline = time.monotonic() + connect_timeout
        while True:
            try:
                self.sock = socket.create_connection(("127.0.0.1", port), timeout=reply_timeout)
                break
            except OSError:
                if time.monotonic() >= deadline:
                    raise SystemExit(
                        f"error: could not connect to 127.0.0.1:{port}\n"
                        "the automation server is off by default: launch Mikan.exe with "
                        "-automationServer, or turn it on in the project settings panel"
                    )
                time.sleep(CONNECT_RETRY_SECONDS)
        self.buffer = b""

    def read_line(self):
        deadline = time.monotonic() + self.reply_timeout
        while b"\n" not in self.buffer:
            if time.monotonic() >= deadline:
                raise SystemExit("error: timed out waiting for a reply line")
            try:
                chunk = self.sock.recv(4096)
            except TimeoutError:
                raise SystemExit("error: timed out waiting for a reply line")
            except OSError:
                # A reset, or an abort when the editor closes the listener
                raise SystemExit("error: server closed the connection")
            if not chunk:
                raise SystemExit("error: server closed the connection")
            self.buffer += chunk
        line, self.buffer = self.buffer.split(b"\n", 1)
        return line.decode("utf-8", errors="replace").rstrip("\r")

    def send_command(self, command):
        """Send one command and return the reply's content lines."""
        self.sock.sendall(command.encode("utf-8") + b"\n")
        count_line = self.read_line()
        try:
            count = int(count_line)
        except ValueError:
            raise SystemExit(f"error: expected a reply count line, got '{count_line}'")
        return [self.read_line() for _ in range(count)]


def main():
    parser = argparse.ArgumentParser(description="Drive the Mikan automation command server.")
    parser.add_argument("commands", nargs="+", help="commands to send, in order")
    parser.add_argument("--port", type=int, default=DEFAULT_PORT)
    parser.add_argument("--wait", type=float, default=20.0, help="seconds to retry the initial connect")
    parser.add_argument("--timeout", type=float, default=60.0, help="seconds to wait for each reply")
    parser.add_argument("--delay", type=float, default=0.1, help="seconds to pause between commands")
    args = parser.parse_args()

    client = AutomationClient(args.port, args.wait, args.timeout)

    for index, command in enumerate(args.commands):
        if index > 0:
            time.sleep(args.delay)

        if command.startswith("sleep:"):
            time.sleep(float(command.split(":", 1)[1]))
            continue

        if command.startswith("until:"):
            _, poll_command, expected = command.split(":", 2)
            print(f"> until '{poll_command}' answers '{expected}'")
            deadline = time.monotonic() + args.timeout
            while True:
                lines = client.send_command(poll_command)
                if any(line.startswith(expected) for line in lines):
                    for line in lines:
                        print(line)
                    break
                if time.monotonic() >= deadline:
                    raise SystemExit(f"error: '{poll_command}' never answered '{expected}'")
                time.sleep(0.25)
            continue

        if command == "ready":
            command = "app info"

        print(f"> {command}")
        for line in client.send_command(command):
            print(line)


if __name__ == "__main__":
    main()
