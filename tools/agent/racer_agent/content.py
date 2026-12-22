"""What there is to race: the disc's courses and racers, and the installed add-ons."""
from __future__ import annotations

import json
from pathlib import Path

# Course code, name and planet as the original menus show them.
COURSES = {
    'ta': ('The Mos Espa Open', 'Tatooine'), 'tb': ('The Badlands', 'Tatooine'), 'tc': ('Boonta Eve Classic', 'Tatooine'),
    'sa': ('Soro Suub Facility', 'Sullust'), 'sc': ('Serres Sarrano', 'Sullust'),
    'ma': ("Orotoru G'am", 'Mon Calamari'), 'mb': ('The Ballast Complex', 'Mon Calamari'), 'mc': ('The Grand Reefs', 'Mon Calamari'),
    'ga': ('Watchtower Run', 'Gamorr'), 'gb': ('Ruins of Carnuss Gorguul', 'Gamorr'), 'gc': ('The Citadel', 'Gamorr'),
    'ra': ('The Brightlands', 'Ryloth'), 'rc': ('The Nightlands', 'Ryloth'),
}
# Pod number and racer, from the disc's UIRIDER.RES and the names the race shows.
RACERS = {
    1: 'Anakin Skywalker (Episode I)', 2: 'Ben Quadinaros', 3: 'Clegg Holdfast', 4: 'Dud Bolt', 7: 'Gasgano', 8: 'Mars Guo',
    9: 'Mawhonic', 10: 'Aldar Beedo', 11: 'Ody Mandrell', 12: 'Shrivel Braittrand', 14: 'Sebulba (younger)',
    15: 'Teemto Pagalies', 16: 'Wan Sandage', 17: 'Scorch Zanales', 18: 'Sebulba', 19: 'Anakin Skywalker', 20: 'Occo Ninebar',
    21: 'Darth Maul', 22: 'Knire Dark', 23: 'Kraid Nemesso', 24: 'Tzidik Wrantojo', 25: 'Watto', 26: 'Darth Vader',
}


class ContentError(ValueError):
    pass


def _plain(text):
    return ''.join(c for c in str(text).lower() if c.isalnum())


def _shown(item, package):
    """The package's own name; with several items in one package, the item's menu name."""
    if len(package.get('items') or []) == 1 and package.get('name'):
        return str(package['name'])
    english = (package.get('strings') or {}).get('english') or {}
    return str(english.get(item.get('name_key')) or package.get('name') or package['id'])


def add_ons(game):
    """Every add-on course and racer in <game>/DLC, from the packages' own dlc.json files.

    The game checks each package again when it starts; one it refuses is simply not offered
    on its menus."""
    courses, racers, unreadable = [], [], []
    root = Path(game) / 'DLC'
    for file in sorted(root.glob('*/dlc.json')) if root.is_dir() else []:
        try:
            package = json.loads(file.read_text(encoding='utf-8-sig'))
            identity = str(package['id'])
            for item in package.get('items') or []:
                kind = item.get('kind')
                row = {'key': f"{identity}/{item['id']}", 'name': _shown(item, package), 'package': identity}
                if kind == 'course':
                    row['code'] = str(item.get('code', '')).lower()
                    courses.append(row)
                elif kind == 'pod':
                    racers.append(row)
        except (OSError, ValueError, KeyError, TypeError, AttributeError):
            unreadable.append(file.parent.name)
    return {'courses': courses, 'racers': racers, 'unreadable': unreadable}


def listing(game):
    extra = add_ons(game)
    return {
        'courses': [{'code': code, 'name': name, 'planet': planet} for code, (name, planet) in COURSES.items()],
        'racers': [{'number': number, 'name': name} for number, name in RACERS.items()],
        'add_on_courses': extra['courses'], 'add_on_racers': extra['racers'],
        **({'unreadable_packages': extra['unreadable']} if extra['unreadable'] else {}),
    }


def _pick(wanted, rows, what, whole_name_first=False):
    """The one row this names: exactly, else at the start of a word, else anywhere in a name.

    whole_name_first: "Sebulba" is Sebulba, not "Sebulba (younger)"."""
    text = _plain(wanted)
    if not text:
        raise ContentError(f'name a {what}')
    names = lambda r: [r['name'], r['name'].split(' (')[0]]
    starts = lambda r: [_plain(n[i:]) for n in names(r) for i in range(len(n)) if i == 0 or not n[i - 1].isalnum()]
    tests = (*((lambda r: text == _plain(r['name']),) if whole_name_first else ()),
             lambda r: text in {_plain(v) for v in (*r['ids'], *names(r))},
             lambda r: any(s.startswith(text) for s in starts(r)),
             lambda r: len(text) > 2 and any(text in _plain(v) for v in (*r['ids'], *names(r))))
    for test in tests:
        found = [r for r in rows if test(r)]
        if len(found) == 1:
            return {k: v for k, v in found[0].items() if k != 'ids'}
        if found:
            raise ContentError(f'"{wanted}" could be: ' + '; '.join(f"{r['name']} = {r['ids'][0]}" for r in found))
    raise ContentError(f'no {what} matches "{wanted}"; list_content shows what there is')


def course(game, wanted):
    """{'code': 'ta', ...} for a stock course or {'key': 'package/item', ...} for an add-on."""
    rows = [{'ids': (code,), 'code': code, 'name': name} for code, (name, _) in COURSES.items()]
    rows += [{'ids': (r['key'], r['code'], r['package']), 'key': r['key'], 'code': r['code'], 'name': r['name']} for r in add_ons(game)['courses']]
    return _pick(wanted, rows, 'course')


def racer(game, wanted):
    """{'number': 19, ...} for a stock racer or {'key': 'package/item', ...} for an add-on."""
    rows = [{'ids': (str(number), f'{number:02d}'), 'number': number, 'name': name} for number, name in RACERS.items()]
    rows += [{'ids': (r['key'], r['package']), 'key': r['key'], 'name': r['name']} for r in add_ons(game)['racers']]
    return _pick(wanted, rows, 'racer', whole_name_first=True)
