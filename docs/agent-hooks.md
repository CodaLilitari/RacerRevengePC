# Agent hooks

Our copy of the game can be run, seen, driven and read by a program outside it: an AI
agent, a test, a shell script. This page is for whoever writes that program. To let Claude
or another MCP client play, `tools/agent` already has everything; see "The MCP server".

These hooks exist only in the CodaLilitari fork. They are not part of the original game and
not meant for GTTeancum's repository.

## What they may and may not do

- Off by default, and off means off. The game looks for them once, at its start, and without
  a prepared session folder runs exactly as before. A normal double-click start on Windows
  clears every `RR_` variable first, so it can never turn them on.
- They talk through files in that one folder. There is no network port.
- They drive only through the input a real keyboard and a real gamepad arrive by. They never
  write a racer, a lap, a menu or any other game state, so an agent can do nothing a player
  cannot.
- They can hold the game still and move it on in exact 16 ms steps. They do that by standing
  in for the one clock the game reads (`src/game/host_time_source50ra.h`); the game's own
  code runs the same either way.
- If the hooks themselves ever fail, they switch off, say so in the log, and let the game
  run on.

## Starting a session

1. Make a new empty folder and write `agent-session.txt` into it:

   ```
   rr-agent-1
   hold
   idle 1800
   seed 12345
   ```

   The first line is needed. `hold` starts the game standing still. `idle` closes a held game
   that has had no command for that many seconds (0: never; default 1800). `seed` picks the
   game's random numbers, 0 to 86400000, and counts only together with `hold`.
2. Start the agent build with `RR_AGENT_DIR` set to that folder's full path.
3. Wait for `ready.json`.

Useful beside it: `RR_NATIVE_SAVE_DIR` for a save of its own, `RR_TEST_IGNORE_FOCUS=1` to
play in the background, `RR_TEST_MUTE_OUTPUT=1` for no sound, and `RR_HUMAN_INPUT_DEVICE=controller`
with `RR_PLAYER1_SCHEME=0` so that the pad layout below is the one in force.

## Commands and answers

Command number *n* is the file `command-n.txt`, counted from 1. Write it under another name
and rename it, so the game never reads half a file. The first line names the protocol and the
number; the other lines run in order:

```
rr-agent-1 7
pad 8000 0 0 0 0 32767 0
step 31 until=hit,lap
```

The answer is `response-n.json`, and it appears once every line has run. A line that is wrong
is named in `error`, `ok` is false, and the lines after it do not run. Creating a file called
`stop` closes the game at any time, also while it loads.

| Line | What it does |
|---|---|
| `state` | Nothing; for an answer without moving the game. |
| `step N [real] [min=M] [until=a,b]` | Moves the game N ticks of 16 ms, then holds it. `real` keeps real speed; otherwise it runs as fast as it can. `until` stops early, but not before `min` ticks (default 1). |
| `hold`, `run` | Stand still; run in real time. |
| `keys 26,80` | The keyboard keys that are down from now on, as SDL scancodes. `keys` alone lets go. |
| `tap 40` | Presses these keys for two ticks. |
| `pad LX LY RX RY LT RT [buttons]` | The gamepad from now on: sticks -32768 to 32767, triggers 0 to 32767, SDL button numbers with commas. |
| `padtap 3` | Presses these pad buttons for two ticks. |
| `release` | Lets go of everything. |
| `lease MS` | While running in real time, input that is not renewed is let go after this long (default 2000). A program that hangs does not leave the throttle down. |
| `capture [WIDTH]` | Writes the last finished picture to `frame-n.ppm` (binary PPM), no wider than this (default 640). |
| `line` | Writes the course's racing line to `line-n.json`. |
| `quit` | Closes the game. |

Words for `until`:

- `settled` (a menu is open and takes input), `menu`, `race`, `countdown`, `racing` (the light
  is green), `finished` (your race is over: at the line, wrecked, or out because an engine is gone,
  which the wreck follows two seconds later), `results` (the results have begun; they fade in, so
  a picture shows the table a second later)
