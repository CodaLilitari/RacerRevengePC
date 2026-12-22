r"""Lines that go round free-standing walls (the arcade STAT set: arch legs, rocks, dividers).

The arcade's AI racing line and centre line take no notice of its STAT polygons: on course 3 the racing
line runs through arch legs and boulders (trk_colcheck.py counts the crossings). Revenge pods collide with
every wall, so a line that is copied as it stands sends each rival into the same rock on every lap.

One rule for every course and both lines, from the collision data alone:
  * cut the STAT polygons at pod height into outlines, one per free-standing body;
  * at every arcade centre-line point, an outline that reaches the line's cross-section blocks a lateral
    range; `want` is the distance the line should keep from it, POD_CLEAR the least it may keep;
  * a shortest-path pass over lateral offsets picks the side to pass on, then the offsets are relaxed into
    one smooth swerve inside the gap that was picked (in a gap too narrow for `want`, its middle).
A point that already keeps `want` ft is not moved at all, so a course without such walls near its line
comes out unchanged, bit for bit. [G, from A geometry]
"""
import numpy as np

POD_HEIGHT = 8.0       # ft above the floor where the outlines are cut (pods hover at 8 ft)
POD_CLEAR = 15.0       # ft: pod half-width (trk_colcheck.POD_CLEAR)
POD_LENGTH = 30.0      # ft: an outline this far ahead of or behind a cross-section still blocks it
STEP = 5.0             # ft: lateral grid of the side choice
SWERVE_FT = 900.0      # ft before and after a blocked stretch over which the line may bend


def outlines(tris, floor_at):
    """tris (n, 3, 3) wall triangles -> list of (m, 2, 2) XZ segment arrays, one per connected outline at pod
    height. floor_at(x, z) -> floor height there."""
    segs = []
    for t in tris:
        h = floor_at(t[:, 0].mean(), t[:, 2].mean()) + POD_HEIGHT
        cut = []
        for i in range(3):
            a, b = t[i], t[(i + 1) % 3]
            if (a[1] - h) * (b[1] - h) < 0:
                cut.append((a + (b - a) * (h - a[1]) / (b[1] - a[1]))[[0, 2]])
        if len(cut) == 2:
            segs.append(cut)
    if not segs:
        return []
    segs = np.array(segs)
    root = {}

    def find(k):
        while root.setdefault(k, k) != k:
            root[k] = root[root[k]]
            k = root[k]
        return k
    keys = [[tuple(np.round(p * 2).astype(int)) for p in s] for s in segs]      # shared corners, to 0.5 ft
    for a, b in keys:
        root[find(a)] = find(b)
    groups = {}
    for s, (a, _) in zip(segs, keys):
        groups.setdefault(find(a), []).append(s)
    return [np.array(g) for g in groups.values()]


def blocked_ranges(bodies, at, fwd, right, reach):
    """Lateral ranges [lo, hi] (ft along `right` from the point `at`) of the bodies within `reach` ft ahead or behind."""
    out = []
    for body in bodies:
        d = body - at
        u, v = d @ fwd, d @ right
        if u.min() > reach or u.max() < -reach:
            continue
        lo, hi = np.inf, -np.inf
        for (u0, u1), (v0, v1) in zip(u, v):
            if max(u0, u1) < -reach or min(u0, u1) > reach:
                continue
            s = [0.0, 1.0]
            if u0 != u1:
                s = np.clip([(-reach - u0) / (u1 - u0), (reach - u0) / (u1 - u0)], 0.0, 1.0)
            for k in s:
                w = v0 + (v1 - v0) * k
                lo, hi = min(lo, w), max(hi, w)
        if lo <= hi:
            out.append((lo, hi))
    return out


