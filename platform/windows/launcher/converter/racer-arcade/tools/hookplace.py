#!/usr/bin/env python3
r"""List the extra static objects each Racer Arcade course places from code.

    python -I hookplace.py IMG_DIR NOTES_DIR
Writes NOTES_DIR\race-hooks.txt, the placement list a2r\trk_hookobjects.py reads.

A landscape record holds a routine at +44 (race-data.md 15). The game calls it once with r4 = 1
to load objects, then every frame with r4 = 0 to draw them:

    f_0C149314(object id) -> handle      kept in a static
    f_0C146F3A(ctx, handle, x, y, z, a)  r4, r5, fr4..fr7
    f_0C149908() -> race state           word +88 = laps finished (0C14A01E adds 1 and files the lap
                                         time at +784 + 4 * lap)

The positions exist only as constants in that code, so this runs the routine itself: a small
SH-4 interpreter, the three functions above modelled, every other call answered with 0. One path
for every course: the routine comes from the course's own landscape record, and a course that
places nothing gets an empty list. An instruction it does not know stops the run.

"place" lines are what the arcade draws on the first lap. A draw that only happens on a later lap
is listed as "lap N" (the lap lamps on the start gantry), and a draw the routine contains but no
lap reaches is listed as "skipped", so nothing is left out silently.
"""
import os
import struct
import sys

BASE = 0x0C00FC00
COURSE_TABLE, LANDSCAPE_TABLE = 0x0C3E4B30, 0x0C3E7FF8
COURSES = 5
LOAD, PLACE, RACE_STATE = 0x0C149314, 0x0C146F3A, 0x0C149908
LAPS_FINISHED, LAPS = 88, 3                 # word in the race state; one lamp per lap
STACK, STATE, RETURN = 0x0DFF0000, 0x0E000000, 0xFFFFFFFE
STEP_LIMIT = 20000
M32 = 0xFFFFFFFF


def s8(v):
    return v - 256 if v & 0x80 else v


def s12(v):
    return v - 4096 if v & 0x800 else v


def as_float(bits):
    return struct.unpack('<f', struct.pack('<I', bits))[0]


def number(v):
    """Plain decimal, never an exponent: the reader accepts digits, a dot and a minus sign."""
    return ('%.9f' % v).rstrip('0').rstrip('.')


