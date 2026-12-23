r"""A test drive for the route: the way a pod takes when one of Revenge's pilots drives it, and a route that keeps it off the walls.

The pilots aim at the middle of the route nodes ahead (171FE0, with the way of 0.7 s and of 0.2 s, 172380) and steer by the angle to that point
(172E60). So eight pods take nearly the same way, and a post beside it stops one after the other. The steering here is the port's
(ai_driving50iv.h, ai_runtime50iv.h), and so is the slide on ice (native_surface_traction50st.h) [A]. How a pod turns, gains speed, flies and
slides along a wall is fitted to laps recorded in the port [G].

Against recorded laps of one pod on three courses, with nothing corrected on the way: half of the lap within 15 ft of the recorded way, 80 %
within 22 ft, 95 % within 49 ft; the height within 3 ft for 80 % and within 16 ft for 95 %.
"""
import math
import random

import numpy as np

STEP_S = 1.0 / 20
MOST_STEPS = 12000                         # ten minutes: no lap takes that long
LOOKAHEAD_S, NEAR_S = 0.7, 0.2             # .tun Lookahead of the physics class donors; 0x3E4CCCCD at 172380
TURN_LAG_S, GRIP = 0.22, 18.0              # s until the pod turns as the stick says; 1/s, the way follows the nose
# the pods that must get through: (top speed in mph, rad/s with the stick held over, GRIP in the air). Recorded pods turn at 1.33 up to 400 mph
# and at about 1.2 above, and in the air at 4 on fast jumps and at 1 on slow ones. The third pod stands for those that come out of a bend or off
# a jump wide [G]
PODS = ((600.0, 1.33, 4.0), (460.0, 1.33, 4.0), (600.0, 1.1, 1.0))
AIR_STEPS = 2                              # in the air: longer than so many steps off the floor
GAIN_FROM_MPH = 435.0                      # 172E60: the gain grows from 3 to 5 over 300 mph for angles over 0.2 rad
ACCEL = ((280, 320, 360, 400, 440, 480, 520, 555), (209, 187, 164, 136, 105, 68, 25, 0))   # mph -> mph/s, straight on
TURN_DRAG, BRAKE = 165.0, 250.0            # mph/s with the stick held over; mph/s above the speed limit
GAINS = [float(np.interp(v, *ACCEL)) for v in range(1200)]
FPS = 22.0 / 15                            # mph -> ft/s
HOVER_FT = 9.0                             # the pod's own height over the floor
WIDE_GATE_FT = 500.0                       # a node counts as passed this far beyond its lane
GRAVITY = 109.0                            # ft/s2; this and the next two lines from recorded laps on eleven courses
HALF_POD_FT, SLIDES, SLIDE = 14.0, 0.57, 0.72   # at a wall: distance; a pod slides on with 0.72 of its speed below 55 degrees and stops above
HOLD_FT, HOLD, RISE_LAG_S = 45.0, 1600.0, 0.1   # so close over the floor a pod is pulled down harder (ft/s2): it leaves the road only on long ramps
ICE_GRIP, GRIP_PER_S = 0.2, 0.5            # native_surface_traction50st.h: on an N64 Slip floor the grip goes to 0.2, by 0.5 a second
GRIPS = ((0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9), (0.403, 1.04, 2.2, 4.06, 6.81, 10.7, 16.0, 23.0))   # grip -> how fast (1/s) the sideways slide dies away
POD_FT = 8.0                               # height of the walls that count, over the floor or the bottom of a flying pod
EDGE_FT = 6.5                              # a pod that flies over a gap and comes in lower than this under the far edge runs into it: recorded pods
                                           # got over 6 ft under it and stopped 7.3 ft under it
WANT_FT = 60.0                             # clearance the way should have: half a pod, what the model is off, and a push by another pod [G]
TIGHT_FT = 40.0                            # below this a place is worked on [G]
SHIFTS_FT = (15.0, -15.0, 30.0, -30.0, 50.0, -50.0, 80.0, -80.0, 120.0, -120.0, 160.0, -160.0)
MOST_FT = 160.0                            # a node stays this close to where it was [G]
SLOWER_MPH = (400.0, 300.0, 240.0)         # speed limits tried where the road is too narrow for the bend; the pilots keep to 200 at least (MyMinSpeed)
CRASH, LOST = -60.0, -180.0                # "clearance" of a pod that goes through a wall, and of one that is lost
FALL_FT, FALL_S = 250.0, 1.5               # a pod this far below the road, or off it this long, is lost and starts again from the node [G]
LOST_S = 6.0                               # and so is one that circles round a node this long [G]
SECOND = 1e5                               # what a second of the race is worth: about as much as 60 ft of way 20 ft from a wall [G]
SHARP, FAULT = math.radians(75.0), 1e5     # a sharper turn between two links leads pods in circles; what it is worth to be rid of one [G]
BEND, SHORT_FT = math.radians(35.0), 110.0 # so can a turn over BEND beside a shorter link, which a pod a little off the way misses: on the stock
                                           # courses the shortest link beside such a turn is 116 ft. A change may add one if it is worth FAULT [G]
