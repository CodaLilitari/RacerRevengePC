"""Starts one private game for an agent and takes it to the start line.

Every session has its own folder: its own copy (hard link) of the program, its own save, its
own log. The player's game folder is only read. One session runs at a time.
Standard library only.
"""
from __future__ import annotations

import json
import os
from pathlib import Path
import secrets
import shutil
import signal
import subprocess
import sys
import tempfile
import time

from . import content, controls, saves
from .bridge import Bridge, BridgeError, GameGone

WINDOWS = os.name == 'nt'
NEEDED = ('APPSTART.RES', 'LOC.RES', 'TRACKS/TA.RES', 'PODS/POD19/POD19.RES', 'UI/UIFONTS.RES', 'UI/UIMAIN/UIMAIN.RES')
LIBRARIES = ('SDL2.dll', 'avcodec-61.dll', 'avutil-59.dll', 'libwinpthread-1.dll')
RACE_TYPES = {'race': 1, 'practice': 2, 'time_trial': 3}
DRIVERS = ('agent', 'game_ai')
TICKS_PER_SECOND = 62.5
KEEP_SESSIONS = 12
SEEDS = 3_600_000        # the game's clock at its start, in milliseconds: up to an hour


class SetupError(RuntimeError):
    """Something this computer needs is missing. The text says what."""


class Config:
    def __init__(self, exe, game, sessions, environment=None, window=(960, 672)):
        self.exe, self.game, self.sessions = Path(exe), Path(game), Path(sessions)
        self.environment = dict(environment or {})
        self.window = window

    def doctor(self):
        """Every check a session needs, as {'ready': bool, 'checks': [...]}."""
        checks = []

        def check(what, good, detail):
            checks.append({'check': what, 'ok': bool(good), 'detail': str(detail)})
        check('agent build of the game', self.exe.is_file(), self.exe)
        if WINDOWS:
            missing = [name for name in LIBRARIES if not (self.exe.parent / name).is_file()]
            check('libraries beside it', not missing, 'missing: ' + ', '.join(missing) if missing else 'all there')
        missing = [name for name in NEEDED if not (self.game / name).is_file()]
        check('disc files', not missing, f'{self.game}: missing ' + ', '.join(missing) if missing else self.game)
        try:
            self.sessions.mkdir(parents=True, exist_ok=True)
            handle, name = tempfile.mkstemp(dir=self.sessions)
            os.close(handle)
            os.unlink(name)
            check('sessions folder can be written', True, self.sessions)
        except OSError as error:
            check('sessions folder can be written', False, f'{self.sessions}: {error}')
        if not WINDOWS:
            screen = os.environ.get('DISPLAY') or shutil.which('xvfb-run')
            check('a display, or xvfb-run', screen, screen or 'neither')
        extra = content.add_ons(self.game)
        return {'ready': all(c['ok'] for c in checks), 'checks': checks,
                'add_ons': {'courses': len(extra['courses']), 'racers': len(extra['racers']), 'unreadable': extra['unreadable']},
                'first_run_done': self.base_file.is_file()}

    @property
    def base_file(self):
        return self.sessions / 'base-save.bin'


def tie(process):
    """Windows: a handle that closes the game when this program ends, however it ends, so an app
    that ends the server without a word leaves no game behind. None where that cannot be had;
    the held game then closes itself after its idle limit, as it does elsewhere."""
    import ctypes
    from ctypes import wintypes

    class Basic(ctypes.Structure):
        _fields_ = [('process_time', ctypes.c_int64), ('job_time', ctypes.c_int64), ('flags', wintypes.DWORD),
                    ('least_memory', ctypes.c_size_t), ('most_memory', ctypes.c_size_t), ('processes', wintypes.DWORD),
                    ('affinity', ctypes.c_size_t), ('priority', wintypes.DWORD), ('scheduling', wintypes.DWORD)]

    class Limits(ctypes.Structure):
        _fields_ = [('basic', Basic), ('io', ctypes.c_uint64 * 6), ('process_memory', ctypes.c_size_t), ('job_memory', ctypes.c_size_t),
                    ('peak_process_memory', ctypes.c_size_t), ('peak_job_memory', ctypes.c_size_t)]
    kernel = ctypes.WinDLL('kernel32')
    kernel.CreateJobObjectW.restype = wintypes.HANDLE
    kernel.CreateJobObjectW.argtypes = (ctypes.c_void_p, wintypes.LPCWSTR)
    kernel.SetInformationJobObject.argtypes = (wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD)
    kernel.AssignProcessToJobObject.argtypes = (wintypes.HANDLE, wintypes.HANDLE)
    kernel.CloseHandle.argtypes = (wintypes.HANDLE,)
    limits = Limits()
    limits.basic.flags = 0x2000                    # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    job = kernel.CreateJobObjectW(None, None)
    if not job:
        return None
    if not kernel.SetInformationJobObject(job, 9, ctypes.byref(limits), ctypes.sizeof(limits)) or \
            not kernel.AssignProcessToJobObject(job, int(process._handle)):
        kernel.CloseHandle(job)
        return None
    return lambda: kernel.CloseHandle(job)


