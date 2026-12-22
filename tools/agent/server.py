#!/usr/bin/env python3
"""MCP server for our copy of the Racer Revenge PC port. See docs/agent-hooks.md.

    python server.py [--exe FILE] [--game FOLDER] [--sessions FOLDER] [--window 960x672]

Without options it looks for the layout it is delivered in: bin/ with the agent build and
sessions/ beside this folder's parent, and the installed game in ../game. The same paths can
come from RACER_AGENT_EXE, RACER_AGENT_GAME and RACER_AGENT_SESSIONS.
"""
import argparse
import atexit
import os
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))  # the embeddable Python on Windows does not add it

from racer_agent import VERSION, game  # noqa: E402
from racer_agent.mcp import Server  # noqa: E402
from racer_agent.tools import INSTRUCTIONS, Tools  # noqa: E402


def configuration(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--exe', help='the agent build of the game')
    parser.add_argument('--game', help='the installed game: the folder with TRACKS, PODS, UI and DLC')
    parser.add_argument('--sessions', help='where session folders go')
    parser.add_argument('--window', default='960x672', help='window size, default 960x672')
    parser.add_argument('--env', action='append', default=[], metavar='NAME=VALUE', help='an extra setting for the game process')
    args = parser.parse_args(argv)
    home = HERE.parent

    def path(option, variable, default):
        return Path(option or os.environ.get(variable) or default).expanduser()
    try:
        width, height = (int(n) for n in args.window.lower().split('x'))
        extra = dict(item.split('=', 1) for item in args.env)
    except ValueError:
        parser.error('--window takes WIDTHxHEIGHT and --env takes NAME=VALUE')
    if not (640 <= width <= 3840 and 448 <= height <= 2160):
        parser.error('the window must be from 640x448 to 3840x2160')
    name = 'RacerRevengePC-agent' + ('.exe' if game.WINDOWS else '')
    return game.Config(path(args.exe, 'RACER_AGENT_EXE', home / 'bin' / name), path(args.game, 'RACER_AGENT_GAME', home.parent / 'game'),
                       path(args.sessions, 'RACER_AGENT_SESSIONS', home / 'sessions'), extra, (width, height))


def main():
    tools = Tools(configuration())
    atexit.register(tools.close)
    Server('racer-revenge', VERSION, INSTRUCTIONS, tools.table(), on_close=tools.close).run()


if __name__ == '__main__':
    main()
