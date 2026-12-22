"""The client half of the agent hooks: numbered text commands in, JSON answers out.

The game half is platform/linux/native/agent_bridge50ra.cpp; docs/agent-hooks.md has
the format. Everything goes through files in one private session folder, so this works
the same on Windows and Linux and survives a restart of whoever is driving.

Standard library only.
"""
from __future__ import annotations

import json
import os
from pathlib import Path
import time

PROTOCOL = 'rr-agent-1'


class BridgeError(RuntimeError):
    """The game refused a command, or did not answer it."""


class GameGone(BridgeError):
    """The game process has ended."""


def _patient(action, attempts=100, pause=0.002):
    """A scanner can hold a new file for a moment on Windows; try again briefly."""
    for attempt in range(attempts):
        try:
            return action()
        except PermissionError:
            if attempt + 1 == attempts:
                raise
            time.sleep(pause)


class Bridge:
    def __init__(self, folder, alive=lambda: True):
        self.folder = Path(folder)
        self.alive = alive
        self.next = 1

    @staticmethod
    def prepare(folder, hold=True, idle=1800, seed=0):
        """Mark a new empty folder as an agent session, before the game starts.

        seed: the milliseconds the game's clock shows when it seeds its random numbers.
        The same seed and the same input give the same race."""
        folder = Path(folder)
        lines = [PROTOCOL] + (['hold'] if hold else []) + [f'idle {int(idle)}', f'seed {int(seed)}']
        (folder / 'agent-session.txt').write_text('\n'.join(lines) + '\n', encoding='ascii')

    def wait_ready(self, seconds=60):
        """Wait until the game says it has the hooks open. Returns its first line."""
        until = time.monotonic() + seconds
        path = self.folder / 'ready.json'
        while time.monotonic() < until:
            if path.exists():
                return json.loads(_patient(lambda: path.read_text(encoding='utf-8')))
            if not self.alive():
                raise GameGone('the game closed before it opened the agent hooks')
            time.sleep(0.02)
        raise BridgeError('the game did not open the agent hooks (is this the agent build?)')

    def send(self, *lines, timeout=60.0):
        """Run command lines in order and return the game's answer.

        The answer always carries the state after the last line. A refused line raises
        BridgeError; the lines before it have already happened.
        """
        number = self.next
        self.next += 1
        part = self.folder / f'command-{number}.part'
        part.write_text('\n'.join([f'{PROTOCOL} {number}', *lines]) + '\n', encoding='ascii')
        _patient(lambda: os.replace(part, self.folder / f'command-{number}.txt'))
        path = self.folder / f'response-{number}.json'
        started = time.monotonic()
        pause = 0.0005
        while not path.exists():
            if not self.alive():
                raise GameGone('the game closed before it answered')
            if time.monotonic() - started > timeout:
                raise BridgeError(f'no answer after {timeout:.0f} s to: {"; ".join(lines)}')
            time.sleep(pause)
            pause = min(0.01, pause * 1.5)
        answer = json.loads(_patient(lambda: path.read_text(encoding='utf-8')))
        try:
            _patient(path.unlink, attempts=10)
        except OSError:
            pass
        if not answer.get('ok'):
            raise BridgeError(answer.get('error', 'the game refused the command'))
        return answer

    def stop_file(self):
        """Ask the game to close even while it is loading or waiting."""
        (self.folder / 'stop').write_text('stop\n', encoding='ascii')
