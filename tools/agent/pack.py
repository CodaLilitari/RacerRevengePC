#!/usr/bin/env python3
"""Pack an extension for the Claude app (.mcpb: a zip with a manifest) that starts the MCP server.

    python tools/agent/pack.py --home "D:\\RacerRevengePC-work\\agent" --game "D:\\RacerRevengePC-work\\game" --out FILE.mcpb

--home is the folder on the player's computer that holds bin\\RacerRevengePC-agent.exe, server\\server.py
(this folder's server.py and racer_agent) and python\\python.exe; sessions go there too. --game is the
installed game. The extension holds only these paths. The server itself stays in --home: the Store
version of the Claude app can unpack an extension where other programs do not see it, and this way
a newer server needs no new extension.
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
START = """// The Claude app runs the command in the manifest. If it runs this file with its own Node
// instead, the result is the same: this starts the server and passes everything through.
import {spawn} from 'node:child_process';
const [command, ...args] = %s;
const server = spawn(command, args, {stdio: 'pipe', windowsHide: true});
process.stdin.pipe(server.stdin);
server.stdout.pipe(process.stdout);
server.stderr.pipe(process.stderr);
server.stdin.on('error', () => {});
server.on('error', error => { console.error(String(error)); process.exitCode = 1; });
server.on('close', code => process.exit(code ?? 1));
"""


def command(home, game):
    home, game = PureWindowsPath(home), PureWindowsPath(game)
    if not (home.is_absolute() and game.is_absolute()):
        raise SystemExit('--home and --game must be full Windows paths')
    return [str(home / 'python' / 'python.exe'), '-I', '-B', str(home / 'server' / 'server.py'), '--exe', str(home / 'bin' / 'RacerRevengePC-agent.exe'),
            '--game', str(game), '--sessions', str(home / 'sessions')]


def manifest(line):
    return {
        'manifest_version': '0.3', 'name': 'racer-revenge', 'display_name': 'Racer Revenge', 'version': VERSION,
        'description': 'Lets Claude race in the PC port of Star Wars: Racer Revenge on this computer.',
        'long_description': 'Claude gets a game of its own in a small window, with its own save. It reads the race, sees the picture and flies the pod; '
                            'the race stands still while it thinks. Your own game, save and settings are not touched.',
        'author': {'name': 'CodaLilitari', 'url': 'https://github.com/CodaLilitari'}, 'repository': {'type': 'git', 'url': REPOSITORY},
        'documentation': f'{REPOSITORY}/blob/agent-hooks/docs/agent-hooks.md', 'license': 'MIT',
        'compatibility': {'platforms': ['win32']},
        # "node" because the app brings its own; with "python" it can ask for an installed Python first.
        'server': {'type': 'node', 'entry_point': 'server/start.mjs', 'mcp_config': {'command': line[0], 'args': line[1:], 'env': {}}},
        'tools': [{'name': tool['name'], 'description': tool['description']} for tool in tools.Tools(None).table()],
    }


def pack(out, home, game):
    line = command(home, game)
    with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as bundle:
        bundle.writestr('manifest.json', json.dumps(manifest(line), indent=2) + '\n')
        bundle.writestr('server/start.mjs', START % json.dumps(line))
        bundle.write(HERE.parents[1] / 'LICENSE', 'LICENSE')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--home', required=True)
    parser.add_argument('--game', required=True)
    parser.add_argument('--out', required=True, type=Path)
    args = parser.parse_args()
    pack(args.out, args.home, args.game)
    print(args.out, args.out.stat().st_size, 'bytes')