class Routine:
    """Runs one routine. Registers hold raw 32-bit values, floating-point registers included."""

    def __init__(self, image):
        self.image = image
        self.ram = {}          # statics the routine writes; anything else outside the image reads 0
        self.loads = {}        # handle -> object id
        self.places = []       # (call address, object id, x, y, z, a) of the last draw

    def read(self, a, size=4):
        a &= M32
        if a in self.ram:
            return self.ram[a]
        o = a - BASE
        return int.from_bytes(self.image[o:o + size], 'little') if 0 <= o <= len(self.image) - size else 0

    def call(self, target, site, r, f):
        r[0] = 0
        if target == LOAD:
            handle = 0x0F000000 + 0x100 * (len(self.loads) + 1)     # outside every address the game uses
            self.loads[handle] = r[4]
            r[0] = handle
        elif target == PLACE:
            if r[5] not in self.loads:
                raise SystemExit('hookplace: %08X draws an object the routine never loaded' % site)
            self.places.append((site, self.loads[r[5]], *(as_float(f[i]) for i in (4, 5, 6, 7))))
        elif target == RACE_STATE:
            r[0] = STATE

    def draw(self, entry, laps_finished):
        self.ram[STATE + LAPS_FINISHED] = laps_finished
        self.places = []
        self.run(entry, load=False)
        return self.places

    def run(self, entry, load):
        r, f = [0] * 16, [0] * 16
        r[4], r[15] = int(load), STACK
        pc, pr, t, pending = entry, RETURN, 0, None
        for _ in range(STEP_LIMIT):
            if pc == RETURN:
                return
            op = self.read(pc, 2)
            n, m, lo, imm = op >> 8 & 15, op >> 4 & 15, op & 15, op & 0xFF
            hi, here, target = op >> 12, pc, None
            if op == 0x0009:                                        # nop
                pass
            elif op == 0x000B:                                      # rts
                target = ('jump', pr)
            elif hi == 0xE:                                         # mov #imm,Rn
                r[n] = s8(imm) & M32
            elif hi == 0x7:                                         # add #imm,Rn
                r[n] = (r[n] + s8(imm)) & M32
            elif hi == 0x9:                                         # mov.w @(disp,pc),Rn
                v = self.read(pc + 4 + imm * 2, 2)
                r[n] = (v - 0x10000 if v & 0x8000 else v) & M32
            elif hi == 0xD:                                         # mov.l @(disp,pc),Rn
                r[n] = self.read((pc & ~3) + 4 + imm * 4)
            elif hi == 0x5:                                         # mov.l @(disp,Rm),Rn
                r[n] = self.read(r[m] + lo * 4)
            elif hi == 0x1:                                         # mov.l Rm,@(disp,Rn)
                self.ram[(r[n] + lo * 4) & M32] = r[m]
            elif hi == 0xA or hi == 0xB:                            # bra, bsr
                target = ('jump' if hi == 0xA else 'call', pc + 4 + s12(op & 0xFFF) * 2)
            elif op >> 8 == 0xC7:                                   # mova @(disp,pc),r0
                r[0] = (pc & ~3) + 4 + imm * 4
            elif op >> 8 == 0x88:                                   # cmp/eq #imm,r0
                t = int(r[0] == s8(imm) & M32)
            elif op >> 8 in (0x89, 0x8B, 0x8D, 0x8F):               # bt, bf, bt/s, bf/s
                if t == (op >> 8 in (0x89, 0x8D)):
                    where = pc + 4 + s8(imm) * 2
                    if op >> 8 in (0x8D, 0x8F):
                        target = ('jump', where)
                    else:
                        pc = where
                        continue
            elif hi == 0x4 and imm in (0x0B, 0x2B):                 # jsr, jmp @Rn
                target = ('call' if imm == 0x0B else 'jump', r[n])
            elif hi == 0x4 and imm == 0x22:                         # sts.l pr,@-Rn
                r[n] = (r[n] - 4) & M32
                self.ram[r[n]] = pr
            elif hi == 0x4 and imm == 0x26:                         # lds.l @Rn+,pr
                pr = self.read(r[n])
                r[n] = (r[n] + 4) & M32
            elif hi == 0x2 and lo in (2, 6):                        # mov.l Rm,@Rn and @-Rn
                v = r[m]
                if lo == 6:
                    r[n] = (r[n] - 4) & M32
                self.ram[r[n]] = v
            elif hi == 0x2 and lo == 8:                             # tst Rm,Rn
                t = int(r[n] & r[m] == 0)
            elif hi == 0x3 and lo in (0, 3, 7):                     # cmp/eq, cmp/ge, cmp/gt Rm,Rn (signed)
                a, b = ((v ^ 0x80000000) for v in (r[n], r[m]))
                t = int(a == b if lo == 0 else a >= b if lo == 3 else a > b)
            elif hi == 0x3 and lo in (8, 0xC):                      # sub, add Rm,Rn
                r[n] = (r[n] - r[m] if lo == 8 else r[n] + r[m]) & M32
            elif hi == 0x6 and lo == 3:                             # mov Rm,Rn
                r[n] = r[m]
            elif hi == 0x6 and lo in (2, 6):                        # mov.l @Rm,Rn and @Rm+
                v = self.read(r[m])
                if lo == 6:
                    r[m] = (r[m] + 4) & M32
                r[n] = v
            elif hi == 0x0 and lo == 0x6:                           # mov.l Rm,@(r0,Rn)
                self.ram[(r[0] + r[n]) & M32] = r[m]
            elif hi == 0x0 and lo == 0xE:                           # mov.l @(r0,Rm),Rn
                r[n] = self.read(r[0] + r[m])
            elif hi == 0xF and lo == 0xC:                           # fmov FRm,FRn
                f[n] = f[m]
            elif hi == 0xF and lo in (8, 9):                        # fmov.s @Rm,FRn and @Rm+
                f[n] = self.read(r[m])
                if lo == 9:
                    r[m] = (r[m] + 4) & M32
            elif hi == 0xF and lo in (0xA, 0xB):                    # fmov.s FRm,@Rn and @-Rn
                if lo == 0xB:
                    r[n] = (r[n] - 4) & M32
                self.ram[r[n]] = f[m]
            elif hi == 0xF and imm in (0x8D, 0x9D):                 # fldi0, fldi1
                f[n] = 0 if imm == 0x8D else 0x3F800000
            else:
                raise SystemExit('hookplace: instruction %04X at %08X is not supported' % (op, pc))
            pc += 2
            if pending:                                             # the delay slot has run: branch now
                kind, where, site = pending
                pending = None
                if kind == 'call':
                    self.call(where, site, r, f)
                else:
                    pc = where
            elif target:
                pending = (*target, here)
        raise SystemExit('hookplace: routine %08X did not return' % entry)