class Session:
    """One running game. Use start(); always stop()."""

    def __init__(self, config, name=None):
        self.config = config
        config.sessions.mkdir(parents=True, exist_ok=True)
        self.name = name or time.strftime('%Y%m%d-%H%M%S-') + secrets.token_hex(2)
        self.folder = config.sessions / self.name
        self.process = None
        self.bridge = None
        self.state = {}
        self.events = []
        self.settings = {}
        self._log = None
        self._untie = None

    # ------------------------------------------------------------ start, stop
    def launch(self, save=None, driver='agent', mute=True, idle=1800, seed=0):
        if driver not in DRIVERS:
            raise ValueError('driver must be one of: ' + ', '.join(DRIVERS))
        report = self.config.doctor()
        if not report['ready']:
            raise SetupError('; '.join(f"{c['check']}: {c['detail']}" for c in report['checks'] if not c['ok']))
        mail, own, temporary = self.folder / 'mail', self.folder / 'saves', self.folder / 'temp'
        for each in (mail, own, temporary):
            each.mkdir(parents=True)
        if save is not None:
            (own / 'progress-v1.bin').write_bytes(save)
        Bridge.prepare(mail, hold=True, idle=idle, seed=seed)
        program = self._stage()
        environment = {k: v for k, v in os.environ.items() if not k.upper().startswith(('RR_', 'SDL_', 'MESA_', 'LIBGL_'))}
        environment.update(
            RR_AGENT_DIR=str(mail.resolve()), RR_NATIVE_SAVE_DIR=str(own.resolve()),
            TEMP=str(temporary), TMP=str(temporary), TMPDIR=str(temporary),
            RR_TEST_IGNORE_FOCUS='1',              # plays in the background; your own keys go to your own window
            RR_HUMAN_INPUT_DEVICE='controller', RR_PLAYER1_SCHEME='0',
            RR_VIDEO_MAXIMIZED='0', RR_NATIVE_FIXED_WINDOW='0', RR_VIDEO_WINDOW_SIZE='%dx%d' % self.config.window,
            SDL_WINDOW_NO_ACTIVATION_WHEN_SHOWN='1', SDL_HINT_WINDOW_NO_ACTIVATION_WHEN_SHOWN='1')
        if mute:
            environment['RR_TEST_MUTE_OUTPUT'] = '1'
        environment.update(self.config.environment)
        command = [str(program), '--assets', str(self.config.game.resolve())] + (['--ai-pilot'] if driver == 'game_ai' else [])
        options = {'cwd': str(self.folder), 'env': environment, 'stdin': subprocess.DEVNULL}
        if WINDOWS:
            quiet = subprocess.STARTUPINFO()
            quiet.dwFlags |= subprocess.STARTF_USESHOWWINDOW
            quiet.wShowWindow = 4                  # SW_SHOWNOACTIVATE: visible, without taking the keyboard
            options.update(startupinfo=quiet, creationflags=subprocess.CREATE_NO_WINDOW)
        else:
            options['start_new_session'] = True
            if not os.environ.get('DISPLAY'):
                command = ['xvfb-run', '-a', '-s', '-screen 0 1920x1200x24 +extension GLX', *command]
        self._log = open(self.folder / 'output.log', 'wb')
        self.process = subprocess.Popen(command, stdout=self._log, stderr=subprocess.STDOUT, **options)
        self._untie = tie(self.process) if WINDOWS else None
        self.bridge = Bridge(mail, alive=self.alive)
        try:
            self.bridge.wait_ready(90)
        except BridgeError as error:
            self.stop()
            raise SetupError(f'{error}\n{self.log_text(lines=12)}') from None
        return self

    def _stage(self):
        """The program and its libraries in the session folder, linked where the disk allows it."""
        sources = [self.config.exe] + [self.config.exe.parent / name for name in LIBRARIES if (self.config.exe.parent / name).is_file()]
        for source in sources:
            target = self.folder / source.name
            try:
                os.link(source, target)
            except OSError:
                shutil.copy2(source, target)
        return self.folder / self.config.exe.name

    def alive(self):
        return self.process is not None and self.process.poll() is None

    def stop(self, patience=25):
        """Close the game the way its window's X does; end it only if it does not answer."""
        ended = None
        if self.process is not None:
            if self.alive():
                try:
                    self.bridge.stop_file()
                    self.process.wait(patience)
                except (OSError, subprocess.TimeoutExpired):
                    if WINDOWS:
                        self.process.kill()
                    else:
                        try:
                            os.killpg(self.process.pid, signal.SIGKILL)
                        except OSError:
                            pass
                    self.process.wait(10)
                    ended = 'ended by force: it did not close when asked'
            ended = ended or f'closed, exit code {self.process.returncode}'
        if self._untie:
            self._untie()
            self._untie = None
        if self._log:
            self._log.close()
            self._log = None
        return ended or 'was not running'

    @property
    def endless(self):
        """Practice and time trials have no last lap."""
        return self.settings.get('mode', 'race') != 'race'

    # ------------------------------------------------------------------- talk
    def send(self, *lines, timeout=120.0):
        """Commands to the game; keeps the newest state and every event."""
        answer = self.bridge.send(*lines, timeout=timeout)
        self.events.extend(answer.get('events', []))
        del self.events[:-2000]
        self.state = answer
        return answer

    def picture(self, answer):
        """The bytes of a frame an answer named, removed from the mail folder."""
        frame = answer.get('frame')
        if not frame:
            return None
        path = self.folder / 'mail' / frame['file']
        data = path.read_bytes()
        path.unlink(missing_ok=True)
        return data

    def line(self):
        """The course's racing line, as the game's own AI has it."""
        answer = self.send('line')
        path = self.folder / 'mail' / answer['line_file']
        data = json.loads(path.read_text(encoding='utf-8'))
        path.unlink(missing_ok=True)
        return data

    def log_file(self):
        """On Windows the program writes RacerRevenge.log beside itself; elsewhere to its output."""
        own = self.folder / 'RacerRevenge.log'
        return own if own.is_file() else self.folder / 'output.log'

    def log_text(self, lines=60, contains=None):
        try:
            text = self.log_file().read_bytes()[-4_000_000:].decode('utf-8', 'replace')
        except OSError:
            return ''
        rows = [r for r in text.splitlines() if r and (contains is None or contains.lower() in r.lower())]
        return '\n'.join(r if len(r) <= 600 else r[:600] + ' ...' for r in rows[-lines:])

    # ------------------------------------------------------------------ menus
    def menu(self):
        if self.state.get('screen') != 'menu':
            raise BridgeError(f"the game is not in its menus (it shows: {self.state.get('screen')})")
        return self.state['menu']

    def settle(self, ticks=1500):
        self.send(f'step {ticks} until=settled,race', timeout=600)
        if self.state.get('screen') == 'menu' and not self.menu()['settled']:
            raise BridgeError(f"the {self.menu()['name']} menu did not become ready")
        return self.state

    def press(self, *names, ticks=1500):
        """One short key press in a menu, then on until the menu takes input again."""
        self.send(f'tap {controls.scancodes(names)}', f'step {ticks} min=3 until=settled,race', timeout=600)
        return self.state

    def expect(self, screen):
        name = self.menu()['name']
        if name != screen:
            raise BridgeError(f'expected the {screen} menu, but the game shows {name}')
        return self.menu()

    def choose_racer(self, choice):
        """The menu opens on the racer the save remembers: the wanted one, or Anakin, the first in
        the row. The add-on racers stand between the last and the first, so Left finds them."""
        menu = self.expect('rider')
        if choice.get('number'):
            if menu.get('addon_rider') or menu['rider'] != choice['number']:
                raise BridgeError(f"the racer menu did not open on {choice['name']}")
            return
        missed = 0
        while missed < 3:
            menu = self.press('left')['menu']
            if menu.get('addon_rider') == choice['key']:
                return
            missed = 0 if menu.get('addon_rider') else missed + 1
        raise BridgeError(f"{choice['name']} is not offered on the racer menu")

    def choose_course(self, choice, race_type, laps, racers=None):
        """The course menu worked the way a player does: its rows with Up and Down, its values
        with Left and Right. The third row holds the laps in a race and the number of racers in
        practice; a time trial has none."""
        self.expect('course')

        def go_to(row):
            for _ in range(8):
                now = self.menu()['row']
                if now == row:
                    return
                self.press('down' if now < row else 'up')
            raise BridgeError('the course menu did not reach its row')

        def turn(row, reached, limit, what, key=lambda: 'right'):
            for _ in range(limit):
                if reached():
                    return
                go_to(row)
                self.press(key())
            raise BridgeError(what)
        def kind(wanted):
            turn(2, lambda: self.menu()['race_type'] == wanted, 6, 'that kind of race is not offered here')
        kind(race_type)
        if laps is not None:
            turn(3, lambda: self.menu()['laps'] == laps, 40, f'{laps} laps cannot be chosen here',
                 lambda: 'left' if self.menu()['laps'] > laps else 'right')
        if racers is not None:
            turn(3, lambda: self.menu()['entrants'] == racers, 12, f'{racers} racers cannot be chosen here',
                 lambda: 'left' if self.menu()['entrants'] > racers else 'right')
        turn(1, lambda: self.menu().get('addon_course') == choice['key'] if choice.get('key')
             else not self.menu().get('addon_course') and self.menu()['course'] == choice['code'],
             200, f"{choice['name']} is not offered on the course menu")

    def to_lights(self, seconds_before_green=2.0):
        """On through the race's opening shots, to this long before the green light (None: to
        the green light itself)."""
        if seconds_before_green is None:
            return self.send('step 6000 until=racing,results', timeout=900)
        # The opening shots come first, with the countdown standing at its full time; then
        # it runs down by exactly one tick a tick.
        before = None
        for _ in range(600):
            race = self.state['race']
            if race['phase'] != 'countdown':
                break
            left, before, last = race['countdown'], race['countdown'], before
            if last is not None and left < last:
                self.send(f'step {max(0, round((left - seconds_before_green) * TICKS_PER_SECOND))} until=racing', timeout=300)
                break
            self.send('step 10 until=racing', timeout=300)
        return self.state

    def restart(self, seconds_before_green=2.0):
        """The same race again, through the pause menu's own Restart Race row."""
        race, me = self.state.get('race') or {}, self.state.get('player') or {}
        if self.state.get('screen') != 'race' or race.get('results') or me.get('finished') or race.get('phase') not in ('racing', 'countdown'):
            raise BridgeError('this race can no longer be restarted; stop the session and start another')
        self.send('release', 'step 4')
        for _ in range(4):  # the pause key is not taken while a fade runs
            if self.state['race']['paused']:
                break
            self.send(f"tap {controls.scancodes(['escape'])}", 'step 12')
        else:
            raise BridgeError('the pause menu did not open')
        self.send(f"tap {controls.scancodes(['down'])}", 'step 12')
        self.send(f"tap {controls.scancodes(['enter'])}", 'step 4')
        for _ in range(50):
            race = self.state['race']
            if race['phase'] == 'countdown' and not race['paused']:
                self.events.clear()
                return self.to_lights(seconds_before_green)
            self.send('step 4')
        raise BridgeError('the race did not start again')

    def to_start_line(self, course, racer, race_type=1, laps=None, until='countdown', seconds_before_green=2.0, racers=None):
        """From a fresh start to the race, held still. until: countdown (just before the
        lights go green) or racing (green)."""
        self.settle()
        menu = self.expect('main')
        for _ in range(12):
            if menu['slot'] == 1:
                break
            menu = self.press('up')['menu']
        self.press('enter')
        self.choose_racer(racer)
        self.press('enter')
        self.choose_course(course, race_type, laps, racers)
        self.settings = {'course': course, 'racer': racer, 'race_type': race_type, 'laps': laps}
        self.events.clear()
        # The load happens inside this one step; a course can take a while on a slow machine.
        self.send(f"tap {controls.scancodes(['enter'])}", 'step 20000 min=3 until=race', timeout=900)
        if self.state.get('screen') != 'race':
            raise BridgeError(f"the race did not load (the game shows: {self.state.get('screen')})")
        self.send('step 2000 until=countdown,racing', timeout=900)
        return self.to_lights(None if until == 'racing' else seconds_before_green)