TRIES, TRY_FT = 160, (15.0, 40.0, 90.0)    # random changes of a group of neighbours where nothing else helps, and how far they go [G]
HIT_FT, MORE = 20.0, 4                     # where a pod touches a wall that is done so many times, in other tight places once [G]
LEAST = 6e3                                # a change must be worth more than a step of the model [G]


class Road:
    """floor and walls as a pod meets them. Walls are the wall faces cut at pod height; a face that looks the way the pod goes is the front of a
    step down that the pod drives off, not a wall. icy: for each floor face whether it is ice"""
    CELL, LATTICE, BAND = 64.0, 6.0, 4.0

    def __init__(self, walls, floors, icy):
        self.T, self.cuts, self.clear = np.asarray(walls, float), {}, {}
        self.grid = self.cells(self.T, WANT_FT + 1)
        F = np.asarray(floors, float)
        n = np.cross(F[:, 1] - F[:, 0], F[:, 2] - F[:, 0])
        flat = np.abs(n[:, 1]) > 1e-6
        F, n, icy = F[flat], n[flat], np.asarray(icy, bool)[flat]
        plane = np.c_[-n[:, 0] / n[:, 1], -n[:, 2] / n[:, 1], (F[:, 0] * n).sum(1) / n[:, 1]]
        self.floors = [(t[0], t[2], t[3], t[5], t[6], t[8], *p, i)
                       for t, p, i in zip(F.reshape(-1, 9).tolist(), plane.tolist(), icy.tolist())]
        self.floor_grid = {k: [self.floors[i] for i in v] for k, v in self.cells(F, 0.0).items()}

    def cells(self, T, reach):
        grid = {}
        lo = np.floor((T[:, :, [0, 2]].min(1) - reach) / self.CELL).astype(int).tolist()
        hi = np.floor((T[:, :, [0, 2]].max(1) + reach) / self.CELL).astype(int).tolist()
        for i, (a, b) in enumerate(zip(lo, hi)):
            for cx in range(a[0], b[0] + 1):
                for cz in range(a[1], b[1] + 1):
                    grid.setdefault((cx, cz), []).append(i)
        return grid

    def heights(self, x, z):
        """[(height, is it ice)] of the floors at a place"""
        out = []
        for ax, az, bx, bz, cx, cz, px, pz, p0, icy in self.floor_grid.get((math.floor(x / self.CELL), math.floor(z / self.CELL)), ()):
            d1, d2, d3 = (x - bx) * (az - bz) - (ax - bx) * (z - bz), (x - cx) * (bz - cz) - (bx - cx) * (z - cz), (x - ax) * (cz - az) - (cx - ax) * (z - az)
            if (d1 >= -1e-3 and d2 >= -1e-3 and d3 >= -1e-3) or (d1 <= 1e-3 and d2 <= 1e-3 and d3 <= 1e-3):
                out.append((px * x + pz * z + p0, icy))
        return out

    def near(self, x, z, y, tolerance):
        """height of the floor closest to y, or None"""
        h = min((h for h, _ in self.heights(x, z)), key=lambda h: abs(h - y), default=None)
        return h if h is not None and abs(h - y) <= tolerance else None

    def below(self, x, z, top):
        """the highest floor that is not above `top`: (height, is it ice), or (None, False)"""
        return max((f for f in self.heights(x, z) if f[0] <= top), default=(None, False))

    def cut(self, cx, cz, band):
        """the walls round a 64-ft square, cut at pod height over a floor: [(x, z, dx, dz, length squared, the way the face looks)]"""
        key = (cx, cz, band)
        if key not in self.cuts:
            h, out = band * self.BAND + POD_FT, []
            for t in self.T[self.grid.get((cx, cz), [])].tolist():
                over = [v[1] > h for v in t]
                if any(over) and not all(over):
                    (x0, z0), (x1, z1) = [(t[i][0] + (t[k][0] - t[i][0]) * f, t[i][2] + (t[k][2] - t[i][2]) * f)
                                          for i, k in ((0, 1), (1, 2), (2, 0)) if over[i] != over[k] for f in [(h - t[i][1]) / (t[k][1] - t[i][1])]]
                    (ax, ay, az), (bx, by, bz) = [[t[i][c] - t[0][c] for c in range(3)] for i in (1, 2)]
                    nx, nz = ay * bz - az * by, ax * by - ay * bx
                    n = math.hypot(nx, nz) or 1e-9
                    out.append((x0, z0, x1 - x0, z1 - z0, max((x1 - x0) ** 2 + (z1 - z0) ** 2, 1e-9), nx / n, nz / n))
            self.cuts[key] = out
        return self.cuts[key]

    def dist(self, x, floor, z, go):
        """ft to the nearest wall for a pod that goes in direction go, inf beyond WANT_FT"""
        key = (round(x / self.LATTICE), round(z / self.LATTICE), round(floor / self.BAND), round(go * 4 / math.pi) % 8)
        d = self.clear.get(key)
        if d is None:
            px, pz, d = key[0] * self.LATTICE, key[1] * self.LATTICE, (WANT_FT + 1) ** 2
            gx, gz = math.cos(key[3] * math.pi / 4), math.sin(key[3] * math.pi / 4)
            for x0, z0, ex, ez, l2, nx, nz in self.cut(math.floor(px / self.CELL), math.floor(pz / self.CELL), key[2]):
                if nx * gx + nz * gz > 0.6:
                    continue
                t = max(0.0, min(1.0, ((px - x0) * ex + (pz - z0) * ez) / l2))
                d = min(d, (px - x0 - t * ex) ** 2 + (pz - z0 - t * ez) ** 2)
            d = self.clear[key] = math.sqrt(d) if d < WANT_FT ** 2 else math.inf
        return d

    def between(self, x0, z0, x1, z1, floor):
        """the first wall across the way between two places -> (part of the way, the way the wall looks: x, z) or None"""
        wx, wz, first = x1 - x0, z1 - z0, None
        for x, z, ex, ez, _, nx, nz in self.cut(math.floor(x1 / self.CELL), math.floor(z1 / self.CELL), round(floor / self.BAND)):
            den = wx * ez - wz * ex
            if den and wx * nx + wz * nz < 0:
                t, u = ((x - x0) * ez - (z - z0) * ex) / den, ((x - x0) * wz - (z - z0) * wx) / den
                if 0 <= t <= 1 and 0 <= u <= 1 and (first is None or t < first[0]):
                    first = (t, nx, nz)
        return first


