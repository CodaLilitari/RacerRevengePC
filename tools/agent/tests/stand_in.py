#!/usr/bin/env python3
"""A stand-in for the game, to test the server's half without game data or a screen.

It speaks the hooks' file protocol (docs/agent-hooks.md) and plays a very small game behind it:
the main, racer and course menus as far as a session works them, the pause menu's restart, and a
race around a square in which the pods only go faster, slower and sideways.
"""
import json
import math
import os
from pathlib import Path
import struct
import sys
import time
import zlib

TICK = 0.016
SIDE, PER_SIDE = 3000.0, 10
LAP = 4 * SIDE
STOCK_COURSES = ['ta', 'tb', 'tc', 'sa', 'sc', 'ma', 'mb', 'mc', 'ga', 'gb', 'gc', 'ra', 'rc']
RACERS = [19, 18, 2, 3]
UP, DOWN, LEFT, RIGHT, ENTER, ESCAPE = 82, 81, 80, 79, 40, 41
MAGIC = 0x42505252


def corner(s):
    """(x, z, forward x, forward z) at s feet around the square, clockwise from above."""
    leg, along = divmod(s % LAP, SIDE)
    return [(0, along, 0, 1), (along, SIDE, 1, 0), (SIDE, SIDE - along, 0, -1), (SIDE - along, 0, -1, 0)][int(leg)]


