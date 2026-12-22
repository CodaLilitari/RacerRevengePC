#!/usr/bin/env python3
"""Pack the MCP server as an extension for the Claude app (.mcpb: a zip with a manifest).

    python tools/agent/pack.py --home "D:\\RacerRevengePC-work\\agent" --game "D:\\RacerRevengePC-work\\game" --out FILE.mcpb

--home is the folder on the player's computer with bin\\RacerRevengePC-agent.exe and python\\python.exe;
sessions go there too. --game is the installed game. The extension holds only the server and these
paths, nothing of the game. Pack a new one if a folder moves.
"""
import argparse
import json
from pathlib import Path, PureWindowsPath
import sys
import zipfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from racer_agent import VERSION, tools  # noqa: E402

REPOSITORY = 'https://github.com/CodaLilitari/RacerRevengePC'


def manifest(home, game):
    home, game = PureWindowsPath(home), PureWindowsPath(game)
    if not (home.is_absolute() and game.is_absolute()):
        raise SystemExit('--home and --game must be full Windows paths')
    return {
        'manifest_version': '0.3', 'name': 'racer-revenge', 'display_name': 'Racer Revenge', 'version': VERSION,
        'description': 'Lets Claude race in the PC port of Star Wars: Racer Revenge on this computer.',
        'long_description': 'Claude gets a game of its own in a small window, with its own save. It reads the race, sees the picture and flies the pod; '
                            'the race stands still while it thinks. Your own game, save and settings are not touched.',
        'author': {'name': 'CodaLilitari', 'url': 'https://github.com/CodaLilitari'}, 'repository': {'type': 'git', 'url': REPOSITORY},
        'documentation': f'{REPOSITORY}/blob/agent-hooks/docs/agent-hooks.md', 'license': 'MIT',
        'compatibility': {'platforms': ['win32']},
        'server': {'type': 'python', 'entry_point': 'server/server.py', 'mcp_config': {
            'command': str(home / 'python' / 'python.exe'),
            'args': ['-I', '-B', '${__dirname}/server/server.py', '--exe', str(home / 'bin' / 'RacerRevengePC-agent.exe'),
                     '--game', str(game), '--sessions', str(home / 'sessions')],
            'env': {}}},
        'tools': [{'name': tool['name'], 'description': tool['description']} for tool in tools.Tools(None).table()],
    }


def server_files():
    return [HERE / 'server.py', *sorted((HERE / 'racer_agent').glob('*.py'))]


def pack(out, home, game):
    described = json.dumps(manifest(home, game), indent=2) + '\n'
    with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as bundle:
        bundle.writestr('manifest.json', described)
        bundle.write(HERE.parents[1] / 'LICENSE', 'LICENSE')
        for file in server_files():
            bundle.write(file, 'server/' + file.relative_to(HERE).as_posix())


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--home', required=True)
    parser.add_argument('--game', required=True)
    parser.add_argument('--out', required=True, type=Path)
    args = parser.parse_args()
    pack(args.out, args.home, args.game)
    print(args.out, args.out.stat().st_size, 'bytes')
