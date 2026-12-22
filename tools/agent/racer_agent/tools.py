"""The tools the MCP server offers, on top of game.Session."""
from __future__ import annotations

import base64
import json

from . import content, controls, driver, game, pictures
from .bridge import BridgeError, GameGone
from .mcp import ToolError

INSTRUCTIONS = """Star Wars Racer Revenge (the PC port), played through agent hooks built into our copy of it.

Turn by turn: the race stands still between calls, so take the time you need. session_start loads a \
course and holds at the start; session_step moves the game by a number of seconds with the controls you \
give and returns what happened; session_capture shows the picture. When the race is over, or before \
another course, call session_stop.

Driving by single steps is slow going (a lap is 60 to 200 seconds). session_autodrive hands the pod to \
a simple line follower that takes your orders (keep left of the line, when to boost, when to repair, \
what to stop for), so you can race by decisions and take the stick yourself where it matters. With \
driver "game_ai" the game's own computer pilot flies your pod and you watch.

Directions: right is positive everywhere (steer, bearing, bend, right_ft). Feet, miles per hour, \
seconds, degrees. Damage runs from 0 to 1 on each engine; at 1 that engine is gone. Boosting heats \
the engines; at heat 1 they overheat and the boost is cut. Repairing slows the pod while it lasts.

Every session is private: its own save, muted unless asked, in a window that does not take the \
keyboard. The player's own game, save and settings are never touched. One session runs at a time."""

LARGEST_PICTURE = 640_000  # bytes of PNG; the Claude app refuses a tool result of more than 1 MB
RESULTS_FADE = 1.2  # seconds: the results open on a dark screen, and the table takes this long to show

UNTIL = ['lap', 'hit', 'place', 'wreck', 'knockout', 'finish', 'finished', 'results', 'countdown', 'racing', 'race', 'menu', 'settled']
SWITCH = {'type': 'boolean'}
UNTIL_RULE = {'type': 'array', 'maxItems': 8, 'items': {'type': 'string', 'enum': UNTIL},
              'description': 'Stop early at any of these: lap (you completed one), hit (0.05 more damage on a side), place (yours changed for half a second), '
                             'wreck (yours), knockout (a rival wrecked), finish or finished (your race is over), results (a picture shows them a second later), '
                             'countdown, racing (green light), race or menu (what is on screen), settled (a menu takes input).'}
WIDTH = {'type': 'integer', 'minimum': 160, 'maximum': 1920, 'description': 'Largest width in pixels, less if the picture would get too big to send. Default 640.'}


def text(value):
    return {'type': 'text', 'text': value if isinstance(value, str) else json.dumps(value, ensure_ascii=False, separators=(',', ':'))}


def image(data):
    return {'type': 'image', 'data': base64.b64encode(data).decode('ascii'), 'mimeType': 'image/png'}


def brief(state, endless=False, near=300, nodes=7):
    """The state an agent needs for its next decision, without the rest."""
    out = {'clock': {'moved_seconds': round(state['clock']['stepped'] / game.TICKS_PER_SECOND, 2), 'stopped_by': state['clock'].get('stopped_by')}}
    if state['screen'] != 'race' or 'race' not in state:
        out['screen'] = state['screen']
        if 'menu' in state:
            out['menu'] = state['menu']
    else:
        race = state['race']
        out['race'] = {k: race[k] for k in ('course', 'phase', *(() if endless else ('laps',)))}
        if race['phase'] == 'countdown':
            out['race']['green_light_in'] = race['countdown']
        else:
            out['race']['seconds'] = race['seconds']
        for flag in ('paused', 'results'):
            if race[flag]:
                out['race'][flag] = True
        me = state.get('player')
        if me:
            you = {'place': f"{me['place']} of {race['racers']}", 'laps_done': me['laps_done'], 'speed_mph': me['speed_mph'], 'damage': me['damage'],
                   'heat': me['heat'], 'boost': me['boost'], 'lap_seconds': me['lap_seconds']}
            you.update({k: True for k in ('wrecked', 'engine_lost', 'wrong_way', 'finished') if me[k]})
            you.update({k: me[k] for k in ('lap_times', 'finish_place', 'finish_seconds') if k in me})
            out['you'] = you
        line = state.get('line')
        if line:
            out['line'] = {k: line[k] for k in ('right_of_line_ft', 'line_bearing_deg', 'to_finish_ft', 'lap_ft')}
            out['ahead'] = [{k: n[k] for k in ('ft', 'bearing_deg', 'bend_deg', 'rise_ft', 'room_left_ft', 'room_right_ft', 'fork') if k in n} for n in line['ahead'][:nodes]]
        close = [r for r in state.get('rivals', []) if abs(r['ahead_ft']) <= near and abs(r['right_ft']) <= near and not r.get('wrecked')]
        if close:
            out['close_rivals'] = [{k: r[k] for k in ('name', 'ahead_ft', 'right_ft', 'speed_mph')} for r in sorted(close, key=lambda r: abs(r['ahead_ft']) + abs(r['right_ft']))[:4]]
        if 'standings' in state:
            out['standings'] = state['standings']
    if state.get('events'):
        out['events'] = state['events'][-20:]
    return out