def turned(a):
    return (a + math.pi) % (2 * math.pi) - math.pi


class Route:
    """nodes, lanes and speed limits as the port reads them. A way through it is the successor to take at each fork: {node: next node}."""

    def __init__(self, places, successors, left, right, limits):
        self.P = [tuple(float(c) for c in p) for p in places]
        self.next, self.left, self.right, self.limits = successors, [float(v) for v in left], [float(v) for v in right], limits
        self.before = [[] for _ in self.P]
        for i, ns in enumerate(successors):
            for n in ns:
                self.before[n].append(i)
        self.gate, self.limit, self.slow = [None] * len(self.P), [600.0] * len(self.P), {}
        for j in range(len(self.P)):
            self.lay(j)

    def after(self, n, way):
        return way.get(n, self.next[n][0])

    def lay(self, j):
        """the gate across the road at node j (unit vector to its right, halving the angle between the ways) and its speed limit"""
        p, a, b = self.P[j], self.P[self.before[j][-1]] if self.before[j] else self.P[j], self.P[self.next[j][0]]
        bx, bz, fx, fz = p[0] - a[0], p[2] - a[2], b[0] - p[0], b[2] - p[2]
        lb, lf = math.hypot(bx, bz) or 1e-9, math.hypot(fx, fz) or 1e-9
        nx, nz = bx / lb + fx / lf, bz / lb + fz / lf
        l = math.hypot(nx, nz)
        nx, nz = (nx / l, nz / l) if l > 1e-6 else (fx / lf, fz / lf)
        self.gate[j] = (nz, -nx)
        self.limit[j] = min(self.limits((bx, bz), (fx, fz)), self.slow.get(j, 600.0))

    def move(self, j, place):
        self.P[j] = tuple(float(c) for c in place)
        for k in {j, *self.before[j], *self.next[j]}:
            self.lay(k)

    def put(self, j, limit):
        if limit is None:
            self.slow.pop(j, None)
        else:
            self.slow[j] = limit
        self.lay(j)

    def ahead(self, x, y, z, n, way, rest):
        """171FE0: the point `rest` ft ahead -> (x, y, z, node behind it)"""
        for _ in range(16):
            px, py, pz = self.P[n]
            gx, gz = self.gate[n]
            c = max(-self.left[n], min(self.right[n], (x - px) * gx + (z - pz) * gz))
            d = math.sqrt((x - px - c * gx) ** 2 + (y - py) ** 2 + (z - pz - c * gz) ** 2)
            if d > rest:
                k = rest / (math.sqrt((px - x) ** 2 + (py - y) ** 2 + (pz - z) ** 2) or 1e-9)
                return x + (px - x) * k, y + (py - y) * k, z + (pz - z) * k, n
            x, y, z, rest, n = px, py, pz, rest - d, self.after(n, way)
        return x, y, z, n

    def step(self, s, way, pod, y, up=0.0, grip=GRIP):
        """one step of the pod: (x, z, heading, direction of travel, turn rate, mph, node ahead, farthest node looked at); y, up: its height and
        vertical speed; grip: how fast its direction of travel follows its heading"""
        x, z, head, go, turn, v, n, _ = s
        ft = v * FPS
        flat = math.sqrt(max(ft * ft - up * up, ft * ft / 4))
        cx, cz = math.cos(go) * flat, math.sin(go) * flat
        tx, ty, tz, far = self.ahead(x, y, z, n, way, ft * LOOKAHEAD_S)
        ux, uy, uz, _ = self.ahead(x, y, z, n, way, ft * NEAR_S)
        # 172380: the one farther off the direction of travel, in space: a pod high over the line steers for the next node first
        lt, lu = math.sqrt((tx - x) ** 2 + (ty - y) ** 2 + (tz - z) ** 2) or 1e-9, math.sqrt((ux - x) ** 2 + (uy - y) ** 2 + (uz - z) ** 2) or 1e-9
        if not ((tx - x) * cx + (ty - y) * up + (tz - z) * cz) / lt < ((ux - x) * cx + (uy - y) * up + (uz - z) * cz) / lu:
            tx, tz = ux, uz
        off = turned(math.atan2(tz - z, tx - x) - head)
        gain = 3.0 if abs(off) <= 0.2 else max(3.0, min(5.0, 3.0 + (v - GAIN_FROM_MPH) / 150.0))
        stick = max(-1.0, min(1.0, gain * off - turn))
        turn += (pod[1] * stick - turn) * STEP_S / TURN_LAG_S
        head += turn * STEP_S
        go += turned(head - go) * min(1.0, grip * STEP_S)
        limit = min(self.limit[n], pod[0])
        v += STEP_S * (-BRAKE if v > limit + 5 else GAINS[int(v)] - TURN_DRAG * abs(stick))
        v = max(v, 60.0)
        ft = math.sqrt(max((v * FPS) ** 2 - up * up, (v * FPS / 2) ** 2)) * STEP_S
        nx, nz = x + ft * math.cos(go), z + ft * math.sin(go)
        for _ in range(8):
            px, _, pz = self.P[n]
            gx, gz = self.gate[n]
            a0, a1 = (z - pz) * gx - (x - px) * gz, (nz - pz) * gx - (nx - px) * gz
            if a0 == a1 or a0 * a1 > 0:
                break
            q = a0 / (a0 - a1)
            if not -self.left[n] - WIDE_GATE_FT <= (x + (nx - x) * q - px) * gx + (z + (nz - z) * q - pz) * gz <= self.right[n] + WIDE_GATE_FT:
                break
            n = self.after(n, way)
        return nx, nz, head, go, turn, v, n, far


