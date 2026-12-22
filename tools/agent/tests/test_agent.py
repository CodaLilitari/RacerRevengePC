"""The server's half of the agent hooks against a stand-in game: no game data, no screen.

    python -m unittest discover -s tools/agent/tests
"""
import base64
import json
import math
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import unittest
import zipfile
import zlib

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

import pack  # noqa: E402
from racer_agent import content, controls, driver, game, pictures, saves, tools  # noqa: E402

COURSE = {'id': 'arcade-test', 'name': 'Bantha Tracks (Test)', 'items': [{'kind': 'course', 'id': 'ua', 'code': 'ua'}]}
TWIN = {'id': 'arcade-twin', 'name': 'Boonta Eve Classic (Test)', 'items': [{'kind': 'course', 'id': 'td', 'code': 'td'}]}
RACER = {'id': 'arcade-ark', 'name': "Ark 'Bumpy' Roose (Test)", 'items': [{'kind': 'pod', 'id': 'a2r-ark'}]}


def install(folder):
    for name in game.NEEDED:
        (folder / name).parent.mkdir(parents=True, exist_ok=True)
        (folder / name).write_bytes(b'')
    for package in (COURSE, TWIN, RACER):
        (folder / 'DLC' / package['id']).mkdir(parents=True)
        (folder / 'DLC' / package['id'] / 'dlc.json').write_text(json.dumps(package))
    (folder / 'DLC' / 'broken').mkdir()
    (folder / 'DLC' / 'broken' / 'dlc.json').write_text('{')


def unpack(png):
    """(width, height, rgb) of a PNG this project wrote (one IDAT, the Up filter)."""
    assert png[:8] == b'\x89PNG\r\n\x1a\n'
    at, parts = 8, {}
    while at < len(png):
        size, kind = struct.unpack('>I4s', png[at:at + 8])
        body = png[at + 8:at + 8 + size]
        assert struct.unpack('>I', png[at + 8 + size:at + 12 + size])[0] == zlib.crc32(kind + body)
        parts[kind], at = body, at + 12 + size
    width, height = struct.unpack('>II', parts[b'IHDR'][:8])
    raw, above, out = zlib.decompress(parts[b'IDAT']), bytes(width * 3), b''
    for y in range(height):
        row = raw[y * (width * 3 + 1):(y + 1) * (width * 3 + 1)]
        assert row[0] == 2
        above = bytes((a + b) & 255 for a, b in zip(row[1:], above))
        out += above
    return width, height, out


class Client:
    """A bare MCP client over a server's pipes."""

    @staticmethod
    def line(folder, *more):
        return [sys.executable, str(HERE.parent / 'server.py'), '--exe', str(HERE / 'stand_in.py'), '--game', str(folder / 'game'),
                '--sessions', str(folder / 'sessions'), '--env', f"PATH={os.environ['PATH']}", *more]

    def __init__(self, folder, *more, command=None, **environment):
        command = command or self.line(folder, *more)
        self.process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, cwd=folder, env={**os.environ, 'DISPLAY': ':none', **environment})
        self.number, self.notes, self.other = 0, [], []
        self.hello = self.ask('initialize', protocolVersion='2025-06-18', capabilities={}, clientInfo={'name': 'test', 'version': '1'})['result']
        self.send({'jsonrpc': '2.0', 'method': 'notifications/initialized'})

    def send(self, message):
        self.process.stdin.write((message if isinstance(message, bytes) else json.dumps(message).encode()) + b'\n')
        self.process.stdin.flush()

    def begin(self, method, **params):
        self.number += 1
        self.send({'jsonrpc': '2.0', 'id': self.number, 'method': method, 'params': params})
        return self.number

    def wait(self, number):
        while True:
            line = self.process.stdout.readline()
            assert line, 'the server ended'
            message = json.loads(line)
            if message.get('id') == number and 'method' not in message:
                return message
            (self.notes if 'method' in message else self.other).append(message)

    def ask(self, method, **params):
        return self.wait(self.begin(method, **params))

    def call(self, name, **arguments):
        """(data or text of the first part, picture or None); a tool's error raises."""
        result = self.ask('tools/call', name=name, arguments=arguments, _meta={'progressToken': 'p'})['result']
        texts = [part['text'] for part in result['content'] if part['type'] == 'text']
        if result['isError']:
            raise AssertionError(texts[0])
        shown = [base64.b64decode(part['data']) for part in result['content'] if part['type'] == 'image']
        data = {}
        for text in texts:
            try:
                data.update(json.loads(text))
            except ValueError:
                data['text'] = text
        return data, shown[0] if shown else None

    def close(self):
        self.process.stdin.close()
        code = self.process.wait(60)
        self.process.stdout.close()
        return code


