"""Names for the pod's controls and the menu keys, and the command lines they become.

Driving uses the hooks' virtual gamepad with the game's first control scheme
(control_preset_rows.inc row 0; the pad positions are the ones selected_control_input50ky.h
maps to that row). Menus use the ordinary keyboard keys. Both arrive in the game exactly
where a real pad and a real keyboard do.
"""
from __future__ import annotations

# SDL game controller buttons and axes.
A, B, X, Y, BACK, START, LEFT_SHOULDER, RIGHT_SHOULDER = 0, 1, 2, 3, 4, 6, 9, 10
FULL = 32767

HELD_BUTTONS = {'throttle': A, 'brake': X, 'powerslide': RIGHT_SHOULDER, 'look_left': B, 'look_right': LEFT_SHOULDER}
TAPPED_BUTTONS = {'camera': Y, 'reset': BACK, 'pause': START}
STICKS = ('steer', 'pitch', 'lean')
TRIGGERS = ('boost', 'repair')
SWITCHES = tuple(HELD_BUTTONS) + TRIGGERS

# SDL scancodes, for menus and for anything the names above do not cover.
KEYS = {
    'enter': 40, 'escape': 41, 'backspace': 42, 'tab': 43, 'space': 44, 'up': 82, 'down': 81, 'left': 80, 'right': 79,
    'lshift': 225, 'f5': 62, 'f12': 69,
    **{chr(ord('a') + i): 4 + i for i in range(26)}, **{str(d): 30 + (d - 1) % 10 for d in range(10)},
}


class ControlError(ValueError):
    pass


def _share(name, value):
    if isinstance(value, bool) or not isinstance(value, (int, float)) or not -1 <= value <= 1:
        raise ControlError(f'{name} must be a number from -1 to 1')
    return float(value)


def pad_line(steer=0.0, pitch=0.0, lean=0.0, **switches):
    """The held state of every driving control. What is not named is released.

    steer: -1 full left, 1 full right. pitch: 1 pushes the nose control up (the game's
    "pitch up" key), -1 down. lean: -1 left, 1 right (only matters in zero gravity).
    """
    unknown = set(switches) - set(SWITCHES)
    if unknown:
        raise ControlError('unknown control: ' + ', '.join(sorted(unknown)))
    axes = [round(_share('steer', steer) * FULL), round(-_share('pitch', pitch) * FULL), round(_share('lean', lean) * FULL), 0,
            FULL if switches.get('repair') else 0, FULL if switches.get('boost') else 0]
    buttons = sorted(code for name, code in HELD_BUTTONS.items() if switches.get(name))
    return ' '.join(['pad', *map(str, axes), *([','.join(map(str, buttons))] if buttons else [])])


def tap_line(names):
    """A short press (two ticks) of pad buttons such as camera and reset."""
    codes = []
    for name in names:
        if name not in TAPPED_BUTTONS:
            raise ControlError(f'{name} cannot be tapped; use one of: ' + ', '.join(TAPPED_BUTTONS))
        codes.append(TAPPED_BUTTONS[name])
    return 'padtap ' + ','.join(map(str, sorted(set(codes))))


def scancodes(names):
    codes = []
    for name in names:
        key = KEYS.get(str(name).lower())
        if key is None:
            raise ControlError(f'unknown key: {name}')
        codes.append(key)
    return ','.join(map(str, sorted(set(codes))))