class Tools:
    def __init__(self, config):
        self.config = config
        self.session = None

    # ---------------------------------------------------------------- helpers
    def running(self):
        if self.session is None:
            raise ToolError('no session is running; call session_start first')
        if not self.session.alive():
            tail = self.session.log_text(lines=10)
            self.session.stop()
            self.session = None
            raise ToolError(f'the game has closed. The end of its log:\n{tail}')
        return self.session

    def close(self):
        if self.session is not None:
            self.session.stop()
            self.session = None

    def guard(self, work):
        """Turns the expected failures into plain tool errors."""
        try:
            return work()
        except GameGone as error:
            tail = self.session.log_text(lines=10) if self.session else ''
            self.close()
            raise ToolError(f'{error}' + (f'\nThe end of its log:\n{tail}' if tail else '')) from None
        except (BridgeError, game.SetupError, ValueError) as error:
            raise ToolError(str(error)) from None

    def shown(self, state, picture=False, width=640, full=False):
        out = [text({k: v for k, v in state.items() if k not in ('protocol', 'id', 'ok')} if full else brief(state, self.session.endless))]
        if picture:
            out.append(self.picture(width))
        return out

    def picture(self, width=640, part=None):
        """The last finished picture, or part of it: [left, top, right, bottom] as shares of 1."""
        session = self.running()
        for _ in range(8):
            wide = width if part is None else min(3840, round(width / (part[2] - part[0])))
            answer = session.bridge.send(f'capture {wide}')
            session.events.extend(answer.get('events', []))
            shown = pictures.read_ppm(session.picture(answer))
            data = pictures.png(*(shown if part is None else pictures.crop(*shown, *part)))
            if len(data) <= LARGEST_PICTURE:
                break
            width = max(160, int(width * min(0.9, (LARGEST_PICTURE / len(data)) ** 0.5)))
        return image(data)

    # ------------------------------------------------------------------ tools
    def engine_doctor(self, _, call):
        report = self.config.doctor()
        report['session_running'] = bool(self.session and self.session.alive())
        return [text(report)]

    def list_content(self, _, call):
        return [text(content.listing(self.config.game))]

    def session_start(self, a, call):
        if self.session is not None and self.session.alive():
            raise ToolError('a session is already running; call session_stop first')

        def work():
            self.session = game.start(
                self.config, course=a.get('course', 'ta'), racer=a.get('racer', '19'), laps=a.get('laps'),
                mode=a.get('mode', 'race'), driver=a.get('driver', 'agent'), until={'start': 'countdown', 'green': 'racing'}[a.get('hold_at', 'start')],
                mute=not a.get('sound', False), seconds_before_green=2.0 if a.get('hold_at', 'start') == 'start' else None, seed=a.get('seed'),
                racers=a.get('racers'))
            s = self.session
            named = {'session': s.name, 'course': s.settings['course']['name'], 'racer': s.settings['racer']['name'], 'mode': s.settings['mode'], 'driver': s.settings['driver'], 'seed': s.settings['seed']}
            return [text(named), *self.shown(s.state, a.get('picture', True))]
        return self.guard(work)

    def session_state(self, a, call):
        session = self.running()
        return self.guard(lambda: self.shown(session.send('state'), a.get('picture', False), a.get('width', 640), full=a.get('detail', 'full') == 'full'))

    def session_step(self, a, call):
        session = self.running()

        def work():
            ticks = round(a.get('seconds', 0.5) * game.TICKS_PER_SECOND)
            lines = [controls.pad_line(**{k: a[k] for k in (*controls.STICKS, *controls.SWITCHES) if k in a})]
            if a.get('tap'):
                lines.append(controls.tap_line(a['tap']))
            until = f" until={','.join(a['until'])}" if a.get('until') else ''
            state = session.send(*lines, f"step {ticks}{' real' if a.get('real_time') else ''}{until}", timeout=900)
            return self.shown(state, a.get('picture', False), a.get('width', 640))
        return self.guard(work)

    def session_autodrive(self, a, call):
        session = self.running()

        def work():
            orders = driver.Orders(offset=a.get('keep_right_ft', 0.0), boost=a.get('boost', 'auto'), repair_at=a.get('repair_at', 0.45), top_speed=a.get('top_speed_mph'))
            seconds = a.get('seconds', 10)
            begun, started = len(session.events), session.state['clock']['ticks']

            def watch(state):
                call.progress(state['race'].get('seconds', 0) if 'race' in state else 0, message=driver.words(state, session.endless))
                return call.cancelled
            pilot = driver.Hands() if session.settings['driver'] == 'game_ai' else driver.LineDriver(orders)
            state = driver.drive(session, seconds, pilot, until=tuple(a.get('until') or ()) + ('finished', 'results'),
                                 paced=a.get('real_time', False), watch=watch)
            state = {**state, 'events': session.events[begun:], 'clock': {**state['clock'], 'stepped': state['clock']['ticks'] - started}}
            return self.shown(state, a.get('picture', True), a.get('width', 640))
        return self.guard(work)

    def session_input(self, a, call):
        session = self.running()

        def work():
            lines = []
            if a.get('hold'):
                lines.append(f"keys {controls.scancodes(a['hold'])}")
            if a.get('tap'):
                lines.append(f"tap {controls.scancodes(a['tap'])}")
            until = f" min=3 until={','.join(a['until'])}" if a.get('until') else ''
            lines.append(f"step {round(a.get('seconds', 0.5) * game.TICKS_PER_SECOND)}{until}")
            state = session.send(*lines, 'keys', timeout=900)
            return self.shown(state, a.get('picture', True), a.get('width', 640))
        return self.guard(work)

    def session_capture(self, a, call):
        part = a.get('part')
        if part and (len(part) != 4 or part[2] - part[0] < 0.05 or part[3] - part[1] < 0.05):
            raise ToolError('part is [left, top, right, bottom], each at least 0.05 apart')
        return self.guard(lambda: [self.picture(a.get('width', 640), part)])

    def session_map(self, a, call):
        session = self.running()

        def work():
            state = session.send('state')
            line = session.line()
            pods = [(state['player']['position'][0], state['player']['position'][2], 'player')] if state.get('player') else []
            if state.get('player'):
                x, _, z = state['player']['position']
                fx, _, fz = state['player']['forward']
                flat = max(1e-6, (fx * fx + fz * fz) ** 0.5)
                fx, fz = fx / flat, fz / flat
                pods += [(x + fx * r['ahead_ft'] + fz * r['right_ft'], z + fz * r['ahead_ft'] - fx * r['right_ft'], 'wreck' if r.get('wrecked') else 'rival')
                         for r in state.get('rivals', [])]
            facts = {'course': line['course'], 'lap_ft': line['lap_ft'], 'nodes': len(line['nodes']),
                     'key': 'blue is you, orange the rivals, red wrecks, the white ring the finish line; the light line is the racing line, the band around it the road as wide as the course file says'}
            out = [text({**facts, 'columns': line['columns'], 'line': line['nodes']} if a.get('numbers') else facts), image(pictures.course_map(line, pods))]
            return out
        return self.guard(work)

    def session_restart(self, a, call):
        session = self.running()

        def work():
            return self.shown(session.restart(2.0 if a.get('hold_at', 'start') == 'start' else None), a.get('picture', True))
        return self.guard(work)

    def race_report(self, _, call):
        session = self.running()
        return self.guard(lambda: [text(report(session, session.send('state')))])

    def session_logs(self, a, call):
        session = self.running()
        return [text(session.log_text(int(a.get('lines', 60)), a.get('contains')) or '(nothing)')]

    def session_stop(self, _, call):
        if self.session is None:
            return [text('no session was running')]
        name, ended = self.session.name, self.session.stop()
        folder = self.session.folder
        self.session = None
        return [text({'session': name, 'ended': ended, 'folder': str(folder)})]

    def run_scenario(self, a, call):
        """Start, drive, report, stop: one call that says whether a course works from end to end."""
        if self.session is not None and self.session.alive():
            raise ToolError('a session is already running; call session_stop first')

        def work():
            pilot, mode, laps = a.get('driver', 'line'), a.get('mode', 'race'), a.get('laps', 1)
            session = self.session = game.start(
                self.config, course=a.get('course', 'ta'), racer=a.get('racer', '19'), laps=laps if mode == 'race' else None,
                mode=mode, driver='game_ai' if pilot == 'game_ai' else 'agent', until='racing', seed=a.get('seed'), racers=a.get('racers'))
            try:
                limit = a.get('max_seconds', 400)
                flown = lambda state: session.endless and (state.get('player') or {}).get('laps_done', 0) >= laps

                def watch(state):
                    call.progress(state['race'].get('seconds', 0) if 'race' in state else 0, limit, driver.words(state, session.endless))
                    return call.cancelled or flown(state)
                state = driver.drive(session, limit, driver.Hands() if pilot == 'game_ai' else None, watch=watch)
                ended_by = 'laps flown' if flown(state) else ending(state) or ('cancelled' if call.cancelled else 'time limit')
                if mode == 'race' and ended_by in ('finish line', 'wrecked', 'engine lost'):
                    session.send(f'step {round(30 * game.TICKS_PER_SECOND)} until=results', timeout=900)  # the final table
                    state = session.send(f'step {round(RESULTS_FADE * game.TICKS_PER_SECOND)}', timeout=900)
                out = {**report(session, state), 'ended_by': ended_by}
                last = self.picture(a.get('width', 640))
            finally:
                closed = session.stop()
                out_folder = str(session.folder)
                self.session = None
            out['game'], out['folder'] = closed, out_folder
            return [text(out), last]
        return self.guard(work)

    # ------------------------------------------------------------------- list
    def table(self):
        read, act = {'readOnlyHint': True}, {'readOnlyHint': False, 'destructiveHint': False}
        no = {'type': 'object', 'properties': {}, 'additionalProperties': False}

        def schema(required=(), **properties):
            return {'type': 'object', 'properties': properties, 'required': list(required), 'additionalProperties': False}
        course = {'type': 'string', 'description': 'A course name, code or add-on key from list_content. Default ta, the Mos Espa Open.'}
        racer = {'type': 'string', 'description': 'A racer name, number or add-on key from list_content. Default 19, Anakin Skywalker.'}
        laps = {'type': 'integer', 'minimum': 1, 'maximum': 25}
        mode = {'type': 'string', 'enum': list(game.RACE_TYPES), 'description': 'race against seven rivals, practice with as many as you like, or time_trial alone. Default race.'}
        racers = {'type': 'integer', 'minimum': 1, 'maximum': 8, 'description': 'Practice only: how many pods fly, yours included. Default 8.'}
        hold = {'type': 'string', 'enum': ['start', 'green'], 'description': 'Hold two seconds before the green light (default), or at the green light.'}
        seed = {'type': 'integer', 'minimum': 0, 'maximum': game.SEEDS - 1, 'description': 'Picks the random numbers: rivals, grid, their luck. The same seed and the same controls give the same race. Default: a new one, reported back.'}
        share = lambda what: {'type': 'number', 'minimum': -1, 'maximum': 1, 'description': what}
        rows = [
            ('engine_doctor', 'Check the setup', 'Checks that the agent build, its libraries, the disc files and the sessions folder are in place.', no, read),
            ('list_content', 'Courses and racers', "Every course and racer there is to choose: the disc's own and the installed add-ons.", no, read),
            ('session_start', 'Start a race', 'Starts a private game, picks the racer and the course on its menus, loads the race and holds it still at the start. '
             'Takes some seconds; the very first call takes longer, because the game first makes a save of its own.',
             schema(course=course, racer=racer, laps={**laps, 'description': 'Laps for a race. Default 3. Practice and time trials go on until you stop.'}, mode=mode, racers=racers,
                    driver={'type': 'string', 'enum': list(game.DRIVERS), 'description': "agent: you fly. game_ai: the game's own pilot flies your pod. Default agent."},
                    hold_at=hold, seed=seed, sound={**SWITCH, 'description': 'Play the sound. Default off.'}, picture={**SWITCH, 'description': 'Include the picture. Default on.'}), act),
            ('session_step', 'Fly', 'Holds these controls while the race moves on, then holds the race again. What you do not name is let go. '
             'Give the throttle in every step you want to accelerate in.',
             schema(seconds={'type': 'number', 'minimum': 0.016, 'maximum': 60, 'description': 'Game time to move. Default 0.5.'},
                    steer=share('-1 full left to 1 full right.'), throttle=SWITCH, brake=SWITCH, boost=SWITCH,
                    repair={**SWITCH, 'description': 'Hold to repair the engines; the pod slows meanwhile.'},
                    powerslide={**SWITCH, 'description': 'A sharper turn that scrubs speed.'},
                    pitch=share('Nose: 1 is the game\'s "pitch up" control, -1 its "pitch down".'), lean=share('Zero gravity only: roll left (-1) or right (1).'),
                    look_left=SWITCH, look_right=SWITCH,
                    tap={'type': 'array', 'maxItems': 3, 'items': {'type': 'string', 'enum': list(controls.TAPPED_BUTTONS)},
                         'description': 'Short presses: camera (next view), reset (back on the course, facing forward), pause (and again to go on; '
                                        'while paused the throttle is the menu\'s own confirm button).'},
                    until=UNTIL_RULE, real_time={**SWITCH, 'description': 'Move at real speed, for someone watching the window. Default as fast as it can.'},
                    picture={**SWITCH, 'description': 'Include the picture afterwards. Default off.'}, width=WIDTH), act),
            ('session_autodrive', 'Hand over to the line follower', 'A simple driver follows the racing line for a while with your orders, then the race is held again. '
             'Stops at the end of your race in any case. In a session with driver game_ai the game\'s own pilot flies on instead, and only the time and the stops count.',
             schema(seconds={'type': 'number', 'minimum': 0.1, 'maximum': 300, 'description': 'Game time. Default 10.'},
                    keep_right_ft={'type': 'number', 'minimum': -200, 'maximum': 200, 'description': 'Fly this far to the right of the racing line (negative: left), to pass or keep clear.'},
                    boost={'type': 'string', 'enum': ['auto', 'never'], 'description': 'auto boosts on straights while the engines are cool. Default auto.'},
                    repair_at={'type': 'number', 'minimum': 0, 'maximum': 1, 'description': 'Repair from this much damage on. 1 never repairs. Default 0.45.'},
                    top_speed_mph={'type': 'number', 'minimum': 40, 'maximum': 900}, until=UNTIL_RULE,
                    real_time={**SWITCH, 'description': 'At real speed, for someone watching. Default off.'},
                    picture={**SWITCH, 'description': 'Include the picture afterwards. Default on.'}, width=WIDTH), act),
            ('session_input', 'Press keys', 'Keyboard keys, for menus, the pause screen and results: arrows, enter, escape and so on.',
             schema(tap={'type': 'array', 'maxItems': 6, 'items': {'type': 'string', 'enum': sorted(controls.KEYS)}},
                    hold={'type': 'array', 'maxItems': 6, 'items': {'type': 'string', 'enum': sorted(controls.KEYS)}},
                    seconds={'type': 'number', 'minimum': 0.016, 'maximum': 60, 'description': 'Game time to move afterwards. Default 0.5.'},
                    until=UNTIL_RULE, picture={**SWITCH, 'description': 'Include the picture afterwards. Default on.'}, width=WIDTH), act),
            ('session_state', 'Read the race', 'Everything the hooks report right now: your pod, the racing line ahead, all rivals. Moves nothing.',
             schema(detail={'type': 'string', 'enum': ['full', 'brief']}, picture=SWITCH, width=WIDTH), read),
            ('session_capture', 'Look', 'The last finished picture of the game, or a part of it close up. Moves nothing.',
             schema(width=WIDTH, part={'type': 'array', 'maxItems': 4, 'items': {'type': 'number', 'minimum': 0, 'maximum': 1},
                                       'description': 'Only this part, in full detail: [left, top, right, bottom], from 0 to 1 across the picture.'}), read),
            ('session_map', 'Course map', 'The course from above with every pod on it.',
             schema(numbers={**SWITCH, 'description': 'Also return the racing line as numbers. Default off.'}), read),
            ('session_restart', 'Start the race again', 'The same race again from the start, without loading, for as long as it is not over yet.', schema(hold_at=hold, picture=SWITCH), act),
            ('race_report', 'Race report', 'Lap times, places, damage, wrecks and the finishing order so far. The full table is there once the results '
             'are up, about four seconds after your finish (session_step with until results).', no, read),
            ('session_logs', "The game's log", 'The end of the log of this session.',
             schema(lines={'type': 'integer', 'minimum': 1, 'maximum': 400}, contains={'type': 'string', 'description': 'Only lines with this text.'}), read),
            ('session_stop', 'Stop', 'Closes the game of this session.', no, act),
            ('run_scenario', 'Test a course', 'One call for a check: starts a race, drives it with the line follower or the game\'s own pilot, reports and closes the game.',
             schema(course=course, racer=racer, laps={**laps, 'description': 'How many to fly. Default 1.'}, mode=mode, racers=racers,
                    driver={'type': 'string', 'enum': ['line', 'game_ai'], 'description': 'Default line.'},
                    seed=seed, max_seconds={'type': 'number', 'minimum': 5, 'maximum': 1800, 'description': 'Game time after the green light. Default 400.'}, width=WIDTH), act),
        ]
        return [{'name': name, 'title': title, 'description': description, 'inputSchema': rule, 'annotations': hints, 'run': getattr(self, name)}
                for name, title, description, rule, hints in rows]