def shift_line(line, right, floor, bodies, want, keep=None):
    """line (n, 2) closed loop in XZ, right (n, 2) unit laterals, floor (n, 2) lateral range the line may use.
    keep: boolean mask of points that must stay (a stretch handled another way).
    -> (offset (n,) along right, free (n, 2) lateral distance from the shifted line to the nearest body on each
    side: left, right; inf where there is none)."""
    n = len(line)
    keep = np.zeros(n, bool) if keep is None else keep
    ahead = np.roll(line, -1, 0) - line
    step = np.maximum(np.linalg.norm(ahead, axis=1), 1e-6)
    fwd = np.stack([-right[:, 1], right[:, 0]], 1)                 # right_of(): right = (fz, -fx)
    ranges = [[] if keep[k] else
              blocked_ranges(bodies, line[k], fwd[k], right[k], max(step[k], step[k - 1]) / 2 + POD_LENGTH / 2)
              for k in range(n)]

    def clear(k, s):
        return min((max(lo - s, s - hi) for lo, hi in ranges[k]), default=np.inf)
    offset = np.zeros(n)
    tight = np.array([clear(k, 0.0) < want for k in range(n)])
    if tight.any():
        # side choice: cheapest path over lateral offsets, offsets and slopes both cost, starting from a free point
        m = int(np.ceil(max(np.abs(floor).max(), want * 4) / STEP))
        S = np.arange(-m, m + 1) * STEP
        cost = np.zeros((n, len(S)))
        for k in range(n):
            cost[k] = (S / 100.0) ** 2
            cost[k][(S < min(floor[k][0], 0.0)) | (S > max(floor[k][1], 0.0))] = 1e6
            if keep[k]:
                cost[k][S != 0] = 1e6
            if ranges[k]:
                c = np.array([clear(k, s) for s in S])
                cost[k] += np.where(c < POD_CLEAR, 1e3 + (POD_CLEAR - np.maximum(c, -200.0)), 4.0 * np.clip((want - c) / want, 0, 1) ** 2)
        first = int(np.flatnonzero(~tight)[0]) if (~tight).any() else 0
        order = [(first + i) % n for i in range(n)]
        slope = (S[:, None] - S[None, :])
        best = np.where(S == 0, 0.0, 1e6)
        back = np.zeros((n, len(S)), np.int64)
        for i in range(1, n):
            move = best[None, :] + (slope / step[order[i - 1]] * 6.0) ** 2
            back[i] = move.argmin(1)
            best = move.min(1) + cost[order[i]]
        j = int((best + (S / step[order[-1]] * 6.0) ** 2).argmin())
        for i in range(n - 1, -1, -1):
            offset[order[i]] = S[j]
            j = int(back[i][j])
        # the gap that was picked: free range round each offset, `want` ft (or half the gap) off its sides
        lo_, hi_ = np.minimum(floor[:, 0], 0.0), np.maximum(floor[:, 1], 0.0)
        for k in range(n):
            for lo, hi in ranges[k]:
                if (lo + hi) / 2 > offset[k]:
                    hi_[k] = min(hi_[k], lo)
                else:
                    lo_[k] = max(lo_[k], hi)
        for k in range(n):
            left = any((lo + hi) / 2 <= offset[k] for lo, hi in ranges[k]); rite = any((lo + hi) / 2 > offset[k] for lo, hi in ranges[k])
            room = hi_[k] - lo_[k]
            a = lo_[k] + (min(want, room / 2) if left else 0.0)
            b = hi_[k] - (min(want, room / 2) if rite else 0.0)
            lo_[k], hi_[k] = (a, b) if a <= b else ((a + b) / 2,) * 2
        # which points may move: SWERVE_FT either side of every moved or tight one
        active = np.zeros(n, bool)
        for k in np.flatnonzero(tight | (offset != 0)):
            for way in (1, -1):
                run, i = 0.0, int(k)
                while run < SWERVE_FT and not keep[i]:
                    active[i] = True
                    run += step[i if way > 0 else i - 1]
                    i = (i + way) % n
        # relax to the smoothest swerve (least change of slope) that stays inside the gap
        s = np.where(active, np.clip(offset, lo_, hi_), 0.0)
        for _ in range(4000):
            smooth = (4 * (np.roll(s, 1) + np.roll(s, -1)) - np.roll(s, 2) - np.roll(s, -2)) / 6
            s = np.where(active, np.clip(0.5 * s + 0.5 * 0.999 * smooth, lo_, hi_), 0.0)
        offset = np.where(active & (np.abs(s) >= 0.05), s, 0.0)
    free = np.full((n, 2), np.inf)
    for k in range(n):
        for lo, hi in ranges[k]:
            if (lo + hi) / 2 > offset[k]:
                free[k][1] = min(free[k][1], lo - offset[k])
            else:
                free[k][0] = min(free[k][0], offset[k] - hi)
    return offset, free