class TestDrive:
    """road: Road; fixed: nodes that stay where they are; flown: nodes on the way to which there is no gravity (the pod keeps to the line).
    A drive is a list of steps (state of the pod as in Route.step, clearance, height, vertical speed, whether it is on the floor, grip)."""

    def __init__(self, route, road, fixed=(), flown=()):
        self.route, self.road, self.fixed, self.flown = route, road, set(fixed), set(flown)
        self.start = list(route.P)
        self.moved, self.shut = {}, {}

    def line(self, x, z, n):
        """height of the route beside a pod on its way to node n"""
        p, a = self.route.P[n], self.route.P[self.route.before[n][-1]] if self.route.before[n] else self.route.P[n]
        l2 = (p[0] - a[0]) ** 2 + (p[2] - a[2]) ** 2
        t = max(0.0, min(1.0, ((x - a[0]) * (p[0] - a[0]) + (z - a[2]) * (p[2] - a[2])) / l2)) if l2 else 1.0
        return a[1] + (p[1] - a[1]) * t

    def settle(self, s, s0, y, up, flew=False):
        """the height of the pod after a step from state s0 at height y with vertical speed up (flew: it was in the air there) -> (clearance,
        height, vertical speed, on the floor, the wall it ran into or None, is the floor ice). Clearance is CRASH at a wall; the edge of a road
        without walls counts as a wall that is near."""
        x, z, road = s[0], s[1], self.road
        if s[6] in self.flown:
            return math.inf, self.line(x, z, s[6]), 0.0, True, None, False
        fall, fly, y0 = GRAVITY, y + up * STEP_S - GRAVITY * STEP_S ** 2 / 2, y
        h, icy = road.below(x, z, max(y, fly) + 30.0)
        if h is not None and 2.0 < fly - h < HOLD_FT:
            fall, fly = GRAVITY + HOLD, fly - HOLD * STEP_S ** 2 / 2
        ground = h is not None and h >= fly - 2.0
        if ground:
            up, y = up + ((h - y if h - y < 45.0 else 0.0) / STEP_S - up) * STEP_S / RISE_LAG_S, h
        else:
            up, y = up - fall * STEP_S, fly
        wall = road.between(s0[0], s0[1], x, z, y0 if ground else y)
        if flew and ground and h - y0 > EDGE_FT:
            wall = wall or road.between(s0[0], s0[1], x, z, y0 + EDGE_FT / 2 - POD_FT)
        if wall:
            return CRASH, y0, 0.0, ground, wall, icy
        d = road.dist(x, y, z, s[3])
        if ground:
            sx, sz = -math.sin(s[3]), math.cos(s[3])
            for off, clear in ((12.0, 10.0), (28.0, 24.0)):
                if d > clear and (road.near(x + sx * off, z + sz * off, h, 40.0) is None or road.near(x - sx * off, z - sz * off, h, 40.0) is None):
                    d = clear
        return d, y, up, ground, None, icy

    @staticmethod
    def scrape(s, s0, wall, slows):
        """the state of a pod that ran into a wall on its way from s0 to s: it goes on along the wall"""
        t, nx, nz = wall
        along = nx * math.sin(s[3]) - nz * math.cos(s[3])
        go = math.atan2(nx, -nz) if along > 0 else math.atan2(-nx, nz)
        v = s[5] * ((SLIDE if slows else 1.0) if abs(along) > SLIDES else 0.0)
        return s0[0] + (s[0] - s0[0]) * t + nx * HALF_POD_FT, s0[1] + (s[1] - s0[1]) * t + nz * HALF_POD_FT, go, go, 0.0, max(v, 60.0), s[6], s[7]

    def drive(self, s, y, up, way, pod, end, grip=1.0):
        """the steps from state s until end(state, steps so far)"""
        out, since, off, touched, air, route = [], 0, 0, -99, 0, self.route
        while True:
            turns = GRIP if grip == 1.0 else min(GRIP, float(np.interp(grip, *GRIPS)))
            s0, s = s, route.step(s, way, pod, y + HOVER_FT, up, turns if air <= AIR_STEPS else min(turns, pod[2]))
            d, y, up, ground, wall, icy = self.settle(s, s0, y, up, air > 0)
            if ground:
                grip = max(ICE_GRIP, grip - GRIP_PER_S * STEP_S) if icy else min(1.0, grip + GRIP_PER_S * STEP_S)
            air = 0 if ground else air + 1
            if wall:
                s, touched = self.scrape(s, s0, wall, len(out) - touched > 8), len(out)
            n, line = s[6], self.line(s[0], s[1], s[6])
            since = since + 1 if n == s0[6] else 0
            off = 0 if ground and abs(y - line) < FALL_FT / 2 else off + 1
            if since * STEP_S > LOST_S or off * STEP_S > FALL_S and y < line - FALL_FT / 2 or y < line - FALL_FT:
                p, after = route.P[n], route.after(n, way)
                go = math.atan2(route.P[after][2] - p[2], route.P[after][0] - p[0])
                s, d, y, up, ground, since, off = (p[0], p[2], go, go, 0.0, 150.0, after, n), LOST, p[1], 0.0, True, 0, 0
            out.append((s, d, y, up, ground, grip))
            if end(s, out):
                return out

    def lap(self, first, last, way, pod):
        """the way from node `first` until node `last` is passed, with a flying start"""
        n, been = self.route.after(first, way), set()
        a, b = self.route.P[first], self.route.P[n]
        go = math.atan2(b[2] - a[2], b[0] - a[0])

        def end(s, out):
            been.add(s[6])
            return last in been and s[6] != last or s[6] == self.route.after(last, way) or len(out) > MOST_STEPS
        return self.drive((a[0], a[2], go, go, 0.0, min(500.0, pod[0]), n, n), a[1], 0.0, way, pod, end)

    @staticmethod
    def cost(steps):
        """what is missing of WANT_FT, squared, over the way"""
        return sum((WANT_FT - d) ** 2 * s[5] * FPS * STEP_S for s, d, *_ in steps if d < WANT_FT)

    @staticmethod
    def tight(steps):
        """the step closest to a wall at each place where the pod comes closer than TIGHT_FT"""
        found, k = [], 0
        while k < len(steps):
            if steps[k][1] < TIGHT_FT:
                e = k
                while e + 1 < len(steps) and min(q[1] for q in steps[e + 1:e + 9]) < TIGHT_FT:
                    e += 1
                found.append(min(range(k, e + 1), key=lambda i: steps[i][1]))
                k = e
            k += 1
        return found

    def retry(self, old, changed, way, pod):
        """drive again from where the first of the changed nodes (one, or neighbours in the order of the way) came into view until the pod is back
        on the old way, or six nodes farther -> (first step, old step it joins, new steps, what the change is worth)"""
        route, last = self.route, changed[-1]
        views, beyond = {changed[0], *self.route.before[changed[0]]}, {last, *route.next[last]}
        k0 = next((k for k, (s, *_) in enumerate(old) if s[7] in views or s[6] in views), None)
        if k0 is None:
            return None
        k0, goal, end_of_way = max(k0 - 2, 0), last, old[-1][0][6]
        for _ in range(6):
            goal = route.after(goal, way) if goal != end_of_way else goal
        at, passed, back, late = k0, False, False, 0.0   # the old step abreast of the pod; it has passed the nodes; it is back; steps to that old step

        def end(s, out):
            nonlocal at, passed, back, late
            while True:
                o = old[at][0]
                along = (s[0] - o[0]) * math.cos(o[3]) + (s[1] - o[1]) * math.sin(o[3])
                if along <= 0 or at + 1 >= len(old) or at - k0 >= len(out) * 1.5 + 60:
                    break
                at += 1
            passed = passed or s[6] in beyond
            back = passed and s[6] not in views and s[6] not in beyond and o[6] == s[6] and abs(turned(s[2] - o[2])) < 0.02 \
                and abs((s[1] - o[1]) * math.cos(o[3]) - (s[0] - o[0]) * math.sin(o[3])) < 4.0
            late = -along / (o[5] * FPS * STEP_S) if back else 0.0
            return back or passed and s[6] == goal or len(out) > 1200
        new = self.drive(old[k0][0], old[k0][2], old[k0][3], way, pod, end, old[k0][5])
        k1 = at if back else next((k for k in range(k0 + 1, len(old)) if old[k][0][6] == goal), len(old) - 1)
        return k0, k1, new, self.cost(old[k0 + 1:k1 + 1]) - self.cost(new) - SECOND * STEP_S * (len(new) + late - (k1 - k0))

    def sides(self, run, j):
        """the ways in which node j can move aside: along its gate and, where the route zigzags, across the way the pod really takes there"""
        p, g = self.route.P[j], self.route.gate[j]
        go = min((s for s, *_ in run), key=lambda s: (s[0] - p[0]) ** 2 + (s[1] - p[2]) ** 2)[3]
        across = (math.sin(go), -math.cos(go))
        return [g] if abs(g[0] * across[0] + g[1] * across[1]) > 0.94 else [g, across]

    def place(self, j, dx, dz):
        """node j moved; None where there is no floor or a wall is near, or too far from where the node began"""
        p, g = self.route.P[j], self.route.gate[j]
        x, z = p[0] + dx, p[2] + dz
        if math.hypot(x - self.start[j][0], z - self.start[j][2]) > MOST_FT:
            return None
        y = self.road.near(x, z, p[1], 15.0 + math.hypot(dx, dz) / 3)
        return (x, y, z) if y is not None and self.road.dist(x, y, z, math.atan2(g[0], -g[1])) >= 20.0 else None

    def blocked(self, a, b):
        """whether a wall stands between two nodes"""
        if (a, b) not in self.shut:
            n, x, z, wall = max(1, math.ceil(math.hypot(b[0] - a[0], b[2] - a[2]) / 40)), a[0], a[2], None
            for i in range(1, n + 1):
                u, line, w = (a[c] + (b[c] - a[c]) * i / n for c in range(3))
                h, _ = self.road.below(u, w, line + 40.0)
                wall = wall or self.road.between(x, z, u, w, h if h is not None and h > line - 60.0 else line)
                x, z = u, w
            self.shut[a, b] = wall is not None
        return self.shut[a, b]

    def faults(self, nodes):
        """what a pod that was pushed off the way could get stuck on round these nodes: (links through a wall, turns over SHARP, turns over BEND
        beside a short link). A change of the route must not add any of the first two."""
        route, P = self.route, self.route.P
        links = {link for j in nodes for link in [(b, j) for b in route.before[j]] + [(j, n) for n in route.next[j]] if not {*link} & self.flown}
        sharp = short = 0
        for j in {j for link in links for j in link}:
            for b in route.before[j]:
                for n in route.next[j]:
                    (ax, _, az), (px, _, pz), (nx, _, nz) = P[b], P[j], P[n]
                    turn = abs(turned(math.atan2(nz - pz, nx - px) - math.atan2(pz - az, px - ax)))
                    sharp += turn > SHARP
                    short += SHARP >= turn > BEND and min(math.hypot(px - ax, pz - az), math.hypot(nx - px, nz - pz)) < SHORT_FT
        return sum(self.blocked(P[a], P[b]) for a, b in links), sharp, short

    def nodes_for(self, steps, k, way):
        """the nodes that shape the way past step k: the one ahead with its neighbours, the farthest one in view and, for a pod in the air, those
        at its take-off"""
        n, far, route = steps[k][0][6], steps[k][0][7], self.route
        while k and not steps[k][4]:
            k -= 1
        off = steps[k][0][6]
        return list(dict.fromkeys([n, *route.before[n], route.after(n, way), far, off, *route.before[off]]))

    def best_change(self, runs, run, nodes, way):
        """a node moved aside, or a lower speed limit there -> (what it is worth over all runs, {node: place}, (node, limit) or None,
        [retry() of every run])"""
        route, best = self.route, None

        def rate(moves, slow, price):
            nonlocal best
            tried = [self.retry(r, (j,), way, pod) for r, pod in zip(runs, PODS)]
            gain = sum(t[3] for t in tried if t) - price
            if best is None or gain > best[0]:
                best = (gain, moves, slow, tried)
        for j in nodes:
            if j in self.fixed:
                continue
            place, slow, faults = route.P[j], route.slow.get(j), self.faults([j])
            for g in self.sides(run, j):
                for shift in SHIFTS_FT:
                    q = self.place(j, g[0] * shift, g[1] * shift)
                    if q is not None:
                        route.move(j, q)
                        now = self.faults([j])
                        if now[0] <= faults[0] and now[1] <= faults[1]:
                            rate({j: q}, None, 0.02 * shift * shift - FAULT * (sum(faults) - sum(now)))
                        route.move(j, place)
            for limit in SLOWER_MPH:
                if limit < route.limit[j]:
                    route.put(j, limit)
                    rate({}, (j, limit), 0.0)
                    route.put(j, slow)
        return best

    def take(self, moves, slow, runs, tried):
        """carry out a change -> the runs with it"""
        if slow:
            self.route.put(*slow)
        for j, q in moves.items():
            self.route.move(j, q)
            self.moved[j] = q
        return [r if t is None else r[:t[0] + 1] + t[2] + r[t[1] + 1:] for r, t in zip(runs, tried)]

    def shake(self, runs, run, k, way, dice):
        """the way past a gate often needs several nodes changed at once: random changes of the nodes round step k, each kept if it helps -> runs"""
        route, group = self.route, [run[k][0][6]]
        for _ in range(2):
            group = [b for b in route.before[group[0]] if route.after(b, way) == group[0]][:1] + group + [route.after(group[-1], way)]
        for _ in range(TRIES):
            changed, slow, far = [j for j in group if j not in self.fixed and dice.random() < 0.5], None, dice.choice(TRY_FT)
            if not changed:
                continue
            moves = {j: self.place(j, dice.gauss(0.0, far), dice.gauss(0.0, far)) for j in changed}
            if dice.random() < 0.25:
                j = dice.choice(changed)
                slow = (j, dice.choice((None,) + SLOWER_MPH), route.slow.get(j))
            if None in moves.values():
                continue
            before, faults = {j: route.P[j] for j in changed}, self.faults(changed)
            for j, q in moves.items():
                route.move(j, q)
            if slow:
                route.put(*slow[:2])
            span, tried, now = group[group.index(changed[0]):group.index(changed[-1]) + 1], [], self.faults(changed)
            if now[0] <= faults[0] and now[1] <= faults[1]:
                tried = [self.retry(r, span, way, pod) for r, pod in zip(runs, PODS)]
            if tried and sum(t[3] for t in tried if t) + FAULT * (sum(faults) - sum(now)) >= LEAST:
                runs = self.take(moves, None, runs, tried)
                if min(step[1] for t in tried if t for step in t[2]) >= TIGHT_FT:
                    break
                continue
            for j, q in before.items():
                route.move(j, q)
            if slow:
                route.put(slow[0], slow[2])
        return runs

    def improve(self, first, last, way, passes=3):
        """move nodes and set speed limits until the way of all PODS from `first` to `last` keeps clear, as far as the road allows
        -> number of tight places (before, after)"""
        runs = [self.lap(first, last, way, pod) for pod in PODS]
        before, left = sum(len(self.tight(r)) for r in runs), 4 * len(self.route.P)
        for j in dict.fromkeys(s[6] for s, *_ in runs[0]):         # the turns that are too sharp to begin with
            if any(self.faults([j])[1:]):
                best = self.best_change(runs, runs[0], [j, *self.route.before[j], self.route.after(j, way)], way)
                if best and best[0] > FAULT / 2:
                    runs = self.take(*best[1:3], runs, best[3])
        for _ in range(passes):
            changed = False
            for at in range(len(runs)):
                given_up = set()
                while left > 0:
                    run = runs[at]
                    spot = next((k for k in self.tight(run) if (run[k][0][6], round(run[k][1] / 4)) not in given_up), None)
                    if spot is None:
                        break
                    nodes = self.nodes_for(run, spot, way)
                    best = self.best_change(runs, run, nodes, way)
                    if best is None or best[0] < max(0.05 * self.cost(run[max(spot - 10, 0):spot + 11]), LEAST):
                        given_up.add((run[spot][0][6], round(run[spot][1] / 4)))
                        continue
                    _, moves, slow, tried = best
                    runs = self.take(moves, slow, runs, tried)
                    given_up = {g for g in given_up if g[0] not in nodes}
                    changed, left = True, left - 1
            if not changed:
                break
            runs = [self.lap(first, last, way, pod) for pod in PODS]
        dice = random.Random(1)                      # the same course gives the same route every time
        for at in range(len(runs)):
            done = {}                                # node: how often the way past it was worked on
            while True:
                k = next((k for k in self.tight(runs[at]) if done.get(runs[at][k][0][6], 0) < (MORE if runs[at][k][1] < HIT_FT else 1)), None)
                if k is None:
                    break
                done[runs[at][k][0][6]] = done.get(runs[at][k][0][6], 0) + 1
                runs = self.shake(runs, runs[at], k, way, dice)
            runs = [self.lap(first, last, way, pod) for pod in PODS]
        self.runs = runs
        return before, sum(len(self.tight(r)) for r in runs)

    def improve_all(self, way, closed=()):
        """the main lap, then every other road: from three nodes before its fork until six nodes after it joins a road already driven. Only nodes
        that no road before it uses may move. way: what the pilots take at each fork; closed: nodes they never head for
        -> [(first node, tight places before, after)]"""
        route, keep, lap = self.route, set(self.fixed), [0]
        while route.after(lap[-1], way) not in lap:
            lap.append(route.after(lap[-1], way))
        out, done = [(0,) + self.improve(0, lap[-1], way)], set(lap)
        forks = [(f, n) for f, ns in enumerate(route.next) for n in ns if n != route.after(f, way) and n not in closed]
        while forks:
            f, n = next(((f, n) for f, n in forks if f in done), forks[0])
            forks.remove((f, n))
            first, last, road = f, n, []
            for _ in range(3):
                first = next((b for b in route.before[first] if route.after(b, way) == first), first)
            while last not in done:
                road.append(last)
                done.add(last)
                last = route.after(last, way)
            if road:
                self.fixed = keep | (set(range(len(route.P))) - set(road))
                for _ in range(5):
                    last = route.after(last, way)
                out.append((n,) + self.improve(first, last, {**way, f: n}))
        self.fixed = keep
        return out