def base_save(config):
    """A progress file this game wrote itself, kept in the sessions folder. The first call
    starts the game once, confirms a racer on the menu (which makes it save) and closes it."""
    if config.base_file.is_file():
        data = config.base_file.read_bytes()
        try:
            saves.check(data)
            return data
        except ValueError:
            pass
    session = Session(config, name='first-run-' + secrets.token_hex(2))
    try:
        session.launch(save=None)
        session.settle()
        for _ in range(12):
            if session.expect('main')['slot'] == 1:
                break
            session.press('up')
        session.press('enter')
        session.expect('rider')
        session.press('enter')
        own = session.folder / 'saves' / 'progress-v1.bin'
        for _ in range(100):
            if own.is_file():
                break
            session.send('step 5')
        else:
            raise SetupError('the game did not write a save of its own')
    finally:
        session.stop()
    data = own.read_bytes()
    saves.check(data)
    config.base_file.write_bytes(data)
    shutil.rmtree(session.folder, ignore_errors=True)
    return data


def tidy(config, keep=KEEP_SESSIONS):
    """Remove the oldest session folders this module made. Nothing else is touched."""
    folders = sorted((f for f in config.sessions.glob('2*-*-*') if (f / 'mail' / 'agent-session.txt').is_file()), key=lambda f: f.name)
    for folder in folders[:-keep] if keep else folders:
        shutil.rmtree(folder, ignore_errors=True)