@unittest.skipIf(os.name == 'nt', 'the stand-in is a script, which Windows does not start as a program')
class Server(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.folder = Path(tempfile.mkdtemp())
        install(cls.folder / 'game')
        cls.client = Client(cls.folder)

    @classmethod
    def tearDownClass(cls):
        code = cls.client.close()
        shutil.rmtree(cls.folder)
        assert code == 0, code

    def tearDown(self):
        self.client.call('session_stop')

    def refused(self, words, name, **arguments):
        with self.assertRaises(AssertionError) as caught:
            self.client.call(name, **arguments)
        self.assertIn(words, str(caught.exception))

    def test_listing(self):
        self.assertEqual(self.client.hello['serverInfo']['name'], 'racer-revenge')
        tools = self.client.ask('tools/list')['result']['tools']
        self.assertEqual(len(tools), 14)
        for tool in tools:
            self.assertFalse(tool['inputSchema']['additionalProperties'])
            self.assertGreater(len(tool['description']), 20)
        doctor, _ = self.client.call('engine_doctor')
        self.assertTrue(doctor['ready'], doctor)
        self.assertEqual(doctor['add_ons'], {'courses': 2, 'racers': 1, 'unreadable': ['broken']})
        listed, _ = self.client.call('list_content')
        self.assertEqual((len(listed['courses']), len(listed['racers']), len(listed['add_on_courses'])), (13, 23, 2))

    def test_a_race_by_hand(self):
        data, picture = self.client.call('session_start', course='mos espa', racer='sebulba', laps=1, seed=7)
        self.assertEqual((data['course'], data['racer'], data['seed']), ('The Mos Espa Open', 'Sebulba', 7))
        self.assertEqual((data['race']['phase'], data['race']['laps']), ('countdown', 1))
        self.assertAlmostEqual(data['race']['green_light_in'], 2.0, delta=0.02)
        self.assertEqual(unpack(picture)[:2], (64, 48))
        self.refused('already running', 'session_start')
        self.refused('already running', 'run_scenario')
        data, picture = self.client.call('session_step', throttle=True, seconds=3, until=['racing'])
        self.assertEqual((data['clock']['stopped_by'], picture), ('racing', None))
        self.assertAlmostEqual(data['clock']['moved_seconds'], 2.0, delta=0.02)
        self.assertEqual([e['event'] for e in data['events']], ['go'])
        data, _ = self.client.call('session_step', throttle=True, steer=1, seconds=2)
        self.assertGreater(data['you']['speed_mph'], 100)
        self.assertGreater(data['line']['right_of_line_ft'], 60)
        before = data['you']['damage']['left']
        data, _ = self.client.call('session_step', throttle=True, steer=1, seconds=5, until=['hit'])
        self.assertEqual(data['clock']['stopped_by'], 'hit')
        self.assertAlmostEqual(data['you']['damage']['left'], before + 0.1)
        whole, _ = self.client.call('session_state')
        self.assertEqual((len(whole['line']['ahead']), len(whole['rivals'])), (12, 7))
        data, _ = self.client.call('session_step', tap=['pause'], seconds=0.1)
        self.assertTrue(data['race']['paused'])
        data, _ = self.client.call('session_input', tap=['escape'], seconds=0.1)
        self.assertNotIn('paused', data['race'])
        _, picture = self.client.call('session_capture', part=[0.5, 0, 1, 0.5])
        self.assertEqual(unpack(picture)[:2], (32, 24))
        self.refused('part is [left, top, right, bottom]', 'session_capture', part=[0.5, 0, 0.5, 1])
        mapped, picture = self.client.call('session_map', numbers=True)
        self.assertEqual((len(mapped['line']), unpack(picture)[:2]), (40, (640, 640)))
        data, _ = self.client.call('session_restart', hold_at='green')
        self.assertEqual((data['race']['phase'], data['you']['damage']['left']), ('racing', 0.0))
        self.assertIn('stand-in seed=7 mute=1', self.client.call('session_logs')[0]['text'])
        self.assertIn('exit code 0', self.client.call('session_stop')[0]['ended'])
        self.refused('no session is running', 'session_state')

    def test_autodrive_to_the_finish(self):
        self.client.call('session_start', course='bantha', racer='ark', laps=2, picture=False)
        self.client.notes.clear()
        data, _ = self.client.call('session_autodrive', seconds=300, keep_right_ft=20, until=['lap'], picture=False)
        self.assertEqual((data['clock']['stopped_by'], data['you']['laps_done']), ('lap', 1))
        data, _ = self.client.call('session_autodrive', seconds=300)
        self.assertEqual((data['clock']['stopped_by'], data['you']['finished']), ('finished', True))
        report, _ = self.client.call('race_report')
        self.assertEqual((report['course'], report['racer'], len(report['you']['lap_times'])), ('Bantha Tracks (Test)', "Ark 'Bumpy' Roose (Test)", 2))
        self.assertEqual(report['finished'][report['you']['finish_place'] - 1]['seconds'], report['you']['finish_seconds'])
        data, _ = self.client.call('session_step', seconds=10, until=['results'])
        self.assertEqual((data['clock']['stopped_by'], [row['place'] for row in data['standings']]), ('results', [1, 2, 3, 4, 5, 6, 7, 8]))
        report, _ = self.client.call('race_report')
        self.assertEqual((len(report['standings']), 'finished' in report), (8, False))
        self.refused('can no longer be restarted', 'session_restart')

    def test_modes(self):
        data, _ = self.client.call('session_start', mode='practice', racers=3)
        self.assertEqual(data['you']['place'][-4:], 'of 3')
        self.assertNotIn('laps', data['race'])
        self.client.call('session_stop')
        data, _ = self.client.call('session_start', mode='time_trial', course='arcade-twin')
        self.assertEqual((data['you']['place'], data['race']['course']), ('1 of 1', 'TD'))
        self.assertNotIn('close_rivals', data)
        self.client.call('session_stop')
        self.refused('only a race has a number of laps', 'session_start', mode='time_trial', laps=2)
        self.refused('only in practice', 'session_start', racers=2)

    def test_scenarios(self):
        report, picture = self.client.call('run_scenario', course='ra', laps=1.0, seed=3)
        self.assertEqual((report['ended_by'], report['seed'], report['game']), ('finish line', 3, 'closed, exit code 0'))
        self.assertEqual(len(report['standings']), 8)
        width, height, pixels = unpack(picture)
        self.assertEqual((width, height), (64, 48))
        self.assertTrue(any(pixels), 'taken while the results were still dark')
        report, _ = self.client.call('run_scenario', driver='game_ai')
        self.assertTrue(report['you']['finished'])
        self.client.call('session_start', driver='game_ai', laps=1, picture=False)
        data, _ = self.client.call('session_autodrive', seconds=10, picture=False)
        self.assertEqual((data['clock']['stopped_by'], data['line']['right_of_line_ft']), ('ticks', 0.0))  # nobody steered
        self.assertGreater(data['you']['speed_mph'], 100)
        self.client.call('session_stop')
        report, _ = self.client.call('run_scenario', max_seconds=5)
        self.assertEqual(report['ended_by'], 'time limit')
        report, _ = self.client.call('run_scenario', mode='practice', racers=2, laps=2)
        self.assertEqual((report['ended_by'], len(report['you']['lap_times'])), ('laps flown', 2))

    def test_mistakes_are_named(self):
        self.refused('"boonta" could be', 'session_start', course='boonta')
        self.refused('no course matches', 'session_start', course='hoth')
        self.refused('unknown argument: speed', 'session_step', speed=3)
        self.refused('seconds must be from', 'session_step', seconds=1000)
        self.refused('laps must be a whole number', 'session_start', laps=1.5)
        self.refused('must be one of', 'session_step', until=['lunch'])
        self.refused('no session is running', 'session_step')
        self.assertEqual(self.client.ask('tools/call', name='fly')['error']['code'], -32602)
        self.assertEqual(self.client.ask('resources/list')['error']['code'], -32601)
        for bad, code in ((b'{', -32700), (b'[]', -32600), (b'{"jsonrpc":"2.0","id":[1],"method":"ping"}', -32600)):
            self.client.send(bad)
            self.assertEqual(self.client.wait(None)['error']['code'], code)
        self.client.send({'jsonrpc': '2.0', 'method': 'notifications/cancelled', 'params': {'requestId': [1]}})
        self.assertEqual(self.client.ask('ping')['result'], {})

    def test_cancelling(self):
        self.client.call('session_start', laps=25, picture=False)
        self.client.notes.clear()
        number = self.client.begin('tools/call', name='session_autodrive', arguments={'seconds': 300, 'real_time': True}, _meta={'progressToken': 'x'})
        time.sleep(2.5)
        self.assertEqual(self.client.ask('ping')['result'], {})
        self.client.send({'jsonrpc': '2.0', 'method': 'notifications/cancelled', 'params': {'requestId': number}})
        data, _ = self.client.call('session_state', detail='brief')
        self.assertNotIn(number, [m.get('id') for m in self.client.other])
        self.assertLess(data['race'].get('seconds', 0), 100)

    def test_the_players_folder_stays_as_it_was(self):
        listed = lambda: sorted((str(f), f.stat().st_mtime_ns) for f in (self.folder / 'game').rglob('*'))
        before = listed()
        self.client.call('run_scenario', max_seconds=5)
        self.assertEqual(listed(), before)


@unittest.skipIf(os.name == 'nt', 'the stand-in is a script, which Windows does not start as a program')
class Endings(unittest.TestCase):
    def setUp(self):
        self.folder = Path(tempfile.mkdtemp())
        install(self.folder / 'game')

    def tearDown(self):
        shutil.rmtree(self.folder)

    def alive(self):
        return subprocess.run(['pgrep', '-f', str(self.folder / 'sessions')], stdout=subprocess.PIPE).stdout.split()

    def test_a_game_that_crashes(self):
        client = Client(self.folder, '--env', 'STAND_IN=crash')
        client.call('session_start', picture=False)
        with self.assertRaises(AssertionError) as caught:
            client.call('session_autodrive', seconds=60)
        self.assertIn('the game closed before it answered', str(caught.exception))
        self.assertIn('the stand-in falls over', str(caught.exception))
        self.assertEqual(client.call('session_stop')[0]['text'], 'no session was running')
        client.call('session_start', picture=False)  # and the next one starts
        self.assertEqual(client.close(), 0)
        self.assertFalse(self.alive())

    def test_the_game_ends_with_the_server(self):
        client = Client(self.folder)
        client.call('session_start', picture=False)
        self.assertTrue(self.alive())
        client.begin('tools/call', name='session_autodrive', arguments={'seconds': 300})
        self.assertEqual(client.close(), 0)
        self.assertFalse(self.alive())

    @unittest.skipUnless(shutil.which('node'), 'needs Node')
    def test_the_extension_run_by_node(self):
        start = self.folder / 'start.mjs'
        start.write_text(pack.START % json.dumps(Client.line(self.folder)))
        client = Client(self.folder, command=['node', str(start)])
        self.assertEqual(client.hello['serverInfo']['name'], 'racer-revenge')
        client.call('session_start', picture=False)
        self.assertEqual(client.close(), 0)
        self.assertFalse(self.alive())

    def test_what_is_missing_is_said(self):
        (self.folder / 'game' / 'LOC.RES').unlink()
        client = Client(self.folder)
        doctor, _ = client.call('engine_doctor')
        self.assertFalse(doctor['ready'])
        with self.assertRaises(AssertionError) as caught:
            client.call('session_start')
        self.assertIn('missing LOC.RES', str(caught.exception))
        client.close()

    def test_old_sessions_are_tidied(self):
        config = game.Config(HERE / 'stand_in.py', self.folder / 'game', self.folder / 'sessions')
        os.environ['DISPLAY'] = os.environ.get('DISPLAY') or ':none'
        (self.folder / 'sessions' / '2026-mine').mkdir(parents=True)  # not one of ours
        names = []
        for _ in range(4):
            session = game.start(config, laps=1, seed=1)
            names.append(session.name)
            self.assertEqual(session.stop(), 'closed, exit code 0')
        game.tidy(config, keep=2)
        self.assertEqual({f.name for f in (self.folder / 'sessions').iterdir()}, {'2026-mine', 'base-save.bin', *sorted(names)[-2:]})


class Parts(unittest.TestCase):
    def test_pictures(self):
        pixels = bytes((x * 7 + y * 31 + c * 101) % 256 for y in range(9) for x in range(13) for c in range(3))
        self.assertEqual(pictures.read_ppm(b'P6\n13 9\n255\n' + pixels), (13, 9, pixels))
        self.assertEqual(unpack(pictures.png(13, 9, pixels)), (13, 9, pixels))
        width, height, part = pictures.crop(13, 9, pixels, 0.5, 0, 1, 1 / 3)
        self.assertEqual((width, height, part[:3], part[-3:]), (7, 3, pixels[6 * 3:7 * 3], pixels[(3 * 13 - 1) * 3:3 * 13 * 3]))
        for bad in (b'', b'P5\n1 1\n255\n\0', b'P6\n2 2\n255\n\0'):
            with self.assertRaises(ValueError):
                pictures.read_ppm(bad)

    def test_a_picture_too_big_to_send_gets_smaller(self):
        class Session:  # a game whose pictures do not compress at all
            events, asked = [], []
            alive = staticmethod(lambda: True)
            bridge = property(lambda self: self)

            def send(self, line):
                self.asked.append(int(line.split()[1]))
                return {}

            def picture(self, _):
                width = self.asked[-1]
                return b'P6\n%d %d\n255\n' % (width, width * 7 // 10) + os.urandom(width * (width * 7 // 10) * 3)
        offered = tools.Tools(None)
        offered.session = Session()
        shown = base64.b64decode(offered.picture(1280)['data'])
        self.assertLessEqual(len(shown), tools.LARGEST_PICTURE)
        self.assertGreater(unpack(shown)[0], 400)
        self.assertLess(len(Session.asked), 5)

    def test_the_map_has_right_on_the_right(self):
        nodes = [[0, 0, 0, 5, 5, 0, 0, [1]], [0, 0, 1000, 5, 5, 0, 0, [2]], [1000, 0, 1000, 5, 5, 0, 0, [0]]]
        width, _, rgb = unpack(pictures.course_map({'nodes': nodes}, [(1000, 1000, 'player')], size=200))
        blue = [i // 3 for i in range(0, len(rgb), 3) if tuple(rgb[i:i + 3]) == pictures.PLAYER]
        self.assertGreater(min(i % width for i in blue), 150)
        self.assertLess(max(i // width for i in blue), 50)  # north is up

    def test_controls(self):
        self.assertEqual(controls.pad_line(), 'pad 0 0 0 0 0 0')
        self.assertEqual(controls.pad_line(steer=-1, pitch=1, throttle=True, powerslide=True, boost=True), 'pad -32767 -32767 0 0 0 32767 0,10')
        self.assertEqual(controls.tap_line(['pause', 'camera']), 'padtap 3,6')
        self.assertEqual(controls.scancodes(['Enter', '0', 'a']), '4,39,40')
        for wrong in (lambda: controls.pad_line(steer=1.5), lambda: controls.pad_line(steer=True), lambda: controls.pad_line(fly=True),
                      lambda: controls.tap_line(['throttle']), lambda: controls.scancodes(['any'])):
            with self.assertRaises(controls.ControlError):
                wrong()

    def test_names(self):
        with tempfile.TemporaryDirectory() as folder:
            install(Path(folder))
            course, racer = (lambda w: content.course(folder, w)), (lambda w: content.racer(folder, w))
            self.assertEqual((course('TA')['code'], course('citadel')['code'], course("orotoru gam")['code']), ('ta', 'gc', 'ma'))
            self.assertEqual((course('tc')['code'], course('td')['key'], course('bantha')['key']), ('tc', 'arcade-twin/td', 'arcade-test/ua'))
            self.assertEqual((racer(19)['number'], racer('07')['number'], racer('sebulba')['number'], racer('younger')['number']), (19, 7, 18, 14))
            self.assertEqual(racer('bumpy')['key'], 'arcade-ark/a2r-ark')
            for wrong in ('', 'zz', 'anakin'):
                with self.assertRaises(content.ContentError):
                    racer(wrong) if wrong != 'zz' else course(wrong)

    def test_saves(self):
        body = bytearray(400)
        base = struct.pack('<4I', saves.MAGIC, 1, len(body), zlib.crc32(body)) + body
        made = saves.prepared(base, 23)
        saves.check(made)
        self.assertEqual((len(made), struct.unpack_from('<I', made, 244)[0], struct.unpack_from('<I', made, 20)[0] & 31), (len(base), 23, 13))
        for wrong in (base[:-1], base[:-1] + b'x', b''):
            with self.assertRaises(ValueError):
                saves.check(wrong)
        with self.assertRaises(ValueError):
            saves.prepared(base, 5)

    def test_the_extension(self):
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder) / 'x.mcpb'
            pack.pack(out, 'D:\\work\\agent', 'D:\\work\\game')
            with zipfile.ZipFile(out) as bundle:
                self.assertEqual(sorted(bundle.namelist()), ['LICENSE', 'manifest.json', 'server/start.mjs'])
                made = json.loads(bundle.read('manifest.json'))
                line = [made['server']['mcp_config']['command'], *made['server']['mcp_config']['args']]
                self.assertIn(json.dumps(line), bundle.read('server/start.mjs').decode())
            self.assertEqual(line[:4], ['D:\\work\\agent\\python\\python.exe', '-I', '-B', 'D:\\work\\agent\\server\\server.py'])
            self.assertEqual(len(made['tools']), 14)
            with self.assertRaises(SystemExit):
                pack.pack(Path(folder) / 'y.mcpb', 'agent', 'game')
            self.assertFalse((Path(folder) / 'y.mcpb').exists())

    def test_how_a_race_ended(self):
        me = {'finished': False, 'wrecked': False, 'engine_lost': True}
        self.assertEqual(tools.ending({'player': me}), 'engine lost')
        self.assertEqual(tools.ending({'player': {**me, 'wrecked': True}}), 'wrecked')
        self.assertIsNone(tools.ending({'player': {**me, 'engine_lost': False}, 'race': {'results': False}}))

    def test_the_driver_steers_towards_the_line(self):
        ahead = [{'ft': ft, 'ahead_ft': ft, 'right_ft': 100, 'bearing_deg': math.degrees(math.atan2(100, ft)), 'bend_deg': 0} for ft in (200, 500, 900)]
        state = {'player': {'speed_mph': 100, 'heat': 0, 'damage': {'left': 0, 'right': 0}, 'wrecked': False, 'wrong_way': False},
                 'clock': {'ticks': 10}, 'race': {'seconds': 9}, 'line': {'ahead': ahead}}
        self.assertGreater(driver.LineDriver().decide(state)[0]['steer'], 0.5)
        self.assertLess(driver.LineDriver(driver.Orders(offset=-200)).decide(state)[0]['steer'], 0)
        state['player']['damage']['right'] = 0.6
        self.assertTrue(driver.LineDriver().decide(state)[0]['repair'])
        self.assertNotIn('repair', driver.LineDriver(driver.Orders(repair_at=1)).decide(state)[0])


if __name__ == '__main__':
    unittest.main()