- `lap` (you completed one), `hit` (0.05 more damage on one side), `place` (yours changed and
  stayed so for half a second), `wreck` (yours), `knockout` (someone else's), `finish` (yours)

With the first control scheme the pad is: A (0) throttle, X (2) brake, right trigger boost,
left trigger repair, right shoulder (10) powerslide, B (1) look left, left shoulder (9) look
right, Y (3) camera, Back (4) back on the course, Start (6) pause, left stick steering and
pitch, right stick lean.

## What an answer holds

Right is positive everywhere. Feet, miles per hour, seconds, degrees; damage and heat from 0
to 1.

- `clock`: `mode`, `ticks` and `game_seconds` since the start, `stepped` and `stopped_by` for
  the last step.
- `screen`: `starting`, `loading`, `menu` or `race`, with `menu` or the parts below.
- `race`: course code, phase (`countdown`, `racing`, `complete`), seconds, laps, racers,
  `paused`, `results`.
- `player`: place, laps done, speed, damage on the left and right engine, heat, boost, lap
  times, position and direction in world feet, bank and pitch.
- `line`: where you are on the racing line the game's own pilots use (`right_of_line_ft`,
  `line_bearing_deg`, `to_finish_ft`) and the next twelve points of it: how far, how much to the
  right, which way the course bends there, and how much room the course file gives on both sides.
- `rivals`: name, place, laps, `gap_ft` along the course, and where each one is seen from your
  cockpit (`ahead_ft`, `right_ft`).
- `standings`, while the results are on screen: the table as the game shows it. It estimates the
  time of a racer who is still on the course.
- `events` since the last answer: `race_loaded`, `go`, `lap`, `hit`, `place`, `wreck`,
  `engine_lost`, `finish`, `wrong_way`, `overheated`.

## The same race twice

With `hold`, the same `seed` and the same commands, the game plays the same race again, down to
the last figure. That makes a bad moment repeatable: note the seed and the commands, change the
code, and drive the same race into it. Input is what must match, so step by ticks and do not
use `run`.

## The MCP server

`tools/agent/server.py` offers all of this as MCP tools over standard input and output. It
needs Python 3.10 or later and nothing else.

```
python tools/agent/server.py --exe PATH/RacerRevengePC-agent.exe --game PATH/game --sessions PATH/sessions
```

`--game` is the installed game (the folder with TRACKS, PODS, UI and DLC); it is only read.
Each session gets its own folder below `--sessions`, with its own save, in which every course
and racer is open. The newest twelve are kept.

| Tool | For |
|---|---|
| `engine_doctor`, `list_content` | Is everything in place; which courses and racers are there |
| `session_start`, `session_stop`, `session_restart` | A race, held at the start; close it; the same race again |
| `session_step` | Fly by hand: controls for so many seconds, then the race stands still |
| `session_autodrive` | A simple line follower with your orders |
| `session_input` | Keys, for menus and the pause screen |
| `session_state`, `session_capture`, `session_map`, `race_report`, `session_logs` | Read, look (all of the picture or a part close up), course map, how the race went, the game's log |
| `run_scenario` | Start, race, report and close in one call, for checking a course |

The same parts work from a script:

```python
import sys; sys.path.insert(0, 'tools/agent')
from racer_agent import controls, driver, game

config = game.Config('RacerRevengePC-agent.exe', 'game', 'sessions')
session = game.start(config, course='bantha', racer='sebulba', laps=1, seed=12345)
try:
    state = session.send(controls.pad_line(steer=0.3, throttle=True), 'step 62 until=hit')
    state = driver.drive(session, seconds=300)
    print(state['player'])
finally:
    session.stop()
```

## Building and checking

The hooks are always compiled in: `platform/linux/native/agent_bridge50ra.cpp` is in both
source lists. Name the program built from this branch `RacerRevengePC-agent`, so nobody mistakes
it for the released game. `tools/agent/pack.py` makes an extension for the Claude app that starts
the server. Two checks need no game data:

- `tests/native/agent_bridge_check.cpp`: the game's half on its own, with the clock, the input,
  the until words and the refusals.
- `python -m unittest discover -s tools/agent/tests`: the server's half against a stand-in game.

## Known limits

- One session at a time.
- Practice and time trials have no last lap: they go on until you stop, as in the game itself.
  `run_scenario` ends them after the laps you name.
- The game draws every tick it steps, so the picture sets the speed. Without a graphics card
  that is several times slower than real time.
- The racing line's room to the left and right is what the course file says. It is a guide, not
  a wall: on some courses the road is narrower or wider there.
- Without a real display driver (Xvfb), the racer menu cannot move from one of the disc's racers
  to another. The server does not need that: its save remembers the racer, and add-on racers stand
  next to the first one.