class Game:
    def __init__(self):
        self.mail, self.saves = Path(os.environ['RR_AGENT_DIR']), Path(os.environ['RR_NATIVE_SAVE_DIR'])
        self.assets = Path(sys.argv[sys.argv.index('--assets') + 1])
        self.pilot = '--ai-pilot' in sys.argv
        marker = (self.mail / 'agent-session.txt').read_text().split('\n')
        assert marker[0] == 'rr-agent-1' and 'hold' in marker
        self.seed = next(int(line.split()[1]) for line in marker if line.startswith('seed'))
        save = self.saves / 'progress-v1.bin'
        self.saved = save.read_bytes() if save.exists() else None
        remembered = struct.unpack_from('<I', self.saved, 244)[0] if self.saved else 19
        self.addons = {'course': [], 'pod': []}
        for file in sorted(self.assets.glob('DLC/*/dlc.json')):
            try:
                package = json.loads(file.read_text())
                for item in package['items']:
                    self.addons[item['kind']].append((f"{package['id']}/{item['id']}", item.get('code')))
            except (ValueError, KeyError):
                pass
        self.menu = {'name': 'main', 'slot': 0, 'rider': remembered, 'addon': None, 'row': 1, 'course': 0, 'type': 1, 'laps': 3, 'entrants': 8, 'busy': 5}
        self.race = None
        self.ticks = self.serial = 0
        self.events, self.pad, self.keys, self.taps = [], None, set(), []

    # ------------------------------------------------------------------ menus
    def confirm(self):
        m = self.menu
        if m['name'] == 'main' and m['slot'] == 1:
            m.update(name='rider', busy=4)
        elif m['name'] == 'rider':
            if not self.saved:
                body = bytearray(400)
                struct.pack_into('<I', body, 244 - 16, m['rider'])
                self.saved = struct.pack('<4I', MAGIC, 1, len(body), zlib.crc32(body)) + body
                (self.saves / 'progress-v1.bin').write_bytes(self.saved)
            m.update(name='course', busy=4)
        elif m['name'] == 'course':
            self.start()

    def press(self, key):
        m = self.menu
        if self.race:
            r = self.race
            if key == ESCAPE:
                r['paused'], r['row'] = not r['paused'], 0
            elif r['paused'] and key in (UP, DOWN):
                r['row'] += 1 if key == DOWN else -1
            elif r['paused'] and key == ENTER:
                if r['row'] == 1:
                    self.start()
                r['paused'] = False
            return
        if m['busy']:
            return
        m['busy'] = 2
        step = {RIGHT: 1, DOWN: 1, LEFT: -1, UP: -1}.get(key, 0)
        if key == ENTER:
            self.confirm()
        elif m['name'] == 'main' and key in (UP, DOWN):
            m['slot'] = (m['slot'] + step) % 5
        elif m['name'] == 'rider' and key in (LEFT, RIGHT):  # the add-ons stand between the last and the first
            row = RACERS + [key for key, _ in self.addons['pod']]
            m['addon'] = row[(row.index(m['addon'] or m['rider']) + step) % len(row)]
            if m['addon'] in RACERS:
                m['rider'], m['addon'] = m['addon'], None
        elif m['name'] == 'course' and key in (UP, DOWN):
            m['row'] = max(1, min(2 if m['type'] == 3 else 3, m['row'] + step))
        elif m['name'] == 'course' and m['row'] == 1:
            m['course'] = (m['course'] + step) % (len(STOCK_COURSES) + len(self.addons['course']))
        elif m['name'] == 'course' and m['row'] == 2:
            m['type'] = (m['type'] - 1 + step) % 3 + 1
        elif m['name'] == 'course' and m['type'] == 2:
            m['entrants'] = (m['entrants'] - 1 + step) % 8 + 1
        elif m['name'] == 'course':
            m['laps'] = (m['laps'] - 1 + step) % 25 + 1

    # ------------------------------------------------------------------- race
    def start(self):
        m = self.menu
        self.serial += 1
        count = {1: 8, 2: m['entrants'], 3: 1}[m['type']]
        code = (STOCK_COURSES + [code for _, code in self.addons['course']])[m['course']]
        self.race = {'course': code.upper(), 'endless': m['type'] != 1, 'count': 3.0, 'opening': 20, 'seconds': 0.0, 'laps': m['laps'], 'paused': False, 'row': 0, 'over': 0, 'pods': [
            {'name': m['addon'] or f"RACER {m['rider']}" if i == 0 else f'RIVAL {(i + self.seed) % 20}', 's': -100.0 - 30 * i, 'side': 20.0 * (i % 3), 'v': 0.0,
             'laps': 0, 'times': [], 'began': 0.0, 'finish': None, 'damage': 0.0} for i in range(count)]}
        self.note('race_loaded')

    def note(self, kind, **more):
        self.events.append({'event': kind, 'race_seconds': round(self.race['seconds'], 2) if self.race else 0, **more})

    def tick(self):
        self.ticks += 1
        for key in [key for key, due in self.taps if due == self.ticks]:
            self.press(key)
        if not self.race:
            self.menu['busy'] = max(0, self.menu['busy'] - 1)
            return
        r = self.race
        if r['paused']:
            return
        if r['opening']:
            r['opening'] -= 1
            return
        if r['count'] > 0:
            r['count'] = round(r['count'] - TICK, 3)
            if r['count'] > 0:
                return
            r['count'] = 0.0
            self.note('go')
        r['seconds'] += TICK
        axes, buttons = self.pad or ([0] * 6, set())
        for i, p in enumerate(r['pods']):
            if p['finish']:
                continue
            flown = 0 in buttons or self.pilot
            top = (500.0 if axes[5] else 400.0) if i == 0 and flown else 0.0 if i == 0 else 330.0 + 5 * i
            p['v'] += max(-300 * TICK, min(200 * TICK, top - p['v']))
            if i == 0:
                p['side'] += axes[0] / 32767 * 60 * TICK
                if abs(p['side']) > 90:
                    p['side'], p['damage'] = math.copysign(60, p['side']), min(0.9, p['damage'] + 0.1)
                    self.note('hit', racer=0, name=p['name'], side='right' if p['side'] > 0 else 'left', damage=0.1)
            p['s'] += p['v'] * TICK
            if p['s'] >= LAP * (p['laps'] + 1):
                p['laps'] += 1
                p['times'].append(round(r['seconds'] - p['began'], 3))
                p['began'] = r['seconds']
                self.note('lap', racer=i, name=p['name'], lap=p['laps'], seconds=p['times'][-1])
                if p['laps'] == r['laps'] and not r['endless']:
                    p['finish'] = r['seconds']
                    self.note('finish', racer=i, name=p['name'], place=sum(1 for q in r['pods'] if q['finish']), seconds=round(p['finish'], 3))
        if r['pods'][0]['finish']:
            r['over'] += 1

    def phase(self):
        return 'countdown' if self.race['count'] > 0 else 'complete' if self.race['over'] else 'racing'

    def met(self, words, since):
        fresh = {e['event'] for e in self.events[since:] if e.get('racer') == 0}
        now = set()
        if self.race:
            r = self.race
            now = {'race', self.phase()} | fresh | ({'finished'} if r['over'] else set()) | ({'results'} if r['over'] > 30 else set())
        else:
            now = {'menu'} | ({'settled'} if not self.menu['busy'] else set())
        return next((w for w in words if w in now), None)

    # ---------------------------------------------------------------- answers
    def state(self):
        out = {'screen': 'race' if self.race else 'menu'}
        if not self.race:
            m = self.menu
            out['menu'] = {'name': m['name'], 'settled': not m['busy'], 'mode': 0}
            if m['name'] == 'main':
                out['menu'].update(row=0, slot=m['slot'])
            if m['name'] == 'rider':
                out['menu'].update(rider=m['rider'], **({'addon_rider': m['addon']} if m['addon'] else {}))
            if m['name'] == 'course':
                stock = m['course'] < len(STOCK_COURSES)
                extra = {} if stock else {'addon_course': self.addons['course'][m['course'] - len(STOCK_COURSES)][0]}
                out['menu'].update(row=m['row'], course=STOCK_COURSES[m['course']] if stock else 'xx', laps=m['laps'], entrants=m['entrants'], race_type=m['type'], **extra)
            return out
        r = self.race
        order = sorted(range(len(r['pods'])), key=lambda i: (r['pods'][i]['finish'] or 1e9, -r['pods'][i]['s']))
        place = {i: n + 1 for n, i in enumerate(order)}
        out['race'] = {'course': r['course'], 'phase': self.phase(), 'countdown': round(r['count'], 2), 'seconds': round(r['seconds'], 3),
                       'laps': r['laps'], 'racers': len(r['pods']), 'paused': r['paused'], 'results': r['over'] > 30}
        if r['over'] > 30:
            out['standings'] = [{'place': n + 1, 'name': r['pods'][i]['name'], 'seconds': round(r['pods'][i]['finish'] or 999.0, 2)} for n, i in enumerate(order)]
        me = r['pods'][0]
        x, z, fx, fz = corner(me['s'])
        out['player'] = {'name': me['name'], 'place': place[0], 'laps_done': me['laps'], 'speed_mph': round(me['v'] / 1.46667, 1), 'damage': {'left': me['damage'], 'right': 0.0},
                         'heat': 0.1, 'boost': 'off', 'wrecked': False, 'engine_lost': False, 'wrong_way': False, 'finished': bool(me['finish']),
                         'lap_seconds': round(r['seconds'] - me['began'], 3), 'race_seconds': round(r['seconds'], 3), 'position': [x + fz * me['side'], 0, z - fx * me['side']],
                         'forward': [fx, 0, fz]}
        if me['finish']:
            out['player'].update(finish_place=place[0], finish_seconds=round(me['finish'], 3))
        if me['times']:
            out['player']['lap_times'] = me['times']
        gap = SIDE / PER_SIDE
        first = math.floor(me['s'] / gap) + 1
        ahead = []
        for n in range(first, first + 12):
            nx, nz, tx, tz = corner(n * gap)
            dx, dz = nx - out['player']['position'][0], nz - out['player']['position'][2]
            along, right = fx * dx + fz * dz, fz * dx - fx * dz
            ahead.append({'node': n % (4 * PER_SIDE), 'ft': round(n * gap - me['s']), 'ahead_ft': round(along), 'right_ft': round(right), 'rise_ft': 0,
                          'bearing_deg': round(math.degrees(math.atan2(right, along)), 1), 'bend_deg': 90.0 if n % PER_SIDE == 0 else 0.0, 'limit_mph': 400, 'room_left_ft': 90, 'room_right_ft': 90})
        out['line'] = {'node': ahead[0]['node'], 'of': 4 * PER_SIDE, 'right_of_line_ft': round(me['side'], 1), 'line_bearing_deg': 0.0, 'lap_ft': LAP,
                       'to_finish_ft': round(LAP * (me['laps'] + 1) - me['s']), 'ahead': ahead}
        if len(r['pods']) > 1:
            out['rivals'] = [{'name': p['name'], 'place': place[i], 'laps_done': p['laps'], 'gap_ft': round(p['s'] - me['s']), 'ahead_ft': round(p['s'] - me['s']),
                              'right_ft': round(p['side'] - me['side']), 'speed_mph': round(p['v'] / 1.46667), 'damage': 0.0} for i, p in enumerate(r['pods']) if i]
        return out

    def serve(self, number, lines):
        extra, stepped, why, since = {}, 0, None, len(self.events)
        for line in lines:
            word, *rest = line.split()
            if word == 'step':
                options = dict(o.partition('=')[::2] for o in rest[1:])
                until, least = [w for w in options.get('until', '').split(',') if w], int(options.get('min', 1))
                while stepped < int(rest[0]):
                    if (self.mail / 'stop').exists():
                        sys.exit(0)
                    if stepped >= least and self.met(until, since):
                        break
                    self.tick()
                    stepped += 1
                why = (stepped >= least and self.met(until, since)) or 'ticks'
            elif word in ('tap', 'padtap'):
                codes = [int(c) for c in rest[0].split(',')] if rest else []
                self.taps = [(ESCAPE if word == 'padtap' and c == 6 else c + (1000 if word == 'padtap' else 0), self.ticks + 1) for c in codes]
            elif word == 'pad':
                self.pad = ([int(v) for v in rest[:6]], {int(b) for b in rest[6].split(',')} if len(rest) > 6 else set())
            elif word == 'release':
                self.pad = None
            elif word == 'capture':
                width, height = min(64, int(rest[0]) if rest else 64), 48
                name = f'frame-{number}.ppm'
                dark = self.race and 30 < self.race['over'] < 90  # the results fade in, as in the game
                (self.mail / name).write_bytes(b'P6\n%d %d\n255\n' % (width, height) + bytes(0 if dark else (x * 4 + y * c) % 256 for y in range(height) for x in range(width) for c in range(3)))
                extra['frame'] = {'file': name, 'width': width, 'height': height}
            elif word == 'line':
                gap = SIDE / PER_SIDE
                nodes = [[*corner(n * gap)[:1], 0, corner(n * gap)[1], 90, 90, 400, LAP - n * gap, [(n + 1) % (4 * PER_SIDE)]] for n in range(4 * PER_SIDE)]
                name = f'line-{number}.json'
                (self.mail / name).write_text(json.dumps({'course': self.race['course'], 'lap_ft': LAP, 'nodes': nodes, 'columns': ['x']}))
                extra['line_file'] = name
            elif word not in ('state', 'keys', 'hold'):
                return {'ok': False, 'error': f'unknown command: {word}'}
        events, self.events = self.events, []
        clock = {'mode': 'hold', 'ticks': self.ticks, 'game_seconds': round(self.ticks * TICK, 3), 'stepped': stepped, **({'stopped_by': why} if why else {})}
        return {'ok': True, 'clock': clock, **self.state(), 'events': events, **extra}


def main():
    game = Game()
    print(f'stand-in seed={game.seed} mute={os.environ.get("RR_TEST_MUTE_OUTPUT", "0")}', flush=True)
    (game.mail / 'ready.json').write_text('{"protocol":"rr-agent-1"}\n')
    number = 1
    while not (game.mail / 'stop').exists():
        path = game.mail / f'command-{number}.txt'
        if not path.exists():
            time.sleep(0.001)
            continue
        first, *lines = path.read_text().splitlines()
        assert first == f'rr-agent-1 {number}'
        path.unlink()
        if 'crash' in os.environ.get('STAND_IN', '') and game.race and game.race['seconds'] > 1:
            print('the stand-in falls over', flush=True)
            os.abort()
        answer = {'protocol': 'rr-agent-1', 'id': number, **game.serve(number, lines)}
        part = game.mail / 'answer.part'
        part.write_text(json.dumps(answer))
        part.rename(game.mail / f'response-{number}.json')
        number += 1


if __name__ == '__main__':
    main()