def start(config, course='ta', racer=19, laps=None, mode='race', driver='agent', until='countdown', mute=True, seconds_before_green=2.0,
          seed=None, racers=None):
    """A new session, held at the start line. Raises before anything runs if a name is wrong.

    seed picks the game's random numbers (rivals, their grid, their luck); None draws one.
    racers is how many pods fly in practice, yours included."""
    if mode not in RACE_TYPES:
        raise ValueError('mode must be one of: ' + ', '.join(RACE_TYPES))

    def whole(name, value, most):
        if value is not None and (isinstance(value, bool) or not isinstance(value, int) or not 1 <= value <= most):
            raise ValueError(f'{name} must be a whole number from 1 to {most}')
    whole('laps', laps, 25)
    whole('racers', racers, 8)
    if laps is not None and mode != 'race':
        raise ValueError('only a race has a number of laps; practice and time trials go on until you stop')
    if racers is not None and mode != 'practice':
        raise ValueError('the number of racers can be chosen only in practice; a race has eight, a time trial one')
    chosen_course, chosen_racer = content.course(config.game, course), content.racer(config.game, racer)
    save = saves.prepared(base_save(config), chosen_racer.get('number', 19))
    tidy(config)
    session = Session(config)
    try:
        seed = secrets.randbelow(SEEDS) if seed is None else int(seed)
        session.launch(save=save, driver=driver, mute=mute, seed=seed)
        session.to_start_line(chosen_course, chosen_racer, RACE_TYPES[mode], laps, until, seconds_before_green, racers)
    except BaseException:
        log = session.log_text(lines=8)
        session.stop()
        if log and sys.exc_info()[0] is GameGone:
            raise GameGone(f'the game closed on its way to the start line. The end of its log:\n{log}') from None
        raise
    session.settings.update(mode=mode, driver=driver, seed=seed)
    return session