def ending(state):
    """How your race ended, or None if it has not. The game takes a pod out of the race as soon as
    it loses an engine; the wreck follows about two seconds later."""
    me = state.get('player') or {}
    for key, words in (('finished', 'finish line'), ('wrecked', 'wrecked'), ('engine_lost', 'engine lost')):
        if me.get(key):
            return words
    return 'results' if state.get('race', {}).get('results') else None


def report(session, state):
    """What this race has come to, from the state and every event since it was loaded."""
    race, me = state.get('race', {}), state.get('player') or {}
    laps = {}
    for e in session.events:
        if e['event'] == 'lap':
            laps.setdefault(e['name'], []).append(e['seconds'])
    rivals = {r['name']: r for r in state.get('rivals', [])}
    finishes = sorted((e for e in session.events if e['event'] == 'finish'), key=lambda e: e['place'])
    out = {
        'course': session.settings['course']['name'], 'racer': session.settings['racer']['name'], 'mode': session.settings['mode'], 'seed': session.settings['seed'],
        'phase': race.get('phase'), 'race_seconds': race.get('seconds'), 'laps': None if session.endless else race.get('laps'),
        'you': {k: me[k] for k in ('place', 'laps_done', 'lap_times', 'race_seconds', 'finished', 'finish_place', 'finish_seconds', 'wrecked', 'engine_lost', 'damage')
                if k in me and not (k == 'engine_lost' and not me[k])},
        **({'standings': state['standings']} if 'standings' in state else
           {'finished': [{'place': e['place'], 'name': e['name'], 'seconds': e['seconds']} for e in finishes]}),
        'wrecks': [{k: e[k] for k in ('name', 'by_name', 'race_seconds') if k in e} for e in session.events if e['event'] == 'wreck'],
        'your_hits': [{k: e[k] for k in ('side', 'damage', 'race_seconds')} for e in session.events if e['event'] == 'hit'],
        'your_places': [e['to'] for e in session.events if e['event'] == 'place'],
        'rival_laps': {name: times for name, times in laps.items() if name in rivals and any(t > 0 for t in times)},
    }
    return {k: v for k, v in out.items() if v not in (None, [], {})}