def draws_in(image, entry, end):
    """Every call to the placement function between two addresses, reached or not."""
    out = []
    for a in range(entry, end, 2):
        op, = struct.unpack_from('<H', image, a - BASE)
        if op >> 12 == 0xB and a + 4 + s12(op & 0xFFF) * 2 == PLACE:
            out.append(a)
    return out


def main():
    img, notes = sys.argv[1:3]
    with open(os.path.join(img, 'eprom.bin'), 'rb') as fh:
        image = fh.read(0x400000)
    words = lambda a, n: struct.unpack_from('<%dI' % n, image, a - BASE)
    hooks = {}
    for course in range(COURSES):
        landscape = words(COURSE_TABLE + 12 * course, 1)[0]
        hooks[course] = words(LANDSCAPE_TABLE + 52 * landscape + 44, 1)[0]
    # A routine ends where the next one starts: the +44 and +48 routines and the function after them.
    starts = sorted({h for h in hooks.values() if h} |
                    {words(LANDSCAPE_TABLE + 52 * n + 48, 1)[0] for n in range(COURSES)} - {0})
    lines = ['Static objects placed by each landscape +44 routine. Generated by tools\\hookplace.py.',
             'fr4..7 = x, y, z, uniform scale (trk_hookobjects.py).', '']
    for course, hook in hooks.items():
        if not hook:
            lines += ['course %d: no routine' % course, '']
            continue
        run = Routine(image)
        run.run(hook, load=True)
        laps = [run.draw(hook, n) for n in range(LAPS)]
        lines.append('== hook f_%08X course %d loads %d objects' % (hook, course, len(run.loads)))
        for n, places in enumerate(laps):
            for p in places:
                if n and p in laps[n - 1]:
                    continue
                site, obj, *where = p
                name = 'E%d' % (obj & 0x3FFFFFFF) if obj & 0x40000000 else '%d' % obj
                lines.append('  %s @%08X obj %s fr4..7 = %s' % ('lap %d' % (n + 1) if n else 'place', site, name,
                                                                ', '.join(map(number, where))))
        end = next((s for s in starts if s > hook), hook + 0x800)
        reached = {p[0] for places in laps for p in places}
        lines += ['  skipped @%08X not drawn on any lap' % site for site in draws_in(image, hook, end) if site not in reached]
        lines.append('')
    with open(os.path.join(notes, 'race-hooks.txt'), 'w', encoding='ascii', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print('race-hooks.txt: %d placements' % sum(ln.startswith('  place') for ln in lines))


if __name__ == '__main__':
    main()
