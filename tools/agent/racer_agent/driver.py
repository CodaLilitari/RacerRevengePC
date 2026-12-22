"""A plain driver for tests and demonstrations: it follows the racing line the hooks report.

It uses nothing an agent does not have: the state in, the named controls out. It is not the
game's own AI (driver "game_ai" is) and it is not clever; it exists so that one call can show
whether a course can be driven from start to finish, and as a worked example.
"""
from __future__ import annotations

import math

from . import controls

TICKS = 4                # one decision every 64 ms


class Orders:
    """What whoever is in charge wants from the driver."""

    def __init__(self, offset=0.0, boost='auto', repair_at=0.45, top_speed=None):
        self.offset, self.boost, self.repair_at, self.top_speed = float(offset), boost, float(repair_at), top_speed


class Hands:
    """No hands on the controls: for watching the game's own pilot."""

    def decide(self, state):
        return {}, []


class LineDriver:
    def __init__(self, orders=None):
        self.orders = orders or Orders()
        self.slow_ticks = 0
        self.last_reset = -10_000

    def aim(self, state, reach):
        """Bearing in degrees to the point `reach` feet along the line, right positive."""
        offset, legs = self.orders.offset, [(0.0, 0.0, 0.0)]  # feet along the line, ahead, right
        for node in state['line']['ahead']:
            legs.append((node['ft'], node['ahead_ft'], node['right_ft']))
            if node['ft'] >= reach:
                break
        if len(legs) < 2:
            return 0.0
        (a_ft, a_ahead, a_right), (b_ft, b_ahead, b_right) = legs[-2], legs[-1]
        share = min(1.0, (reach - a_ft) / max(1.0, b_ft - a_ft))
        ahead, right = a_ahead + (b_ahead - a_ahead) * share, a_right + (b_right - a_right) * share
        if offset:  # a point beside the line, square to its direction there
            along, across = b_ahead - a_ahead, b_right - a_right
            length = max(1.0, math.hypot(along, across))
            ahead, right = ahead - across / length * offset, right + along / length * offset
        return math.degrees(math.atan2(right, ahead))

    def decide(self, state):
        """(held controls, taps) for the next few ticks."""
        me, tick, orders = state['player'], state['clock']['ticks'], self.orders
        if not state.get('line') or not state['line']['ahead']:
            return {'throttle': True}, []
        speed = me['speed_mph'] * 1.46667
        near = self.aim(state, max(110.0, min(420.0, speed * 0.45)))
        far = self.aim(state, max(250.0, speed * 1.1))
        held = {'steer': max(-1.0, min(1.0, near / 16.0)), 'throttle': True}
        if abs(far) > 38 and me['speed_mph'] > 230:
            held.update(throttle=False, brake=abs(far) > 55)
        if orders.top_speed and me['speed_mph'] > orders.top_speed:
            held['throttle'] = False
        if max(me['damage'].values()) >= orders.repair_at < 1 and not me['wrecked']:
            held['repair'] = True
        elif orders.boost == 'auto' and held['throttle'] and abs(far) < 7 and me['heat'] < 0.7 and me['speed_mph'] > 250:
            held['boost'] = True
        self.slow_ticks = self.slow_ticks + TICKS if me['speed_mph'] < 25 and state['race']['seconds'] > 3 else 0
        if (self.slow_ticks > 130 or me['wrong_way']) and tick - self.last_reset > 400:
            self.last_reset, self.slow_ticks = tick, 0
            return {'throttle': True}, ['reset']
        return held, []


def words(state, endless=False):
    """One line for a progress note. endless: practice and time trials have no last lap."""
    me, race = state.get('player'), state.get('race')
    if not me or not race:
        return state.get('screen', '')
    lap = f"lap {me['laps_done'] + 1}" if endless else f"lap {min(me['laps_done'] + 1, race['laps'])} of {race['laps']}"
    return f"{race['seconds']:.0f} s, {lap}, place {me['place']}, {me['speed_mph']:.0f} mph"


def drive(session, seconds, driver=None, until=('finished', 'results'), paced=False, watch=None):
    """Drive up to `seconds` of game time. Returns the last state.

    watch(state) is called after every decision and may return True to stop."""
    driver = driver or LineDriver()
    state = session.state
    left = int(seconds * 62.5)
    while left > 0:
        if state.get('screen') != 'race' or not state.get('player'):
            state = session.send('step 1')
            left -= 1
            continue
        held, taps = driver.decide(state)
        lines = [controls.pad_line(**held)] + ([controls.tap_line(taps)] if taps else [])
        state = session.send(*lines, f"step {min(TICKS, left)}{' real' if paced else ''} until={','.join(until)}", timeout=300)
        left -= max(1, state['clock']['stepped'])
        if state['clock'].get('stopped_by') in until or (watch and watch(state)):
            break
    session.send('release')
    return state
