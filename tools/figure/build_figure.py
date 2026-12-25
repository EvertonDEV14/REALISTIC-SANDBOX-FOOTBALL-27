#!/usr/bin/env python3
"""Builds the footballer of the game (assets/models/figure.bin and
assets/models/face_maps.png) from the base human of the MakeHuman project.

Only data files that MakeHuman released as CC0 are read: the base mesh
(3dobjs/base.obj), the morph targets (targets/) and the weights and joints of
the default rig (rigs/default.mhskel, rigs/default_weights.mhw). No MakeHuman
code is used. See assets/models/figure-CC0.txt.

    python3 -I tools/figure/build_figure.py <makehuman/data> assets/models

(needs numpy, pillow and meshoptimizer; the game itself only reads the two
files that this writes.)

What it does:
  1. fits the body onto the game's skeleton (render/PlayerModel.cpp: kJ) in
     the pose the base mesh was modelled in, halfway between arms down and
     arms up, which is the pose that bends best ("bind pose");
  2. cuts the body where the kit covers it and makes the kit over it: a
     loose shirt, shorts, socks, a long sleeved top, trousers, boots;
  3. gathers the weights of the 163 bones of the rig on the bones of the game;
  4. does the same for each variation of the body and the face and keeps the
     differences ("morphs"), so every player gets a shape of his own;
  5. makes the lighter levels of detail (index lists over the same vertices).
"""
import ctypes
import json
import multiprocessing
import os
import struct
import sys
import zlib

import numpy as np

# ---------------------------------------------------------------------------
# The skeleton of the game: kJ of render/PlayerModel.cpp (metres, a 1.80 m
# figure facing +Z, his left at +X, arms hanging). The right side mirrors it.
# ---------------------------------------------------------------------------
KJ = {k: np.array(v, float) for k, v in dict(
    pelvis=(0, 0.97, 0), spine=(0, 1.02, 0), head=(0, 1.49, 0), up=(0.19, 1.43, 0), fore=(0.205, 1.155, 0),
    wrist=(0.21, 0.885, 0), thigh=(0.095, 0.94, 0), shin=(0.10, 0.52, 0), foot=(0.10, 0.085, 0)).items()}
GROUPS = ['thumb', 'index', 'fingers']  # the middle, ring and little fingers bend together
# The bones of the mesh: the game's 13, the hands, the joints that turn half
# as much as the limb after them (they keep the volume of a bent shoulder,
# elbow or knee), two bones for each group of fingers, and the lower edge of a
# shirt: over the front of each thigh (lap) and over the seat, where it slides
# on what is under it instead of being pulled along or cut through by it.
BONES = (['pelvis', 'spine', 'head', 'upL', 'foreL', 'upR', 'foreR', 'thighL', 'shinL', 'footL', 'thighR', 'shinR', 'footR',
          'handL', 'handR', 'shHalfL', 'shHalfR', 'elHalfL', 'elHalfR', 'knHalfL', 'knHalfR'] +
         [g + k + s for s in 'LR' for g in GROUPS for k in '12'] + ['lapL', 'lapR', 'seatL', 'seatR'])
BI = {b: i for i, b in enumerate(BONES)}
TOP = 1.785    # the top of the skull (the sole of the boot at 0)
CROSS = 1.03   # the base human is 1.75 m tall: everything across the limbs grows by this much

# Material slots (render/PlayerModel.hpp: Slot).
SHIRT, SLEEVE, SHORTS, SOCKS, SKIN, FACE, HAIR, BOOTS, GLOVES, BEARD, FOREARM, PROP, PROPCLOTH, SPARE, LEG, EYE = range(16)


def unit(v):
    return v / np.linalg.norm(v)


def rotv(axis, a):
    """rotation by `a` about `axis`"""
    x, y, z = unit(np.asarray(axis, float))
    c, s, C = np.cos(a), np.sin(a), 1 - np.cos(a)
    return np.array([[c + x * x * C, x * y * C - z * s, x * z * C + y * s], [y * x * C + z * s, c + y * y * C, y * z * C - x * s],
                     [z * x * C - y * s, z * y * C + x * s, c + z * z * C]])


def align(a, b):
    """shortest rotation taking direction a to b"""
    a, b = unit(a), unit(b)
    v = np.cross(a, b)
    s = np.linalg.norm(v)
    return np.eye(3) if s < 1e-9 else rotv(v, np.arctan2(s, a @ b))


def sstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


# ---------------------------------------------------------------------------
# The base human
# ---------------------------------------------------------------------------
class Human:
    def __init__(self, data):
        self.dir = data
        V, F, G, g = [], [], [], None
        for ln in open(os.path.join(data, '3dobjs/base.obj'), encoding='utf8'):
            p = ln.split()
            if not p:
                continue
            if p[0] == 'v':
                V.append([float(x) for x in p[1:4]])
            elif p[0] == 'g':
                g = p[1]
            elif p[0] == 'f':
                F.append([int(t.split('/')[0]) - 1 for t in p[1:]])
                G.append(g)
        self.V, self.F, self.G = np.array(V) * 0.1, F, G  # (the file is in decimetres)
        weights = json.load(open(os.path.join(data, 'rigs/default_weights.mhw'), encoding='utf8'))['weights']
        self.W = {b: (np.array([x[0] for x in l], int), np.array([x[1] for x in l], float)) for b, l in weights.items()}
        rig = json.load(open(os.path.join(data, 'rigs/default.mhskel'), encoding='utf8'))
        self.bones, self.markers = rig['bones'], rig['joints']
        self.cache = {}

    def faces(self, *groups):
        return triangles([f for f, g in zip(self.F, self.G) if g in groups])

    def target(self, name):
        """how a morph target moves each vertex (m)"""
        if name not in self.cache:
            D = np.zeros_like(self.V)
            for ln in open(os.path.join(self.dir, 'targets', name + '.target'), encoding='utf8', errors='replace'):
                p = ln.split()
                if len(p) == 4 and ln[0] != '#':
                    D[int(p[0])] = [float(x) * 0.1 for x in p[1:]]
            self.cache[name] = D
        return self.cache[name]

    def joint(self, V, bone, end='head'):
        return V[self.markers[self.bones[bone][end]]].mean(axis=0)

    def man(self, race=(1 / 3, 1 / 3, 1 / 3), muscle=0.66, weight=0.45, age='young'):
        """a man between the extremes of the targets (0..1, 0.5 the average)"""
        V = self.V.copy()
        for r, k in zip(('caucasian', 'african', 'asian'), race):
            V = V + k * self.target('macrodetails/%s-male-%s' % (r, age))
        mix = lambda x: {'min': max(0, 1 - 2 * x), 'average': 1 - abs(2 * x - 1), 'max': max(0, 2 * x - 1)}
        for a, x in mix(muscle).items():
            for b, y in mix(weight).items():
                if x * y > 0:
                    V = V + x * y * self.target('macrodetails/universal-male-%s-%smuscle-%sweight' % (age, a, b))
        return V


def triangles(faces):
    return np.array([(f[0], f[k], f[k + 1]) for f in faces for k in range(1, len(f) - 1)], int)


def normals(V, T):
    n = np.cross(V[T[:, 1]] - V[T[:, 0]], V[T[:, 2]] - V[T[:, 0]])
    N = np.zeros_like(V)
    for k in range(3):
        np.add.at(N, T[:, k], n)
    return N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-12)


# ---------------------------------------------------------------------------
# The body on the skeleton of the game
# ---------------------------------------------------------------------------
class Fit:
    """Moves the base human, or any variation of it, onto the lengths of the
    game's skeleton, in the pose it was modelled in."""

    def __init__(self, human, base):
        self.h = human
        J = self.joints(base)
        up, fo = unit(J['fore'] - J['up']), unit(J['wrist'] - J['fore'])
        bend = np.arccos(np.clip(up @ fo, -1, 1))
        # the frames of the limbs: -Y along them, +Z the front of the figure
        # with the arms and legs hanging (the frames of the game's bones)
        X = np.cross(fo, up)
        X = unit(X - (X @ up) * up)
        X = X if X[0] > 0 else -X
        Rup = np.stack([X, -up, np.cross(X, -up)], 1)
        Rfo = Rup @ rotv((1, 0, 0), -bend)
        assert (Rfo @ np.array([0, -1.0, 0])) @ fo > 0.999
        th, sh = unit(J['shin'] - J['thigh']), unit(J['foot'] - J['shin'])

        def leg(d):
            Z = unit(np.array([0, 0, 1.0]) - d[2] * d)
            return np.stack([np.cross(-d, Z), -d, Z], 1)
        # the foot of the base human points a little outwards
        toe = human.joint(base, 'toe2-1.L') - J['foot']
        self.toe_out = np.arctan2(toe[0], toe[2])
        I = np.eye(3)
        self.R = dict(pelvis=I, spine=I, head=I, up=Rup, fore=Rfo, thigh=leg(th), shin=leg(sh), foot=rotv((0, 1, 0), self.toe_out))
        self.len = dict(up=np.linalg.norm(KJ['fore'] - KJ['up']), fore=np.linalg.norm(KJ['wrist'] - KJ['fore']),
                        thigh=np.linalg.norm(KJ['shin'] - KJ['thigh']), shin=np.linalg.norm(KJ['foot'] - KJ['shin']))
        self.dir = dict(up=up, fore=fo, thigh=th, shin=sh)
        P = {k: KJ[k].copy() for k in ('pelvis', 'spine', 'head', 'up', 'thigh')}
        P['fore'] = P['up'] + up * self.len['up']
        P['wrist'] = P['fore'] + fo * self.len['fore']
        P['shin'] = P['thigh'] + th * self.len['thigh']
        P['foot'] = P['shin'] + sh * self.len['shin']
        self.P = P
        body = np.unique(human.faces('body'))
        self.top = base[body][:, 1].max() - J['skull'][1]  # the top of the head over its joint
        self.W = self.weights()

    def joints(self, V):
        j = lambda b, e='head': self.h.joint(V, b, e)
        return dict(up=j('upperarm01.L'), fore=j('lowerarm01.L'), wrist=j('wrist.L'), thigh=j('upperleg01.L'), shin=j('lowerleg01.L'),
                    foot=j('foot.L'), skull=j('head'))

    def weights(self):
        """the weights of the rig gathered on the bones of the mesh"""
        h = self.h
        W = np.zeros((len(h.V), len(BONES)))

        def add(src, *parts):
            if src in h.W:
                i, w = h.W[src]
                for b, k in parts:
                    W[i, BI[b]] += w * k
        for s in 'LR':
            q = '.' + s
            add('pelvis' + q, ('pelvis', 1))
            add('clavicle' + q, ('spine', 0.74), ('shHalf' + s, 0.26))
            add('shoulder01' + q, ('spine', 0.42), ('shHalf' + s, 0.58))
            add('upperarm01' + q, ('shHalf' + s, 0.42), ('up' + s, 0.58))
            add('upperarm02' + q, ('up' + s, 1))
            add('lowerarm01' + q, ('fore' + s, 1))
            add('lowerarm02' + q, ('fore' + s, 1))
            add('wrist' + q, ('hand' + s, 1))
            for k in range(1, 5):
                add('metacarpal%d' % k + q, ('hand' + s, 1))
            for k, g in ((1, 'thumb'), (2, 'index'), (3, 'fingers'), (4, 'fingers'), (5, 'fingers')):
                add('finger%d-1' % k + q, (g + '1' + s, 1))
                add('finger%d-2' % k + q, (g + '2' + s, 1))
                add('finger%d-3' % k + q, (g + '2' + s, 1))
            add('upperleg01' + q, ('pelvis', 0.30), ('thigh' + s, 0.70))
            add('upperleg02' + q, ('thigh' + s, 1))
            add('lowerleg01' + q, ('shin' + s, 1))
            add('lowerleg02' + q, ('shin' + s, 1))
            add('foot' + q, ('foot' + s, 1))
            for t in range(1, 6):
                for k in range(1, 4):
                    add('toe%d-%d' % (t, k) + q, ('foot' + s, 1))
            add('breast' + q, ('spine', 1))
        add('root', ('pelvis', 1))
        for b, p in (('spine05', 0.78), ('spine04', 0.48), ('spine03', 0.2), ('spine02', 0.04), ('spine01', 0.0)):
            add(b, ('pelvis', p), ('spine', 1 - p))
        for b, p in (('neck01', 0.70), ('neck02', 0.38), ('neck03', 0.10)):
            add(b, ('spine', p), ('head', 1 - p))
        for b in h.W:  # everything that hangs from the head
            q = b
            while q not in ('head', None):
                q = h.bones[q]['parent'] if q in h.bones else None
            if q == 'head':
                add(b, ('head', 1))
        for g in ('helper-l-eye', 'helper-r-eye'):
            v = np.unique(h.faces(g))
            W[v] = 0
            W[v, BI['head']] = 1
        # the joints: half bones where the two sides of a bend meet
        for s in 'LR':
            for a, b, m in (('up', 'fore', 'elHalf'), ('thigh', 'shin', 'knHalf')):
                x, y = W[:, BI[a + s]].copy(), W[:, BI[b + s]].copy()
                k = 2 * np.minimum(x, y)  # what both pull goes to the half bone
                W[:, BI[a + s]] -= k / 2
                W[:, BI[b + s]] -= k / 2
                W[:, BI[m + s]] += k
        t = W.sum(1)
        W[t > 0] /= t[t > 0, None]
        return W

    def __call__(self, V):
        W, J, P, c = self.W, self.joints(V), self.P, CROSS
        out = np.zeros_like(V)
        hip, sh = J['thigh'] * [0, 1, 1], J['up'] * [0, 1, 1]
        ky = (KJ['up'][1] - KJ['thigh'][1]) / (sh[1] - hip[1])
        wide = KJ['up'][0] / J['up'][0]

        def trunk(v):
            t = (v[:, 1] - hip[1]) / (sh[1] - hip[1])
            z0 = hip[2] + (sh[2] - hip[2]) * np.clip(t, -0.3, 1.0)
            kx = c + (wide - c) * np.clip((t - 0.35) / 0.5, 0, 1)
            return np.stack([v[:, 0] * kx, KJ['thigh'][1] + (v[:, 1] - hip[1]) * ky, (v[:, 2] - z0) * c], 1)

        def head(v):
            return np.stack([v[:, 0] * c, TOP + (v[:, 1] - J['skull'][1] - self.top) * c, (v[:, 2] - sh[2]) * c], 1)

        def limb(a, b, name):
            d = J[b] - J[a]
            L = np.linalg.norm(d)
            u, l = self.dir[name], self.len[name]
            R0 = align(d, u)

            def f(v):
                q = (v - J[a]) @ R0.T
                return P[a] + q * c + np.outer(q @ u, u) * (l / L - c)
            return f
        Rh = align(J['wrist'] - J['fore'], self.dir['fore'])
        hand = lambda v: P['wrist'] + ((v - J['wrist']) @ Rh.T) * c
        foot = lambda v: P['foot'] + (v - J['foot']) * c
        arm, fore, thigh, shin = limb('up', 'fore', 'up'), limb('fore', 'wrist', 'fore'), limb('thigh', 'shin', 'thigh'), limb('shin', 'foot', 'shin')
        mir = np.array([-1.0, 1, 1])
        side = lambda f, s: f if s == 'L' else (lambda v: f(v * mir) * mir)
        maps = {'pelvis': trunk, 'spine': trunk, 'head': head}
        for s in 'LR':
            for n, f in (('up', arm), ('fore', fore), ('thigh', thigh), ('shin', shin), ('foot', foot), ('hand', hand)):
                maps[n + s] = side(f, s)
            for g in GROUPS:
                maps[g + '1' + s] = maps[g + '2' + s] = maps['hand' + s]
            for m, a, b in (('shHalf' + s, 'spine', 'up' + s), ('elHalf' + s, 'up' + s, 'fore' + s), ('knHalf' + s, 'thigh' + s, 'shin' + s)):
                maps[m] = (lambda fa, fb: lambda v: 0.5 * (fa(v) + fb(v)))(maps[a], maps[b])
        for b, f in maps.items():
            w = W[:, BI[b]]
            k = w > 0
            if k.any():
                out[k] += w[k, None] * f(V[k])
        k = W.sum(1) == 0
        out[k] = trunk(V[k])
        return out

    # where a point (of either side) is along a limb: 0 at its start, 1 at its end
    def along(self, Q, name, start):
        s = np.where(Q[:, 0] >= 0, 1.0, -1.0)
        return (Q * np.stack([s, np.ones(len(Q)), np.ones(len(Q))], 1) - self.P[start]) @ self.dir[name] / self.len[name]


# ---------------------------------------------------------------------------
# Pieces cut out of the body
# ---------------------------------------------------------------------------
class Part:
    """A piece of surface: points as mixtures of the vertices of the human
    (so any variation of him gives the same piece) and triangles."""

    def __init__(self, rows, T):
        self.rows, self.T = rows, np.asarray(T, int)

    @staticmethod
    def of(T):
        used = np.unique(T)
        inv = np.full(T.max() + 1, -1)
        inv[used] = np.arange(len(used))
        return Part([{int(v): 1.0} for v in used], inv[T])

    def at(self, V):
        """the points of the piece from per-vertex values (positions, weights...)"""
        if not hasattr(self, 'mix'):
            K = max(len(r) for r in self.rows)
            I, C = np.zeros((len(self.rows), K), int), np.zeros((len(self.rows), K))
            for a, r in enumerate(self.rows):
                for b, (i, c) in enumerate(r.items()):
                    I[a, b], C[a, b] = i, c
            self.mix = I, C
        I, C = self.mix
        return (V[I] * (C if V.ndim == 1 else C[..., None])).sum(1)

    def clip(self, f, eps=1e-4):
        """what is left where f >= 0 (a value per point), cut clean across the triangles"""
        f = np.asarray(f, float).copy()
        f[np.abs(f) < eps] = 0.0
        rows, new, T = list(self.rows), {}, []

        def cut(a, b):
            k = (min(a, b), max(a, b))
            if k not in new:
                a, b = k
                t, r = f[a] / (f[a] - f[b]), {}
                for v, w in ((a, 1 - t), (b, t)):
                    for i, c in rows[v].items():
                        r[i] = r.get(i, 0) + c * w
                new[k] = len(rows)
                rows.append(r)
            return new[k]
        for tri in self.T:
            g = f[tri]
            if (g >= 0).all():
                if (g > 0).any():
                    T.append(tuple(tri))
                continue
            if not (g > 0).any():
                continue
            poly = []
            for k in range(3):
                a, b = tri[k], tri[(k + 1) % 3]
                if f[a] >= 0:
                    poly.append(a)
                if f[a] * f[b] < 0:
                    poly.append(cut(a, b))
            T += [(poly[0], poly[k], poly[k + 1]) for k in range(1, len(poly) - 1)]
        return Part(rows, T).compact()

    def finer(self, pick):
        """the triangles `pick` cut in four, the new points on the smooth
        surface that goes through the old ones (butterfly subdivision); the
        triangles next to them are cut to meet them"""
        wing = {}  # edge -> the points across it
        for t in self.T:
            for k in range(3):
                wing.setdefault((min(t[k], t[(k + 1) % 3]), max(t[k], t[(k + 1) % 3])), []).append(int(t[(k + 2) % 3]))
        across = lambda a, b, but: [c for c in wing.get((min(a, b), max(a, b)), []) if c != but]
        rows, new = list(self.rows), {}
        for t in self.T[pick]:
            for k in range(3):
                e = a, b = min(t[k], t[(k + 1) % 3]), max(t[k], t[(k + 1) % 3])
                if e in new:
                    continue
                mix = [(a, 0.5), (b, 0.5)]
                if len(wing[e]) == 2:
                    c, d = wing[e]
                    outer = [across(p, q, r) for p, q, r in ((a, c, b), (b, c, a), (a, d, b), (b, d, a))]
                    if all(len(o) == 1 for o in outer):
                        mix += [(c, 0.125), (d, 0.125)] + [(o[0], -0.0625) for o in outer]
                r = {}
                for v, w in mix:
                    for i, x in rows[v].items():
                        r[i] = r.get(i, 0) + x * w
                new[e] = len(rows)
                rows.append(r)
        T = []
        for t in self.T:
            m = [new.get((min(t[k], t[(k + 1) % 3]), max(t[k], t[(k + 1) % 3]))) for k in range(3)]
            split = [k for k in range(3) if m[k] is not None]
            if len(split) == 3:
                T += [(t[0], m[0], m[2]), (m[0], t[1], m[1]), (m[2], m[1], t[2]), (m[0], m[1], m[2])]
            elif len(split) == 2:
                k = 3 - sum(split)  # the edge left whole
                a, b, c = t[k], t[(k + 1) % 3], t[(k + 2) % 3]
                p, q = m[(k + 1) % 3], m[(k + 2) % 3]
                T += [(a, b, p), (a, p, q), (q, p, c)]
            elif len(split) == 1:
                k = split[0]
                a, b, c = t[k], t[(k + 1) % 3], t[(k + 2) % 3]
                T += [(a, m[k], c), (m[k], b, c)]
            else:
                T.append(tuple(t))
        return Part(rows, T)

    def compact(self):
        used = np.unique(self.T)
        inv = np.full(len(self.rows), -1)
        inv[used] = np.arange(len(used))
        return Part([self.rows[i] for i in used], inv[self.T])


def boundary_loops(T):
    """the open edges of a surface, each a list of points going round it"""
    E = {(t[k], t[(k + 1) % 3]) for t in T for k in range(3)}
    nxt = {a: b for a, b in E if (b, a) not in E}
    loops, seen = [], set()
    for s in sorted(nxt):
        if s in seen:
            continue
        l, v = [], s
        while v in nxt and v not in seen:
            seen.add(v)
            l.append(v)
            v = nxt[v]
        loops.append(np.array(l))
    return loops


def neighbours(n, T):
    N = [set() for _ in range(n)]
    for a, b, c in T:
        N[a] |= {b, c}
        N[b] |= {a, c}
        N[c] |= {a, b}
    I, M = np.zeros((n, max(len(s) for s in N)), int), np.zeros((n, max(len(s) for s in N)))
    for i, s in enumerate(N):
        for k, j in enumerate(sorted(s)):
            I[i, k], M[i, k] = j, 1
    return I, M


def smooth(P, nb, it, lam=0.5, fixed=None):
    I, M = nb
    d = np.maximum(M.sum(1), 1)[:, None]
    for _ in range(it):
        Q = P + ((P[I] * M[..., None]).sum(1) / d - P) * lam
        if fixed is not None:
            Q[fixed] = P[fixed]
        P = Q
    return P


def fair(P, nb, it, fixed=None):
    """smoothing that does not shrink"""
    for _ in range(it):
        P = smooth(smooth(P, nb, 1, 0.5, fixed), nb, 1, -0.52, fixed)
    return P


def fair_loops(P, loops, it):
    P = P.copy()
    for l in loops:
        for _ in range(it):
            P[l] += 0.5 * (0.5 * (np.roll(P[l], 1, 0) + np.roll(P[l], -1, 0)) - P[l])
    return P


# --- cross-sections: the radius of a convex slice in NA directions ---------
NA = 72


def slice_at(X, Y, H, T, level):
    """the points (x, y) where a surface with heights H crosses `level`"""
    a, b, c = H[T[:, 0]] - level, H[T[:, 1]] - level, H[T[:, 2]] - level
    out = []
    for i, j, u, v in ((0, 1, a, b), (1, 2, b, c), (2, 0, c, a)):
        k = (u < 0) != (v < 0)
        if k.any():
            t = u[k] / (u[k] - v[k])
            p, q = T[k, i], T[k, j]
            out.append(np.stack([X[p] * (1 - t) + X[q] * t, Y[p] * (1 - t) + Y[q] * t], 1))
    return np.concatenate(out) if out else np.zeros((0, 2))


def hull(p):
    p = p[np.lexsort((p[:, 1], p[:, 0]))]

    def half(q):
        s = []
        for r in q:
            while len(s) > 1 and (s[-1][0] - s[-2][0]) * (r[1] - s[-2][1]) - (s[-1][1] - s[-2][1]) * (r[0] - s[-2][0]) <= 0:
                s.pop()
            s.append(r)
        return s
    a, b = half(p), half(p[::-1])
    return np.array(a[:-1] + b[:-1])


def radii(points, c):
    """the convex hull of `points` seen from c: its radius in NA directions (0 towards +y, growing to +x)"""
    q = hull(points) - c
    th = np.arange(NA) * 2 * np.pi / NA
    D, R = np.stack([np.sin(th), np.cos(th)], 1), np.zeros(NA)
    for i in range(len(q)):
        a, e = q[i], q[(i + 1) % len(q)] - q[i]
        den = D[:, 0] * e[1] - D[:, 1] * e[0]
        with np.errstate(divide='ignore', invalid='ignore'):
            r, s = (a[0] * e[1] - a[1] * e[0]) / den, (a[0] * D[:, 1] - a[1] * D[:, 0]) / den
        ok = (np.abs(den) > 1e-12) & (r > 0) & (s >= -1e-6) & (s <= 1 + 1e-6)
        R[ok] = np.maximum(R[ok], r[ok])
    return R


def blur(R, across, along):
    """smooths a table of radii [level][direction]"""
    def kernel(s):
        k = np.arange(-int(3 * s) - 1, int(3 * s) + 2)
        g = np.exp(-0.5 * (k / s) ** 2)
        return zip(k, g / g.sum())
    if across > 0:
        R = sum(g * np.roll(R, k, axis=1) for k, g in kernel(across))
    if along > 0:
        i = np.arange(len(R))
        R = sum(g * R[np.clip(i + k, 0, len(R) - 1)] for k, g in kernel(along))
    return R


def look_up(R, level, angle, levels):
    a = (angle / (2 * np.pi)) % 1.0 * NA
    i, fa = np.floor(a).astype(int) % NA, a - np.floor(a)
    l = np.clip((level - levels[0]) / (levels[1] - levels[0]), 0, len(levels) - 1 - 1e-6)
    j, fl = l.astype(int), l - l.astype(int)
    row = lambda jj: R[jj, i] * (1 - fa) + R[jj, (i + 1) % NA] * fa
    return row(j) * (1 - fl) + row(j + 1) * fl


# ---------------------------------------------------------------------------
# The kit
# ---------------------------------------------------------------------------
class Kit:
    """Cuts the body into skin and clothes and drapes the clothes over it."""
    # the neckline: a plane from the front of the neck to the nape, dipping at the front
    NECK_FRONT, NECK_BACK = np.array([0, 1.474, 0.047]), np.array([0, 1.546, -0.078])
    HEM = 0.868                # the hem of the shirt (m)
    SLEEVE = 0.66              # where the short sleeve ends (0 shoulder, 1 elbow)
    CUFF = 0.965               # the long one (0 elbow, 1 wrist)
    SHORTS = 0.70              # the shorts (0 hip, 1 knee)
    ANKLE = 0.985              # trousers (0 knee, 1 ankle)
    # the seam between shirt and sleeve: a plane through these, across the shoulder
    SEAM_TOP, SEAM_LOW = np.array([0.180, 1.475]), np.array([0.160, 1.330])

    def __init__(self, fit, O):
        self.f, self.O = fit, O
        up = unit(np.cross(self.NECK_BACK - self.NECK_FRONT, np.array([1.0, 0, 0])))
        self.neck_up = up if up[1] > 0 else -up
        W = fit.W
        limb = lambda *names: sum(W[:, BI[n + s]] for s in 'LR' for n in names)
        self.arm = limb('up', 'fore', 'hand', 'elHalf', 'shHalf', *[g + k for g in GROUPS for k in '12'])
        self.leg = limb('thigh', 'shin', 'foot', 'knHalf')
        self.parts = {}
        body = Part.of(fit.h.faces('body'))
        # what a cloth close to the skin follows, and the skin at its edge
        # with it: a little smoother than the skin elsewhere
        self.W, own = W.copy(), np.array([next(iter(r)) for r in body.rows])
        self.W[own] = smooth(W[own], neighbours(len(own), body.T), 4, 0.5)
        at = lambda p: p.at(O)
        arm, leg = lambda p: p.at(self.arm), lambda p: p.at(self.leg)
        along = lambda name: lambda p: fit.along(at(p), name, name)
        up_, fore, thigh, shin = along('up'), along('fore'), along('thigh'), along('shin')
        cut = lambda p, value: p.clip(value(p))
        # shirts: under the neckline, over the hem
        s = cut(body, lambda p: -self.neck(at(p)))
        s = cut(s, lambda p: np.where(arm(p) > 0.5, 1.0, at(p)[:, 1] - self.HEM))
        self.parts['shirt'] = cut(s, lambda p: np.where(arm(p) > 0.4, self.SLEEVE - up_(p), 1.0))
        self.parts['top'] = cut(s, lambda p: np.where((arm(p) > 0.4) & (fore(p) > -0.2), self.CUFF - fore(p), 1.0))
        # shorts, trousers: up to under the shirt
        s = cut(body, lambda p: np.where(arm(p) > 0.3, -1.0, 0.945 - at(p)[:, 1]))
        self.parts['shorts'] = cut(s, lambda p: np.where(leg(p) > 0.3, self.SHORTS - thigh(p), 1.0))
        self.parts['trousers'] = cut(s, lambda p: np.where(shin(p) > 0.2, self.ANKLE - shin(p), 1.0))
        # skin: the head down to inside the collar, the arms from inside the
        # sleeves, the legs from inside the shorts to inside the socks
        self.parts['head'] = cut(body, lambda p: self.neck(at(p)) + 0.024)
        a = cut(body, lambda p: np.where(arm(p) > 0.4, up_(p) - 0.46, -1.0))
        self.parts['arms'] = cut(a, lambda p: np.where(up_(p) < 0.99, 1.0, 0.93 - fore(p)))
        self.parts['hands'] = cut(a, lambda p: np.where(up_(p) < 0.99, -1.0, fore(p) - 0.93))
        l = cut(body, lambda p: np.where(leg(p) > 0.4, thigh(p) - 0.42, -1.0))
        self.parts['legs'] = cut(l, lambda p: 0.13 - shin(p))
        s = cut(l, lambda p: shin(p) - 0.085)
        foot = lambda p: at(p) - fit.P['foot'] * [0, 0, 1]  # in front of the ankle, over the ground
        self.parts['socks'] = cut(s, lambda p: foot(p)[:, 1] - np.where(foot(p)[:, 2] > 0.062, 1.0, Boots.opening(foot(p)[:, 2]) - np.where(foot(p)[:, 2] > 0.03, 0.014, 0.030)))
        self.parts['feet'] = cut(l, lambda p: 0.14 - at(p)[:, 1])  # (only to shape the boots)

    def neck(self, Q):
        """height over the neckline: a scoop round the neck, not a straight cut across the shoulders"""
        return (Q - self.NECK_FRONT) @ self.neck_up - 0.040 * np.clip(np.abs(Q[:, 0]) / 0.085, 0, 1.6) ** 2

    def seam(self, Q):
        """how far a point is on the sleeve's side of the armhole (m)"""
        t = self.SEAM_LOW - self.SEAM_TOP
        n = unit(np.array([-t[1], t[0]]))
        return np.abs(Q[:, 0]) * n[0] + Q[:, 1] * n[1] - self.SEAM_TOP @ n

    def armhole(self, Q):
        """the same along the line where the sleeve is sewn on: a little into
        the chest half way down and out again round the armpit, where it runs
        between the side of the trunk and the sleeve (m)"""
        y = np.linspace(0.70, 1.70, 1001)
        x = np.interp(y, [0.90, 1.20, 1.24, 1.273, 1.305, 1.325, 1.345, 1.37, 1.40, 1.44, 1.475, 1.55], [0.270, 0.213, 0.203, 0.1950, 0.1918, 0.181, 0.170, 0.1655, 0.167, 0.173, 0.180, 0.195])
        w = np.hanning(23)
        x[11:-11] = np.convolve(x, w / w.sum(), 'valid')
        lean = np.sqrt(1 + np.gradient(x, y) ** 2)
        return (np.abs(Q[:, 0]) - np.interp(Q[:, 1], y, x)) / np.interp(Q[:, 1], y, lean)

    def dress(self, name, V):
        """a piece over the variation V of the (fitted) human"""
        p = self.parts[name]
        Q = p.at(V)
        if name in ('shirt', 'top'):
            return self.drape_shirt(p, Q, name == 'top')
        if name in ('shorts', 'trousers'):
            return self.drape_legs(p, Q, name == 'trousers')
        if name == 'socks':
            N, nb, t = normals(Q, p.T), self.nb(p), self.f.along(p.at(self.O), 'shin', 'shin')
            e = 0.0035 + 0.0015 * np.exp(-((t - 0.09) / 0.03) ** 2)
            return self.settle(p, Q + N * e[:, None], Q, N, 0.002, 2)
        return Q

    def nb(self, p):
        if not hasattr(p, 'nb'):
            p.nb, p.loops = neighbours(len(p.rows), p.T), boundary_loops(p.T)
        return p.nb

    def settle(self, p, P, Q, N, keep, it):
        """smoothed as a cloth is (the edges along themselves), never inside the body Q"""
        nb = self.nb(p)
        edge = np.zeros(len(P), bool)
        for l in p.loops:
            edge[l] = True
        for _ in range(it):
            P = fair_loops(fair(P, nb, 3, edge), p.loops, 2)
            out = ((P - Q) * N).sum(1)
            bad = out < keep
            P[bad] += N[bad] * (keep - out[bad])[:, None]
        return P

    def drape_shirt(self, p, Q, long):
        f, B, T = self.f, p.at(self.O), p.T
        n, N, arm = len(Q), normals(Q, T), p.at(self.arm)
        # --- the trunk: its slices made convex, and hanging from the chest
        y = Q[:, 1]
        levels = np.arange(0.86, 1.50, 0.01)
        trunk = T[np.abs(B[T][:, :, 0]).max(1) < 0.20]
        cuts = []
        for l in levels:
            q = slice_at(Q[:, 0], Q[:, 2], y, trunk, max(l, y.min() + 1e-3))
            cuts.append(np.concatenate([q, q * [-1, 1]]) if len(q) > 2 else cuts[-1])
        C = np.array([0.5 * (q[:, 1].min() + q[:, 1].max()) for q in cuts])
        C = np.convolve(np.pad(C, 6, 'edge'), np.ones(13) / 13, 'valid')
        th = np.arange(NA) * 2 * np.pi / NA
        ease = np.interp(levels, [0.86, 1.0, 1.15, 1.3, 1.42], [0.020, 0.022, 0.020, 0.011, 0.007])
        D = np.array([radii(q, np.array([0, c])) for q, c in zip(cuts, C)]) + ease[:, None]
        for i in range(len(levels) - 2, -1, -1):  # (the cloth falls almost straight from what holds it)
            D[i] = np.maximum(D[i], D[i + 1] - (0.05 + 0.13 * np.sin(th) ** 2) * (1 if levels[i] < 1.36 else 4) * 0.01)
        D = blur(D, 2.0, 2.5)
        cz = np.interp(y, levels, C)
        an = np.arctan2(Q[:, 0], Q[:, 2] - cz)
        r = look_up(D, y, an, levels)
        P = Q + N * 0.007
        hang = (1 - sstep(1.33, 1.45, y)) * (1 - sstep(0.35, 0.75, arm))
        P = P + (np.stack([np.sin(an) * r, y, np.cos(an) * r + cz], 1) - P) * hang[:, None]
        # --- the sleeve: a tube round the arm, a little open at the hem
        s = np.where(B[:, 0] >= 0, 1.0, -1.0)
        M = np.stack([s, np.ones(n), np.ones(n)], 1)
        S, d, L = f.P['up'], f.dir['up'], f.len['up']
        X, Z = f.R['up'][:, 0], f.R['up'][:, 2]
        rel = Q * M - S
        t, ax, az = rel @ d / L, rel @ X, rel @ Z
        bt = f.along(B, 'fore', 'fore')
        A = T[(arm[T].min(1) > 0.25) & (s[T].min(1) > 0) & (bt[T].max(1) < 0.02)]
        lv = np.arange(0.05, 0.96 if long else self.SLEEVE, 0.03)
        R = []
        for l in lv:
            q = slice_at(ax, az, t, A, l)
            R.append(radii(np.concatenate([q, [[0, 0]]]), np.zeros(2)) if len(q) > 2 else R[-1])
        D = np.array(R) + np.interp(lv, [0, 0.2, 0.4, 0.68, 1.0], [0.006, 0.009, 0.013, 0.018, 0.013])[:, None]
        for i in range(1, len(lv)):
            D[i] = np.maximum(D[i], D[i - 1] - (0.25 if long else 0.10) * 0.03 * L)
        D = blur(D, 2.0, 1.2)
        an = np.arctan2(ax, az)
        r = look_up(D, np.clip(t, lv[0], lv[-1]), an, lv)
        tube = (S + np.outer(t * L, d) + np.outer(np.sin(an) * r, X) + np.outer(np.cos(an) * r, Z)) * M
        k = sstep(0.22, 0.42, t) * sstep(0.55, 0.9, arm) * ((1 - sstep(0.62, 0.88, t)) if long else 1)
        if long:  # over the elbow and the forearm: a little room, closing at the cuff
            e = np.interp(np.where(bt > 0, 1 + bt, np.minimum(t, 1)), [0.4, 0.7, 1.0, 1.4, 1.8, 1.965], [0.010, 0.012, 0.012, 0.012, 0.009, 0.0055])
            P = P + (Q + N * e[:, None] - P) * (sstep(0.35, 0.6, np.where(bt > 0, 1 + bt, t)) * sstep(0.55, 0.9, arm))[:, None]
        P = P + (tube - P) * k[:, None]
        P = self.settle(p, P, Q, N, 0.005, 5)
        # the hem is never a perfect ring
        w = (1 - sstep(self.HEM, self.HEM + 0.10, B[:, 1])) * (arm < 0.3)
        a = np.arctan2(B[:, 0], B[:, 2])
        P[:, 1] += w * (0.004 * np.sin(3 * a + 0.7) + 0.0025 * np.sin(7 * a))
        k = w * (0.0035 * np.sin(5 * a + 0.4) + 0.002 * np.sin(9 * a))
        return P + np.stack([np.sin(a) * k, 0 * k, np.cos(a) * k], 1)

    def drape_legs(self, p, Q, long):
        f, B, T = self.f, p.at(self.O), p.T
        n, N, y = len(Q), normals(Q, T), Q[:, 1]
        s = np.where(B[:, 0] >= 0, 1.0, -1.0)
        M = np.stack([s, np.ones(n), np.ones(n)], 1)
        # --- round the hips
        levels = np.arange(0.84, 0.95, 0.01)
        cuts = [slice_at(Q[:, 0], Q[:, 2], y, T, min(l, y.max() - 1e-3)) for l in levels]
        cuts = [np.concatenate([q, q * [-1, 1]]) for q in cuts]
        C = np.array([0.5 * (q[:, 1].min() + q[:, 1].max()) for q in cuts])
        ease = np.interp(levels, [0.84, 0.88, 0.94], [0.009, 0.007, 0.003])
        D = blur(np.array([radii(q, np.array([0, c])) for q, c in zip(cuts, C)]) + ease[:, None], 1.5, 1.5)
        cz = np.interp(y, levels, C)
        an = np.arctan2(Q[:, 0], Q[:, 2] - cz)
        r = look_up(D, y, an, levels)
        hips = np.stack([np.sin(an) * r, y, np.cos(an) * r + cz], 1)
        # --- each leg: a loose tube along the thigh (and down the shin)
        q = Q * M
        H, d, X, Z, L = f.P['thigh'], f.dir['thigh'], f.R['thigh'][:, 0], f.R['thigh'][:, 2], f.len['thigh']
        K, d2, X2, Z2, L2 = f.P['shin'], f.dir['shin'], f.R['shin'][:, 0], f.R['shin'][:, 2], f.len['shin']
        t, t2 = (q - H) @ d / L, (q - K) @ d2 / L2
        low = t2 > 0
        u = np.where(low, 1 + t2, np.minimum(t, 1.0))
        centre = np.where(low[:, None], K + np.outer(t2 * L2, d2), H + np.outer(t * L, d))
        Xv, Zv = np.where(low[:, None], X2, X), np.where(low[:, None], Z2, Z)
        ax, az = ((q - centre) * Xv).sum(1), ((q - centre) * Zv).sum(1)
        A = T[s[T].min(1) > 0]
        lv = np.arange(0.18, 1.97 if long else self.SHORTS, 0.02)
        R = []
        for l in lv:
            c = slice_at(ax, az, u, A, l)
            R.append(radii(c, np.zeros(2)) if len(c) > 2 else R[-1])
        e = np.interp(lv, [0.18, 0.5, 1.0, 1.5, 1.95], [0.010, 0.016, 0.020, 0.020, 0.024]) if long else np.interp(lv, [0.18, 0.4, 0.7], [0.010, 0.019, 0.028])
        D = np.array(R) + e[:, None]
        for i in range(1, len(lv)):
            D[i] = np.maximum(D[i], D[i - 1] - (0.10 if long else 0.05) * 0.02 * L)
        D = blur(D, 2.5, 1.5)
        an = np.arctan2(ax, az)
        r = look_up(D, np.clip(u, lv[0], lv[-1]), an, lv)
        tube = (centre + (np.sin(an) * r)[:, None] * Xv + (np.cos(an) * r)[:, None] * Zv) * M
        P = Q + N * 0.008
        P = P + (hips - P) * ((1 - sstep(0.10, 0.30, t)) * sstep(0.86, 0.90, y))[:, None]
        P = P + (tube - P) * sstep(0.24, 0.44, t)[:, None]
        # the crotch hangs a little lower than the body's
        P[:, 1] -= 0.030 * np.exp(-(Q[:, 0] / 0.05) ** 2) * np.exp(-((y - 0.835) / 0.045) ** 2) * (1 - sstep(0.86, 0.885, y))
        P = self.settle(p, P, Q, N, 0.004, 6)
        near = (t > 0.12) & (P[:, 0] * s < 0.004)  # the two legs do not go into each other
        P[near, 0] = 0.004 * s[near]
        if not long:  # a hem that is not a perfect ring
            w = sstep(self.SHORTS - 0.25, self.SHORTS, f.along(B, 'thigh', 'thigh'))
            P += (np.outer(w * (0.003 * np.sin(3 * an + 1.0) + 0.002 * np.sin(5 * an)), d)) * M
        return P


# ---------------------------------------------------------------------------
# Boots
# ---------------------------------------------------------------------------
class Boots:
    """A boot round the foot of the base human: slices of the foot from the
    heel to the toes give its width and height; the sole is flat, on the
    ground. The sock goes into its top. `u` goes round it (0 on top, 0.5
    under the sole), `v` from the heel to the toe."""
    SEGS = 20

    @staticmethod
    def opening(z):
        """how high the boot goes up (over the ground) at z in front of the
        ankle: over the heel, under the ankle bones, up the instep"""
        return np.interp(z, [-0.065, -0.030, 0.005, 0.035, 0.060], [0.104, 0.093, 0.087, 0.102, 0.130])

    def __init__(self, fit, feet, O):
        self.f = fit
        P, R = fit.P['foot'], fit.R['foot']
        Q, T = feet.at(O), feet.T
        left = Q[T][:, :, 0].min(1) > 0
        L = (Q - P) @ R + [0, P[1], 0]  # the frame of the foot: x to his left, y up from the ground, z to the toes
        used = np.unique(T[left])
        sole, heel, toe = L[used, 1].min(), L[used, 2].min(), L[used, 2].max()
        a, b = heel - 0.007, toe + 0.011
        z = a + (b - a) * np.array([0, 0.012, 0.045, 0.10, 0.17, 0.25, 0.34, 0.43, 0.53, 0.63, 0.73, 0.82, 0.89, 0.94, 0.975, 0.993, 1.0])
        C, D = [], []
        for zi in z:
            q = slice_at(L[:, 0], L[:, 1], L[:, 2], T[left], np.clip(zi, heel + 0.008, toe - 0.012))
            q = q[q[:, 1] < max(self.opening(zi), sole + 0.03)]
            c = 0.5 * (q.min(0) + q.max(0))
            C.append(c)
            D.append(radii(q, c) + 0.005)
        C, D = np.array(C), blur(np.array(D), 2.5, 0.6)
        i = np.arange(self.SEGS + 1) * NA / self.SEGS
        an = i * 2 * np.pi / NA
        rings = []
        for k, zi in enumerate(z):
            r = np.interp(i, np.arange(NA + 1), np.append(D[k], D[k][0]))
            x, y = C[k, 0] + np.sin(an) * r, C[k, 1] + np.cos(an) * r
            arch = 0.003 * np.exp(-((zi - 0.045) / 0.035) ** 2)
            y = y - (y.min() - arch) * np.clip((0.055 - y) / (0.055 - y.min()), 0, 1)  # the sole plate, down to the ground
            y = np.where(y < arch + 0.004, arch, y)
            # the toe box stands up over the toes
            box = np.interp(zi, [0.05, 0.10, 0.14, 0.175, toe], [0.0, 0.066, 0.055, 0.050, 0.044])
            if y.max() < box:
                y = y * np.where(y > 0.015, 1 + (box / y.max() - 1) * sstep(0.015, y.max(), y), 1)
            # a rounded heel and toe
            e = np.sqrt(np.clip(1 - np.clip(1 - np.minimum((zi - a) / 0.012, (b - zi) / 0.040), 0, 1) ** 2, 0, 1))
            mid = np.array([C[k, 0], 0.020 if zi > 0 else 0.030])
            rings.append(np.stack([mid[0] + (x - mid[0]) * e, mid[1] + (y - mid[1]) * (0.12 + 0.88 * e), np.full(len(x), zi)], 1))
        G = np.array(rings)
        n, s = len(z), self.SEGS + 1
        local = G.reshape(-1, 3)
        quads = [(j * s + i, j * s + i + 1, (j + 1) * s + i + 1, (j + 1) * s + i) for j in range(n - 1) for i in range(self.SEGS)]
        T = [t for q in quads for t in ((q[0], q[1], q[2]), (q[0], q[2], q[3]))]
        v = (z - a) / (b - a)
        uv = np.stack(np.meshgrid(np.arange(s) / self.SEGS, v), -1).reshape(-1, 2)
        T = np.array(T)
        out = np.cross(local[T[:, 1]] - local[T[:, 0]], local[T[:, 2]] - local[T[:, 0]])
        if ((local[T].mean(1) - np.array([C[:, 0].mean(), 0.045, 0.5 * (a + b)])) * out).sum() < 0:
            T = T[:, ::-1]
        # the studs: short pegs under the sole (in the grass while he stands)
        S, first = [], len(local)
        for x, zz, r in ((-0.024, 0.178, 0.0046), (0.018, 0.172, 0.0046), (-0.032, 0.140, 0.0050), (0.028, 0.128, 0.0050), (-0.002, 0.152, 0.0046),
                         (-0.016, -0.034, 0.0052), (0.016, -0.034, 0.0052), (-0.018, 0.004, 0.0050), (0.018, 0.004, 0.0050)):
            c, k = np.interp(zz, z, C[:, 0]) + x, len(local)
            t = np.arange(5) * 2 * np.pi / 5
            peg = [np.stack([c + r * m * np.cos(t), np.full(5, h), zz + r * m * np.sin(t)], 1) for h, m in ((0.002, 1.25), (-0.0095, 0.8))]
            local = np.concatenate([local] + peg)
            uv = np.concatenate([uv, np.tile([0.5, np.interp(zz, z, v)], (10, 1))])
            for i in range(5):
                j = (i + 1) % 5
                S += [(k + i, k + j, k + 5 + j), (k + i, k + 5 + j, k + 5 + i)]
            S += [(k + 5, k + 5 + i, k + 6 + i) for i in range(1, 4)]
        # (the ankles of the game are a little lower than those of the human:
        # the sole on the ground there, the studs in it)
        local[:, 1] += (P[1] - KJ['foot'][1]) * (1 - sstep(0.025, 0.085, local[:, 1]))
        self.points1, self.T1, self.uv1, self.first_stud = local, np.concatenate([T, np.array(S)]), uv, first

    def both(self):
        """both boots: points in the bind pose, triangles, uv, which points are studs"""
        P, R = self.f.P['foot'], self.f.R['foot']
        A = (self.points1 - [0, P[1], 0]) @ R.T + P
        n = len(A)
        stud = np.arange(n) >= self.first_stud
        return (np.concatenate([A, A * [-1, 1, 1]]), np.concatenate([self.T1, self.T1[:, ::-1] + n]), np.tile(self.uv1, (2, 1)), np.tile(stud, 2))


# ---------------------------------------------------------------------------
# The pieces of the figure as the game draws them
# ---------------------------------------------------------------------------
def signed(h, name, up='-incr', down='-decr'):
    """a target that goes both ways, on both sides of the face or the body"""
    d = np.zeros_like(h.V)
    group, n = name.split('/')
    for side in (('l-', 'r-') if group in ('eyes', 'cheek', 'ears', 'armslegs') else ('',)):
        d = d + 0.5 * (h.target('%s/%s%s%s' % (group, side, n, up)) - h.target('%s/%s%s%s' % (group, side, n, down)))
    return d


def one_way(h, name):
    group, n = name.split('/')
    return sum(h.target('%s/%s%s' % (group, side, n)) for side in (('l-', 'r-') if group in ('eyes', 'cheek', 'ears') else ('',)))


def variations(h, base):
    """name -> how the human changes: the whole body, then the face"""
    man = lambda **k: h.man(**k) - base
    out = {
        'european': man(race=(1, 0, 0)), 'african': man(race=(0, 1, 0)), 'asian': man(race=(0, 0, 1)),
        'strong': man(muscle=1.0), 'slight': man(muscle=0.30), 'heavy': man(weight=0.90), 'lean': man(weight=0.12),
        'older': man(age='old', muscle=0.62, weight=0.5), 'vshape': signed(h, 'torso/torso-vshape'),
        'chest': signed(h, 'torso/torso-muscle-pectoral') + signed(h, 'torso/torso-muscle-dorsi'),
        'armMuscle': sum(signed(h, 'armslegs/' + n) for n in ('upperarm-muscle', 'upperarm-shoulder-muscle', 'lowerarm-muscle')),
        'legMuscle': sum(signed(h, 'armslegs/' + n) for n in ('upperleg-muscle', 'lowerleg-muscle')),
    }
    for key, name in (('headWidth', 'head/head-scale-horiz'), ('headHeight', 'head/head-scale-vert'), ('headDepth', 'head/head-scale-depth'),
                      ('nape', 'head/head-back-scale-depth'), ('faceFat', 'head/head-fat'), ('foreheadHeight', 'forehead/forehead-scale-vert'),
                      ('temples', 'forehead/forehead-temple'), ('foreheadRound', 'forehead/forehead-nubian'), ('eyeSize', 'eyes/eye-scale'),
                      ('eyeOpen', 'eyes/eye-height2'), ('eyeBags', 'eyes/eye-bag'), ('noseWidth', 'nose/nose-scale-horiz'),
                      ('noseLength', 'nose/nose-scale-vert'), ('noseDepth', 'nose/nose-scale-depth'), ('noseHump', 'nose/nose-hump'),
                      ('nostrils', 'nose/nose-flaring'), ('noseBridge', 'nose/nose-width1'), ('noseVolume', 'nose/nose-volume'),
                      ('noseTipWidth', 'nose/nose-point-width'), ('mouthWidth', 'mouth/mouth-scale-horiz'),
                      ('upperLip', 'mouth/mouth-upperlip-volume'), ('lowerLip', 'mouth/mouth-lowerlip-volume'),
                      ('upperLipHeight', 'mouth/mouth-upperlip-height'), ('lowerLipHeight', 'mouth/mouth-lowerlip-height'),
                      ('cupidsBow', 'mouth/mouth-cupidsbow'), ('philtrum', 'mouth/mouth-philtrum-volume'), ('jawBones', 'chin/chin-bones'),
                      ('chinWidth', 'chin/chin-width'), ('chinHeight', 'chin/chin-height'), ('chinForward', 'chin/chin-prominent'),
                      ('jawDrop', 'chin/chin-jaw-drop'), ('chinCleft', 'chin/chin-cleft'), ('underbite', 'chin/chin-prognathism'),
                      ('cheekBones', 'cheek/cheek-bones'), ('cheekVolume', 'cheek/cheek-volume'), ('cheekInner', 'cheek/cheek-inner'),
                      ('earSize', 'ears/ear-scale'), ('earWing', 'ears/ear-wing'), ('earLobe', 'ears/ear-lobe'),
                      ('neckWidth', 'neck/neck-scale-horiz'), ('neckDepth', 'neck/neck-scale-depth'), ('doubleChin', 'neck/neck-double')):
        out[key] = signed(h, name)
    for key, name, up, down in (('foreheadSlope', 'forehead/forehead-trans', '-backward', '-forward'), ('browRidge', 'eyebrows/eyebrows-trans', '-forward', '-backward'),
                                ('browHeight', 'eyebrows/eyebrows-trans', '-up', '-down'), ('browAngle', 'eyebrows/eyebrows-angle', '-up', '-down'),
                                ('eyeTilt', 'eyes/eye-corner2', '-up', '-down'), ('eyeInner', 'eyes/eye-corner1', '-up', '-down'),
                                ('epicanthus', 'eyes/eye-epicanthus', '-in', '-out'), ('eyeFold', 'eyes/eye-eyefold', '-down', '-up'),
                                ('eyeSpacing', 'eyes/eye-trans', '-out', '-in'), ('eyeDepth', 'eyes/eye-push1', '-in', '-out'),
                                ('noseTip', 'nose/nose-point', '-up', '-down'), ('noseCurve', 'nose/nose-curve', '-convex', '-concave'),
                                ('noseHeight', 'nose/nose-trans', '-up', '-down'), ('mouthHeight', 'mouth/mouth-trans', '-up', '-down'),
                                ('mouthCorners', 'mouth/mouth-angles', '-up', '-down'), ('laughLines', 'mouth/mouth-laugh-lines', '-in', '-out')):
        out[key] = signed(h, name, up, down)
    for shape in ('oval', 'round', 'square', 'rectangular', 'triangular', 'invertedtriangular', 'diamond'):
        out[shape] = one_way(h, 'head/head-' + shape)
    return out


class Piece:
    """What the game draws as one part. `points(V)`: its vertices for the
    variation V of the (fitted) human."""

    def __init__(self, name, T, points, weights, slot):
        self.name, self.T, self.points, self.W = name, np.asarray(T, int), points, weights
        n = len(weights)
        self.slot = np.full(n, slot) if np.isscalar(slot) else np.asarray(slot)
        self.uv, self.aux = np.zeros((n, 2)), np.zeros(n)
        self.color = np.zeros((n, 4))      # occlusion, then what the material needs (0..1)
        self.weld = np.arange(n)           # points with the same number share a normal
        self.keep_edges = False


def over_the_hips(W, P, arm):
    """the lower edge of a shirt goes to the bones that slide over the thighs
    and the seat; at the sides it stays with the body, between the thighs it
    lies across them, held by both. (It gives way over a hand's breadth and
    more: the cloth folds softly there, a narrow band folds in jags.)"""
    low = 0.9 * (1 - sstep(0.90, 1.10, P[:, 1])) * (arm < 0.3)
    front, back, left = low * sstep(0.02, 0.09, P[:, 2]), low * sstep(0.0, 0.06, -P[:, 2]), sstep(-0.05, 0.05, P[:, 0])
    W = W * (1 - front - back)[:, None]
    for bone, k in (('lap', front), ('seat', back)):
        W[:, BI[bone + 'L']] += k * left
        W[:, BI[bone + 'R']] += k * (1 - left)
    return W


def between_the_legs(W, P):
    """where the legs of the shorts meet the cloth is held by the pelvis and by
    both thighs, and goes over to its own thigh a hand's breadth down it"""
    pelvis, spine = [BI['pelvis']], [BI['spine']]
    low = (1 - sstep(0.88, 0.95, P[:, 1]))[:, None]
    W = W.copy()  # (the bent back does not pull at the seat)
    W[:, pelvis] += W[:, spine] * low
    W[:, spine] *= 1 - low
    seam = P[(np.abs(P[:, 0]) < 1e-4) & (P[:, 1] < 0.87) & (P[:, 2] > -0.04)]
    d = np.sqrt(((P[:, None] - seam[None]) ** 2).sum(2).min(1))
    k, left = 1 - sstep(0.0, 0.075, d), sstep(-0.012, 0.012, P[:, 0])
    W *= (1 - k)[:, None]
    W[:, BI['pelvis']] += 0.60 * k
    W[:, BI['thighL']] += 0.40 * k * left
    W[:, BI['thighR']] += 0.40 * k * (1 - left)
    return W


def cloth_piece(kit, name, slot, V0):
    """a garment with the inside of its hems (nobody sees through it to the
    air inside) and, on a shirt, the rib of the collar"""
    p, f = kit.parts[name], kit.f
    B0, Q0 = kit.dress(name, V0), p.at(V0)
    n, N0 = len(B0), normals(Q0, p.T)
    kit.nb(p)
    W = p.at(kit.W) if name == 'socks' else smooth(p.at(f.W), p.nb, 4, 0.5)
    if name in ('shirt', 'top'):  # round the armholes cloth gives over a wider stretch than skin
        W += (smooth(W, p.nb, 10, 0.5) - W) * (1 - sstep(0.035, 0.075, np.abs(kit.seam(Q0))))[:, None]
        W = over_the_hips(W, B0, p.at(kit.arm))
    elif name != 'socks':
        W = between_the_legs(W, Q0)
    arm, T, extra = p.at(kit.arm), [p.T], []  # extra: (loop, kind)
    first, source = n, [np.arange(n)]
    for l in p.loops:
        c = Q0[l].mean(0)
        if name in ('shirt', 'top') and c[1] > 1.40 and abs(c[0]) < 0.02:
            kind = 'collar'
        elif name in ('shirt', 'top') and arm[l].mean() < 0.5:
            kind = 'hem'
        elif name in ('shirt', 'top'):
            kind = 'cuff'
        elif name == 'socks' and c[1] < 0.3 or name in ('shorts', 'trousers') and c[1] > 0.9:
            continue  # (inside the boot, under the shirt)
        else:
            kind = name
        rings, m = 4 if kind == 'collar' else 2, len(l)
        i = np.arange(m)
        j = (i + 1) % m
        for r in range(rings - 1):
            a, b = first + r * m, first + (r + 1) * m
            T += [np.stack([a + j, a + i, b + i], 1), np.stack([a + j, b + i, b + j], 1)]
        source += [l] * rings
        extra.append((l, kind))
        first += rings * m

    def points(V):
        P, Q = kit.dress(name, V), p.at(V)
        N = normals(Q, p.T)
        out = [P]
        for l, kind in extra:
            s = np.where(Q0[l][:, :1] >= 0, 1.0, -1.0)
            along = lambda d: np.concatenate([s, np.ones((len(l), 2))], 1) * d
            if kind == 'collar':
                c = P[l].mean(0)
                o = (P[l] - c) - np.outer((P[l] - c) @ kit.neck_up, kit.neck_up)
                o /= np.linalg.norm(o, axis=1, keepdims=True)
                out += [P[l], P[l] + kit.neck_up * 0.0115 - o * 0.0005, P[l] + kit.neck_up * 0.0120 - o * 0.0040, P[l] - kit.neck_up * 0.012 - o * 0.0060]
            else:
                into, room = {'hem': (np.array([0, 1.0, 0]) * 0.030, 0.0055), 'cuff': (-along(f.dir['fore' if name == 'top' else 'up']) * (0.015 if name == 'top' else 0.024), 0.0012),
                              'shorts': (-along(f.dir['thigh']) * 0.028, 0.0015), 'trousers': (-along(f.dir['shin']) * 0.020, 0.0030),
                              'socks': (along(f.dir['shin']) * 0.006, -0.0025)}[kind]  # (tight on the leg)
                if kind == 'socks':  # (down the leg as it narrows below the knee)
                    into = into - N[l] * (into * N[l]).sum(1, keepdims=True)
                out += [P[l], Q[l] + N[l] * room + into]
        return np.concatenate(out)
    source = np.concatenate(source)  # the point of the cloth each vertex belongs to
    piece = Piece(name, np.concatenate(T), points, W[source], slot)
    piece.source, piece.cloth, piece.edges, piece.part = source, n, extra, p
    return piece


# ---------------------------------------------------------------------------
# What the materials need at each vertex
# ---------------------------------------------------------------------------
def edge_distance(piece, P):
    """from each point of the cloth to the nearest visible edge (m)"""
    e = np.concatenate([P[l] for l, _ in piece.edges])
    return np.array([np.sqrt(((e - p) ** 2).sum(1).min()) for p in P])


def shirt_coordinates(kit, piece, V0):
    """uv: `s` across the shirt, from 0 in the middle of the chest and of the
    back to +-0.25 at his left and right sides under the arms (by the length
    of the cloth: stripes run straight down it and end at the seams), and `v`
    from the hem (0) to the neckline (1). aux: how far a point is in front of
    the seams down the sides and along the shoulders (m, negative behind).
    With these the shader has the front and the back of the shirt without a
    cut in the mesh."""
    P = piece.points(V0)[:piece.cloth]
    p = kit.parts[piece.name]
    x, y, z, side = np.abs(P[:, 0]), P[:, 1], P[:, 2], np.where(P[:, 0] >= 0, 1.0, -1.0)
    trunk = p.T[(p.at(kit.arm)[p.T].max(1) < 0.6)]
    levels = np.arange(kit.HEM + 0.012, 1.345, 0.02)
    th = np.arange(NA) * 2 * np.pi / NA
    S, F, centre, wide = [], [], [], 0.0
    for l in levels:
        q = slice_at(P[:, 0], P[:, 2], y, trunk, l)
        q = np.concatenate([q, q * [-1, 1]])
        c = np.array([0, 0.5 * (q[:, 1].min() + q[:, 1].max())])
        r = radii(q, c)
        X, Z = np.sin(th) * r, np.cos(th) * r
        half = NA // 2 + 1  # from the front round his left to the back
        arc = np.concatenate([[0], np.cumsum(np.hypot(np.diff(X[:half]), np.diff(Z[:half])))])
        k = np.argmax(X[:half])
        S.append(np.where(np.arange(half) <= k, arc, arc[-1] - arc))
        F.append(arc[k] - arc)
        centre.append(c[1])
        wide = arc[k]
    table = lambda t: np.array([np.concatenate([r, r[-2:0:-1]]) for r in t])
    cz, an = np.interp(y, levels, centre), None
    an = np.arctan2(x, z - cz)
    s1, d1 = look_up(table(S), y, an, levels), look_up(table(F), y, an, levels)
    front, back = (X[:k + 1], arc[:k + 1]), (X[k:half][::-1], (arc[-1] - arc[k:])[::-1])  # at the top of these slices: how far across, how much cloth
    # over the armpits: straight up from there, the front meeting the back on the shoulders
    bins = np.arange(0.06, 0.22, 0.01)
    ridge = np.array([P[(np.abs(x - b) < 0.012) & (y > 1.40)][:, [1, 2]][np.argmax(P[(np.abs(x - b) < 0.012) & (y > 1.40)][:, 1])][1] for b in bins])
    ridge = np.convolve(np.pad(ridge, 2, 'edge'), np.ones(5) / 5, 'valid')
    d2 = z - np.interp(x, bins, ridge)
    up = lambda t: np.interp(x, *t) + np.maximum(x - t[0].max(), 0)
    s2 = up(back) + (up(front) - up(back)) * sstep(-0.055, 0.055, d2)  # (the two go over into each other: no step on the shoulder)
    # (what is past the shoulder's end is the sleeve's: no strip of another
    # stripe shows in the corner)
    most = 0.221 * wide / 0.25
    s2 = most - np.log1p(np.exp((most - s2) / 0.004)) * 0.004
    k = sstep(1.27, 1.36, y)
    s, d = s1 + (s2 - s1) * k, d1 + (d2 - d1) * k
    # (and no kinks in the lines over the shoulders)
    signed_s = side * s
    even = smooth(signed_s[:, None], neighbours(len(P), piece.T[(piece.T < piece.cloth).all(1)]), 8, 0.5)[:, 0]
    signed_s += (even - signed_s) * sstep(1.33, 1.40, y) * sstep(0.05, 0.09, x)
    s = np.abs(signed_s)
    uv = np.stack([side * s * 0.25 / wide, (y - kit.HEM) / (1.500 - kit.HEM)], 1)
    return uv, d


def occlusion(P, N, V, T, pixel, count=160):
    """how open to the light each point P is (0..1), among the surface (V, T)"""
    rng = np.random.default_rng(7)
    a, b, c = V[T[:, 0]], V[T[:, 1]], V[T[:, 2]]
    m = np.ceil(0.5 * np.linalg.norm(np.cross(b - a, c - a), axis=1) / pixel ** 2 * 3).astype(int)
    t = np.repeat(np.arange(len(T)), m)
    u, v = rng.random(len(t)), rng.random(len(t))
    flip = u + v > 1
    u[flip], v[flip] = 1 - u[flip], 1 - v[flip]
    S = a[t] + (b[t] - a[t]) * u[:, None] + (c[t] - a[t]) * v[:, None]
    Q = P + N * pixel * 1.5
    W = int(np.linalg.norm(np.maximum(S.max(0), Q.max(0)) - np.minimum(S.min(0), Q.min(0))) / pixel) + 2
    lit, all_ = np.zeros(len(P)), np.zeros(len(P))
    k = np.arange(count) + 0.5
    yy, ph = 1 - 2 * k / count, np.pi * (1 + 5 ** 0.5) * k
    for d in np.stack([np.cos(ph) * np.sqrt(1 - yy * yy), yy, np.sin(ph) * np.sqrt(1 - yy * yy)], 1):
        e = unit(np.cross(d, [0, 0, 1.0] if abs(d[2]) < 0.9 else [1.0, 0, 0]))
        f = np.cross(d, e)
        x0, y0 = min((S @ e).min(), (Q @ e).min()), min((S @ f).min(), (Q @ f).min())
        cell = lambda q: ((q @ e - x0) / pixel).astype(int) * W + ((q @ f - y0) / pixel).astype(int)
        cs, cq = cell(S), cell(Q)
        top = np.full(W * W, -1e9, np.float32)
        np.maximum.at(top, cs, (S @ d).astype(np.float32))
        w = np.maximum(N @ d, 0)
        lit += w * (Q @ d > top[cq] - pixel * 1.5)
        all_ += w
    return lit / np.maximum(all_, 1e-9)


# ---------------------------------------------------------------------------
# The head: its map, and what the game paints on it
# ---------------------------------------------------------------------------
class Face:
    """Where things are on the head. The head texture of the game is a map by
    longitude and latitude (u = 0.5 the middle of the face, growing to his
    left; v = 1 the crown), and the face takes the window fu, fv of it, where
    imported photos and the painted hair of saved players were placed: eyes,
    brows, nose and mouth stay where they were in it."""
    LON = 0.389  # of the eyes

    def __init__(self, human, O):
        eye = human.faces('helper-l-eye')
        v = O[np.unique(eye)]
        self.eye = 0.5 * (v.min(0) + v.max(0))
        self.eye_r = 0.5 * (v[:, 1].max() - v[:, 1].min())
        self.zc = v[:, 2].max() - self.eye[0] / np.tan(self.LON)
        self.neck = np.array([1.470, 1.556, -0.005])  # under the chin the axis goes back to the middle of the neck
        y = self.eye[1]
        self.mouth_y = y - 0.0732
        # heights on the middle of the face and the latitudes they have in the map
        self.raw = np.array([-np.pi / 2, -1.02, -0.71, -0.41, 0.0, 0.253, 0.80, np.pi / 2])
        self.lat = np.array([-np.pi / 2, -0.84, -0.48, -0.286, 0.005, 0.170, 0.66, np.pi / 2])

    def lon(self, Q):
        return np.arctan2(Q[:, 0], Q[:, 2] - self.axis(Q))

    def axis(self, Q):
        return np.interp(Q[:, 1], self.neck[:2], [self.neck[2], self.zc])

    def uv(self, Q):
        lon = self.lon(Q)
        raw = np.arctan2(Q[:, 1] - self.eye[1], np.hypot(Q[:, 0], Q[:, 2] - self.axis(Q)))
        lat = np.interp(raw, self.raw, self.lat)
        return np.stack([(lon + np.pi) / (2 * np.pi), (lat + np.pi / 2) / np.pi], 1)

    @staticmethod
    def window(uv):
        """from the map to the window of the face (0..1, fv down)"""
        return np.stack([(uv[:, 0] - 0.5) / 0.36 + 0.5, 1 - (uv[:, 1] - 0.12) / 0.66], 1)

    # contours, from the shape of the base head (metres over the figure's ground)
    def lips(self, Q):
        """> 0 on the lips (about the distance to their border, m)"""
        x, y = np.abs(Q[:, 0]), Q[:, 1] - self.mouth_y
        top = np.interp(x, [0, 0.0020, 0.0050, 0.0090, 0.0150, 0.0205, 0.0250, 0.0272], [0.0108, 0.0114, 0.0122, 0.0108, 0.0070, 0.0026, -0.0020, -0.0044])
        low = np.interp(x, [0, 0.0060, 0.0110, 0.0165, 0.0210, 0.0250, 0.0272], [-0.0160, -0.0156, -0.0142, -0.0118, -0.0095, -0.0072, -0.0050])
        return np.where(Q[:, 2] > self.zc + 0.03, np.minimum(np.minimum(top - y, y - low), 0.0272 - x), -1.0)

    def beard(self, Q):
        """> 0 where a beard grows (about the distance to its border, m)"""
        x, y, lon = np.abs(Q[:, 0]), Q[:, 1] - self.eye[1], np.abs(self.lon(Q))
        # over the cheeks to the sideburns, along the jaw to the ear, under the chin
        cheek = np.interp(lon, [0.0, 0.22, 0.34, 0.55, 0.85, 1.12, 1.32, 1.42, 1.48], [-0.0505, -0.0530, -0.0590, -0.0600, -0.0540, -0.0420, -0.0270, -0.0100, 0.0100])
        neck = np.interp(lon, [0.0, 0.6, 1.1, 1.45, 1.70], [-0.136, -0.133, -0.118, -0.088, -0.050])
        back = np.interp(y, [-0.135, -0.100, -0.070, -0.045, 0.0], [1.20, 1.44, 1.60, 1.70, 1.72])
        d = np.minimum(np.minimum(cheek - y, y - neck), (back - lon) * 0.080)
        d = np.minimum(d, 0.6 * (-0.006 - y) + 0.006 * (lon < 1.2))  # it ends in front of the ear little by little
        # thin at both sides under the lower lip
        low = y - (self.mouth_y - self.eye[1])
        thin = 0.0025 + 0.0085 * np.hypot((x - 0.0125) / 0.0070, (low + 0.0200) / 0.0065)
        return np.minimum(np.minimum(d, thin), -self.lips(Q) - 0.001)

    def scalp(self, Q):
        """> 0 where hair grows: the hairline, the temples, the sideburns, round the ears, the nape"""
        y, lon = Q[:, 1] - self.eye[1], np.abs(self.lon(Q))
        line = np.interp(lon, [0.0, 0.25, 0.48, 0.66, 0.80, 0.92, 1.02, 1.14, 1.30], [0.0620, 0.0627, 0.0640, 0.0634, 0.0578, 0.0450, 0.0320, 0.0200, 0.0110])
        line = np.where(lon > 1.30, np.interp(lon, [1.30, 1.45, 1.75, 1.98, 2.15, 2.40, 2.75, np.pi], [0.0120, 0.0110, 0.0130, 0.0040, -0.0290, -0.0640, -0.0800, -0.0830]), line)
        slope = np.interp(lon, [0.6, 0.95, 1.2, 1.3, 1.9, 2.1, 2.4], [1.0, 0.55, 0.6, 1.0, 0.7, 0.45, 0.9])
        burn = np.minimum(np.minimum((lon - np.interp(y, [-0.026, 0.020], [1.42, 1.24])) * 0.080, (1.76 - lon) * 0.080), y + 0.024)
        return np.maximum((y - line) * slope, burn)


def bake(uv, T, values, size, height):
    """per-vertex values drawn over a map of size x size (uv 0..1, v down);
    where the surface folds over itself, the highest part"""
    out, seen, top = np.zeros((size, size, values.shape[1])), np.zeros((size, size), bool), np.full((size, size), -1e9)
    P = uv * size - 0.5
    for t in T:
        p = P[t]
        if np.ptp(p[:, 0]) > size / 2:  # over the seam at the back of the head
            continue
        x0, y0 = np.maximum(np.floor(p.min(0)).astype(int), 0)
        x1, y1 = np.minimum(np.ceil(p.max(0)).astype(int), size - 1)
        if x1 < x0 or y1 < y0:
            continue
        d = (p[1, 0] - p[0, 0]) * (p[2, 1] - p[0, 1]) - (p[2, 0] - p[0, 0]) * (p[1, 1] - p[0, 1])
        if abs(d) < 1e-12:
            continue
        X, Y = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1))
        b = ((X - p[0, 0]) * (p[2, 1] - p[0, 1]) - (p[2, 0] - p[0, 0]) * (Y - p[0, 1])) / d
        c = ((p[1, 0] - p[0, 0]) * (Y - p[0, 1]) - (X - p[0, 0]) * (p[1, 1] - p[0, 1])) / d
        k = (b >= -1e-3) & (c >= -1e-3) & (b + c <= 1 + 1e-3)
        r = height[t[0]] + b * (height[t[1]] - height[t[0]]) + c * (height[t[2]] - height[t[0]])
        k &= r > top[Y, X]
        v = values[t]
        out[Y[k], X[k]] = v[0] + b[k][:, None] * (v[1] - v[0]) + c[k][:, None] * (v[2] - v[0])
        seen[Y[k], X[k]] = True
        top[Y[k], X[k]] = r[k]
    # what no triangle covers takes the value next to it
    while not seen.all():
        total, count = np.zeros_like(out), np.zeros((size, size))
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            s = np.roll(seen, (dy, dx), (0, 1))
            if dy:  # (the top and the bottom do not meet)
                s[0 if dy > 0 else -1] = False
            total += np.roll(out, (dy, dx), (0, 1)) * s[..., None]
            count += s
        k = ~seen & (count > 0)
        if not k.any():
            break
        out[k] = total[k] / count[k][:, None]
        seen |= k
    return out


def face_maps(face, head, Q, ear, size=256):
    """The two maps, side by side (RGBA): the window of the face (lips, the
    edge of the eyelids, creases, beard) and the whole head (scalp, ears).
    Distances to a border are kept as 0.5 at the border, 1 inside at `r`."""
    T = head.T[(ear[head.T] < 0.35).all(1)]
    N = normals(Q, head.T)
    nb = neighbours(len(Q), head.T)
    crease = ((smooth(Q, nb, 1, 1.0) - Q) * N).sum(1)
    crease -= smooth(crease[:, None], nb, 14, 1.0)[:, 0]
    crease = smooth(np.clip(crease / 0.0006, -1, 1)[:, None], nb, 1, 0.4)[:, 0]
    field = lambda d, r: np.clip(0.5 + 0.5 * d / r, 0, 1)
    uv, radius = face.uv(Q), np.linalg.norm(Q - [0, face.eye[1], face.zc], axis=1)
    f = bake(face.window(uv), T, np.concatenate([Q, crease[:, None]], 1), size, radius)
    p = f[..., :3].reshape(-1, 3)
    i = (np.arange(size) + 0.5) / size
    f[..., 3] *= np.outer(sstep(0.0, 0.10, np.minimum(i, 1 - i)), sstep(0.0, 0.10, np.minimum(i, 1 - i)))  # (none at the edges: it goes over into the head)
    lid = np.minimum(np.abs(np.linalg.norm(p - face.eye, axis=1) - face.eye_r), np.abs(np.linalg.norm(p - face.eye * [-1, 1, 1], axis=1) - face.eye_r))
    a = np.stack([field(face.lips(p), 0.004), np.clip(1 - lid / 0.004, 0, 1), field(f[..., 3].ravel(), 1.0), field(face.beard(p), 0.012)], 1)
    g = bake(np.stack([uv[:, 0], 1 - uv[:, 1]], 1), T, np.concatenate([Q, ear[:, None]], 1), size, radius)
    p = g[..., :3].reshape(-1, 3)
    b = np.stack([field(face.scalp(p), 0.024), np.clip(g[..., 3].ravel(), 0, 1), field(face.beard(p), 0.012), np.ones(size * size)], 1)
    return np.concatenate([a.reshape(size, size, 4), b.reshape(size, size, 4)], 1)


# ---------------------------------------------------------------------------
# Putting it all together
# ---------------------------------------------------------------------------
BODY = ('european', 'african', 'asian', 'strong', 'slight', 'heavy', 'lean', 'older', 'vshape')
PLAYER = ('head', 'eyes', 'mouth', 'arms', 'hands', 'legs', 'socks', 'boots', 'shirt', 'shorts')
SUIT = ('top', 'trousers')
# triangles at each level of detail
BUDGET = {
    'head': (5200, 1300, 330), 'eyes': (180, 60, 20), 'mouth': (420, 0, 0), 'arms': (700, 240, 84), 'hands': (2600, 760, 150),
    'legs': (760, 280, 96), 'socks': (480, 190, 80), 'boots': (1200, 420, 110), 'shirt': (2700, 900, 250), 'shorts': (900, 320, 110),
    'top': (3000, 1040, 310), 'trousers': (1200, 420, 150),
}


def expressions(h):
    """what a face does: moved while the game runs"""
    one = lambda n: sum(h.target('expression/units/%s/%s' % (r, n)) for r in ('african', 'asian', 'caucasian')) / 3
    both = lambda n: one(n % 'left') + one(n % 'right')
    return {'mouthOpen': one('mouth-open'), 'smile': one('mouth-corner-puller'), 'teeth': one('mouth-parling'), 'sad': one('mouth-depression'),
            'blink': both('eye-%s-closure'), 'browsUp': both('eyebrows-%s-up'), 'browsDown': both('eyebrows-%s-down')}


def keep(part, k):
    """the triangles k of a part"""
    return Part(part.rows, part.T[k]).compact()


def grown(part, seen, rings):
    I, M = neighbours(len(part.rows), part.T)
    for _ in range(rings):
        seen = seen | ((seen[I] & (M > 0)).any(1))
    return seen


def skin(kit, name, part, slot):
    p = part
    return Piece(name, p.T, p.at, p.at(kit.f.W), slot)


def legs_piece(kit, O):
    """the legs; under the socks they are a little thinner, so that the bent
    knee does not come through them"""
    p, f = kit.parts['legs'], kit.f
    t = f.along(p.at(O), 'shin', 'shin')
    W, k, under = p.at(f.W), sstep(-0.06, 0.03, t)[:, None], 0.007 * sstep(0.086, 0.118, t)[:, None]
    return Piece('legs', p.T, lambda V: p.at(V) - normals(p.at(V), p.T) * under, W + (p.at(kit.W) - W) * k, LEG)


def head_pieces(kit, face, O):
    """the head, the eyes, and the inside of the mouth with the teeth"""
    h, p = kit.f.h, kit.parts['head']
    Q = p.at(O)
    ear = np.clip(sum(np.linalg.norm(h.target('ears/%s-ear-wing-incr' % s), axis=1) for s in 'lr') / 0.0132 * 3, 0, 1)
    inside = (np.abs(Q[:, 0]) < 0.034) & (np.abs(Q[:, 1] - face.mouth_y) < 0.034) & (Q[:, 2] > 0.055)
    seen = grown(p, occlusion(Q, normals(Q, p.T), Q, p.T, 0.0012) > 0.03, 2)
    out = seen[p.T].any(1)
    bag = keep(p, ~out & inside[p.T].all(1))
    p = keep(p, out)
    # the skull, a rougher mesh than the face: finer, for its outline
    Q = p.at(O)
    t = Q[p.T]
    long_ = np.linalg.norm(t - np.roll(t, 1, 1), axis=2).max(1)
    p = p.finer((long_ > 0.0105) & (t[:, :, 1].min(1) > 1.585) & (p.at(ear)[p.T].max(1) < 0.05)).compact()
    # the back of the head: the map ends and begins again there
    Q, T = p.at(O), p.T.copy()
    line = np.flatnonzero((np.abs(Q[:, 0]) < 1e-6) & (Q[:, 2] < face.axis(Q)))
    new = np.arange(len(p.rows))
    new[line] = len(p.rows) + np.arange(len(line))
    right = Q[T][:, :, 0].mean(1) < 0
    T[right] = new[T[right]]
    source = np.concatenate([np.arange(len(p.rows)), line])
    head = Piece('head', T, lambda V: p.at(V)[source], p.at(kit.f.W)[source], FACE)
    head.weld = source
    head.uv = face.uv(Q)[source]
    head.uv[len(p.rows):, 0] = 0.0
    head.uv[line, 0] = 1.0
    head.color[:, 3] = p.at(ear)[source]
    # the eyes: the front of the eyeballs; uv in radii from the middle of the pupil
    e = Part.of(h.faces('helper-l-eye', 'helper-r-eye'))
    q = e.at(O) - face.eye * np.where(e.at(O)[:, :1] > 0, 1, [-1, 1, 1])
    e = keep(e, (q[e.T][:, :, 2] > -0.001).all(1))
    eyes = skin(kit, 'eyes', e, EYE)
    q = e.at(O) - face.eye * np.where(e.at(O)[:, :1] > 0, 1, [-1, 1, 1])
    eyes.uv = q[:, :2] / face.eye_r
    # the mouth
    teeth = Part.of(h.faces('helper-upper-teeth', 'helper-lower-teeth'))
    a, b = len(bag.rows), len(teeth.rows)
    mouth = Piece('mouth', np.concatenate([bag.T, teeth.T + a]), lambda V: np.concatenate([bag.at(V), teeth.at(V)]), np.tile(np.eye(len(BONES))[BI['head']], (a + b, 1)), FACE)
    mouth.uv[:] = [2.0, 0.0]
    mouth.uv[a:, 1] = 1.0  # (1: teeth)
    return head, eyes, mouth


def limb_coordinates(f, Q, a, b=None):
    """across a limb (m, outwards), along it (0..1) and in front of its axis (m)"""
    s = np.where(Q[:, 0] >= 0, 1.0, -1.0)
    q = Q * np.stack([s, np.ones(len(Q)), np.ones(len(Q))], 1) - f.P[a]
    return s, q @ f.R[a][:, 0], -(q @ f.R[a][:, 1]) / f.len[a], q @ f.R[a][:, 2]


def assemble(human):
    base = human.man()
    fit = Fit(human, base)
    O = fit(base)
    kit, face = Kit(fit, O), Face(human, O)
    pieces = {p.name: p for p in head_pieces(kit, face, O)}
    for name, slot in (('arms', FOREARM), ('hands', SKIN)):
        pieces[name] = skin(kit, name, kit.parts[name], slot)
    pieces['legs'] = legs_piece(kit, O)
    for name, slot in (('socks', SOCKS), ('shirt', SHIRT), ('shorts', SHORTS), ('top', SHIRT), ('trousers', SHORTS)):
        pieces[name] = cloth_piece(kit, name, slot, O)
    B, T, uv, stud = Boots(fit, kit.parts['feet'], O).both()
    W = np.zeros((len(B), len(BONES)))
    up = 0.35 * sstep(0.080, 0.105, B[:, 1])
    for i, s in enumerate('LR'):
        k = (B[:, 0] > 0) == (i == 0)
        W[k, BI['foot' + s]], W[k, BI['shin' + s]] = 1 - up[k], up[k]
    pieces['boots'] = Piece('boots', T, lambda V: B, W, BOOTS)
    pieces['boots'].uv, pieces['boots'].color[:, 1] = uv, stud
    key = np.round(B * 1e5).astype(int)
    pieces['boots'].weld = first_same(key)

    # --- what the materials need
    for name in ('shirt', 'top', 'shorts', 'trousers', 'socks'):
        p = pieces[name]
        P = p.points(O)[:p.cloth]
        trim = 1 - np.clip(edge_distance(p, P) / 0.30, 0, 1)  # (far enough in for the wide triangles of the farther levels)
        if name in ('shirt', 'top'):
            p.uv[:p.cloth], p.aux[:p.cloth] = shirt_coordinates(kit, p, O)
            p.color[:p.cloth, 2] = np.clip(0.5 + kit.armhole(P) / 0.16, 0, 1)
        else:
            s, x, t, z = limb_coordinates(fit, P, 'shin' if name == 'socks' else 'thigh')
            p.uv[:p.cloth], p.aux[:p.cloth] = np.stack([s * (0.5 + 2 * x), t], 1), z
        p.color[:p.cloth, 1] = trim
        p.uv, p.aux, p.color = p.uv[p.source], p.aux[p.source], p.color[p.source]
        n = p.cloth
        for l, kind in p.edges:  # the insides of the hems and the rib of the collar
            m = len(l)
            if kind == 'collar':
                p.color[n:n + 4 * m, 3] = 1.0
                p.uv[n + m:n + 4 * m, 1] = 1.0 + np.repeat([0.018, 0.018, 0.0], m)
                n += 4 * m
            else:
                n += 2 * m
    hands = pieces['hands']
    Q = hands.points(O)
    s = np.where(Q[:, 0] >= 0, 1.0, -1.0)
    N = normals(Q, hands.T)
    palm = N[:, 0] * s * fit.R['fore'][0, 0] + N[:, 1] * fit.R['fore'][1, 0] + N[:, 2] * fit.R['fore'][2, 0]
    hands.color[:, 2] = np.clip(0.5 - 0.9 * smooth(palm[:, None], neighbours(len(Q), hands.T), 3)[:, 0], 0, 1)  # his palms face his thighs

    # --- how open each point is to the light
    jobs = []
    for outfit, groups in ((PLAYER, (('head', 'eyes', 'mouth'), ('arms', 'hands', 'legs', 'socks', 'boots', 'shorts'), ('shirt',))),
                           (SUIT + ('head', 'hands', 'boots'), (SUIT,))):
        V, TT, n = [], [], 0
        for name in outfit:
            q = pieces[name].points(O)
            V.append(q)
            TT.append(pieces[name].T + n)
            n += len(q)
        V, TT = np.concatenate(V), np.concatenate(TT)
        for group in groups:
            q = np.concatenate([pieces[name].points(O) for name in group])
            N = np.concatenate([welded_normals(pieces[name], pieces[name].points(O)) for name in group])
            near = V[TT][:, :, 1].max(1) > 1.42 if group[0] == 'head' else np.ones(len(TT), bool)
            jobs.append((group, (q, N, V, TT[near], 0.0016 if group[0] == 'head' else 0.004)))
    for (group, _), a in zip(jobs, forked(lambda j: occlusion(*j[1]), jobs)):
        for name in group:
            p = pieces[name]
            n = len(p.W)
            p.color[:, 0] = smooth(a[:n, None], neighbours(n, p.T), 1)[:, 0]
            a = a[n:]
    pieces['mouth'].color[:, 0] = np.maximum(pieces['mouth'].color[:, 0], 0.10)
    pieces['socks'].color[:, 0] = np.maximum(pieces['socks'].color[:, 0], 0.55)  # (only their edge has an inside)
    return fit, kit, face, O, pieces


def forked(f, items):
    """[f(x) for x in items], on all the processors"""
    global work
    work = f
    with multiprocessing.get_context('fork').Pool() as pool:
        return pool.map(run_work, items, chunksize=1)


def run_work(x):
    return work(x)


def first_same(key):
    """the first row equal to each row"""
    _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
    return first[inv.ravel()]


def welded_normals(p, P):
    N = np.zeros_like(P)
    n = np.cross(P[p.T[:, 1]] - P[p.T[:, 0]], P[p.T[:, 2]] - P[p.T[:, 0]])
    for k in range(3):
        np.add.at(N, p.weld[p.T[:, k]], n)
    N = N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-12)
    return N[p.weld]


def levels_of_detail(p, P, N):
    """index lists over the same points, each a part of the one before"""
    from meshoptimizer import simplifier
    u, f, n_ = ctypes.POINTER(ctypes.c_uint), ctypes.POINTER(ctypes.c_float), ctypes.c_size_t
    run = simplifier.lib.meshopt_simplifyWithAttributes  # (the package leaves its types out)
    run.argtypes = [u, u, n_, f, n_, n_, f, n_, f, n_, ctypes.POINTER(ctypes.c_ubyte), n_, ctypes.c_float, ctypes.c_uint, f]
    run.restype = n_
    joint = np.stack([p.W[:, BI[a + 'L']] + p.W[:, BI[a + 'R']] for a in ('up', 'fore', 'hand', 'thigh', 'shin', 'foot', 'elHalf', 'knHalf', 'shHalf', 'fingers1', 'index1', 'thumb1', 'lap', 'seat')], 1)
    A = np.concatenate([N * 0.35, p.uv * (0.6 if p.name in ('head', 'shirt', 'top') else 0.0), p.color[:, 1:4] * 0.15, joint * 0.25], 1).astype(np.float32)
    out, T = [], p.T
    for level, budget in enumerate(BUDGET[p.name]):
        if budget == 0:
            out.append(np.zeros((0, 3), int))
            continue
        if level == 2 and hasattr(p, 'cloth'):  # from afar nobody looks into the sleeves
            T = T[(T < p.cloth).all(1)]
        if budget < len(T):
            lock = np.zeros(len(P), np.uint8)
            if level < 2 and p.name in ('arms', 'hands'):  # (they meet at the wrist)
                for l in boundary_loops(p.T):
                    lock[l] = 1
            idx = np.ascontiguousarray(T.astype(np.uint32).ravel())
            dst = np.zeros_like(idx)
            n = simplifier.simplify_with_attributes(dst, idx, P.astype(np.float32), A, np.ones(A.shape[1], np.float32), vertex_lock=lock, target_index_count=budget * 3, target_error=1.0)
            T = dst[:n].reshape(-1, 3).astype(int)
        out.append(T)
    return out


# ---------------------------------------------------------------------------
# The files
# ---------------------------------------------------------------------------
def bone_table(fit, O):
    """for each bone, in the bind pose: where it turns, the frame of the
    game's bone (the limbs hanging along -Y), and the axis a finger curls about"""
    h, mir = fit.h, np.diag([-1.0, 1, 1])
    at = lambda b, e='head': O[h.markers[h.bones[b][e]]].mean(0)
    P, R, A = {}, {}, {}
    for b, k in (('pelvis', 'pelvis'), ('spine', 'spine'), ('head', 'head')):
        P[b], R[b] = fit.P[k], np.eye(3)
    knuckles = unit(at('finger5-1.L') - at('finger2-1.L'))
    finger = unit(at('finger3-1.L', 'tail') - at('finger3-1.L'))
    palm = -fit.R['fore'][:, 0]  # his palm faces his thigh
    axis = unit(knuckles - (knuckles @ finger) * finger)
    axis = axis if np.cross(axis, finger) @ palm > 0 else -axis
    a, b, c = at('finger1-1.L'), at('finger1-2.L'), at('finger1-3.L', 'tail')
    across = unit(np.cross(c - b, unit(np.mean([at('finger2-1.L'), at('finger3-1.L')], 0) - b)))  # the thumb closes over the palm
    for s, M in (('L', np.eye(3)), ('R', mir)):
        put = lambda b, p, r: (P.__setitem__(b + s, M @ p), R.__setitem__(b + s, M @ r @ M))
        put('up', fit.P['up'], fit.R['up'])
        put('fore', fit.P['fore'], fit.R['fore'])
        put('hand', fit.P['wrist'], fit.R['fore'])
        put('thigh', fit.P['thigh'], fit.R['thigh'])
        put('shin', fit.P['shin'], fit.R['shin'])
        put('foot', fit.P['foot'], fit.R['foot'])
        put('shHalf', fit.P['up'], fit.R['up'])
        put('elHalf', fit.P['fore'], fit.R['fore'])
        put('knHalf', fit.P['shin'], fit.R['shin'])
        for edge in ('lap', 'seat'):
            put(edge, fit.P['thigh'], np.eye(3))
        put('thumb1', a, fit.R['fore'])
        put('thumb2', b, fit.R['fore'])
        for k in '12':
            put('index' + k, at('finger2-%s.L' % k), fit.R['fore'])
            put('fingers' + k, np.mean([at('finger%d-%s.L' % (f, k)) for f in (3, 4, 5)], 0), fit.R['fore'])
            sign = 1.0 if s == 'L' else -1.0  # (a mirrored turn: the axis mirrored, the angle the other way)
            for g, x in (('thumb', across), ('index', axis), ('fingers', axis)):
                A[g + k + s] = sign * (M @ x)
    return [(b, P[b], R[b], A.get(b, np.zeros(3))) for b in BONES]


def pack(*arrays):
    return b''.join(np.asarray(a).tobytes() for a in arrays)


def planar(a, dtype):
    return np.asarray(a).astype(dtype).T.tobytes()


# ---------------------------------------------------------------------------
# The body on the grass
# ---------------------------------------------------------------------------
PARENT = dict(spine='pelvis', head='spine', up='spine', fore='up', hand='fore', thigh='pelvis', shin='thigh', foot='shin')
LAP, SEAT = 0.11, 0.08  # from the hips to where a shirt folds over the thigh and over the seat (m)
OUTFITS = [('arms', 'hands', 'legs', 'socks', 'boots', 'shirt', 'shorts'), ('hands', 'legs', 'socks', 'boots', 'top', 'shorts'),
           ('hands', 'boots', 'top', 'trousers')]  # (and the head)


def posed(table, local, curl):
    """the bones of the mesh as the game moves them (render/PlayerModel.cpp:
    meshBones): rotation and shift of each. `local`: the rotation of a bone of
    the skeleton from the one it hangs from; `curl`: of the fingers"""
    J = dict(KJ, hand=KJ['wrist'])
    G, C, M = {}, {}, {}
    for s, m in (('L', 1), ('R', -1)):
        side = lambda b: b if b in ('pelvis', 'spine', 'head') else b + s
        for b in ('pelvis', 'spine', 'head', 'up', 'fore', 'hand', 'thigh', 'shin', 'foot'):
            n, R = side(b), local.get(side(b), np.eye(3))
            if b == 'pelvis':
                G[n], C[n] = R, J[b]
                continue
            a = PARENT[b]
            G[n] = G[side(a)] @ R
            C[n] = C[side(a)] + G[side(a)] @ ((J[b] - J[a]) * [m, 1, 1])
    pivot = {n: P for n, P, R, A in table}
    for n, P, R, A in table:
        if n in G:
            M[n] = (G[n] @ R.T, C[n] - G[n] @ R.T @ P)
    for s in 'LR':
        for h, a, b in (('shHalf', 'spine', 'up' + s), ('elHalf', 'up' + s, 'fore' + s), ('knHalf', 'thigh' + s, 'shin' + s)):
            D = M[a][0].T @ M[b][0]
            t, part, lift = np.arccos(np.clip((np.trace(D) - 1) / 2, -1, 1)), 0.5, 0.0
            if h == 'shHalf':  # (the shoulder comes up as the arm is raised over it)
                u = sstep(50, 160, np.degrees(np.arccos(np.clip((G['spine'].T @ G[b])[1, 1], -1, 1))))
                part, lift = 0.5 - 0.38 * u, 0.12 * u
            H = M[a][0] @ rotv((D[2, 1] - D[1, 2], D[0, 2] - D[2, 0], D[1, 0] - D[0, 1]), t * part) if t > 1e-5 else M[a][0]
            M[h + s] = (H, M[b][0] @ pivot[h + s] + M[b][1] + G['spine'] @ [0, lift, 0] - H @ pivot[h + s])
    # the lower edge of the shirt (hemMesh)
    leg = {s: G['pelvis'].T @ G['thigh' + s] @ [0, -1.0, 0] for s in 'LR'}
    ride = 0.045 * sstep(0, 0.8, min(np.arctan2(d[2], -d[1]) for d in leg.values()))
    for s, d in leg.items():
        th = np.arctan2(d[2], -d[1])
        for b, a, reach, sign in (('lap', max(0.0, th), LAP, 1.0), ('seat', max(0.0, -th), SEAT, -1.0)):
            r = np.sqrt(max(0.0, 1 - d[0] ** 2))
            H = M['pelvis'][0] @ align(np.array([0, -1.0, 0]), np.array([d[0], -np.cos(a) * r, sign * np.sin(a) * r]))
            slid = np.array([0, (ride if b == 'seat' else 0.0) - 2 * reach * np.tan(min(a, 1.0) / 2), -sign * 0.008 * sstep(0, 0.5, a)])
            M[b + s] = (H, M['pelvis'][0] @ pivot[b + s] + M['pelvis'][1] + H @ (slid - pivot[b + s]))
    for n, P, R, A in table:
        if n[:-2] in GROUPS:
            up, t = M['hand' + n[-1] if n[-2] == '1' else n[:-2] + '1' + n[-1]]
            r = up @ rotv(A, curl.get(n[:-1], 0.0))
            M[n] = (r, up @ P + t - r @ P)
    return M


# How far the physics of a fall turns each joint (render/Ragdoll.cpp:
# buildBody; rotation vectors, of the left side).
FALLS = dict(spine=((-0.45, -0.55, -0.45), (1.0, 0.55, 0.45)), head=((-0.75, -1.1, -0.5), (0.75, 1.1, 0.5)), up=((-2.6, -1.3, -0.45), (0.9, 1.3, 2.3)),
             fore=((-2.6, -0.6, -0.12), (0.0, 0.6, 0.12)), thigh=((-2.0, -0.6, -0.35), (0.45, 0.6, 1.0)),
             shin=((0.0, -0.35, -0.1), (2.5, 0.35, 0.1)), foot=((-0.75, -0.3, -0.4), (0.95, 0.3, 0.4)))


def touching(table, parts, P, B, w, shifts, poses=18000, ways=300, near=0.001):
    """the points that can touch the ground: enough of them that in every
    direction of every one of many poses of many bodies one is no further than
    `near` (m) from the outermost point of the body. A third of the poses such
    as the animations have, the rest as a fall can leave them. `parts`: name
    -> (first, count, studs); `shifts`: how the build of the body moves the
    points"""
    rng = np.random.default_rng(27)
    i = np.arange(ways) + 0.5
    y, a = 1 - 2 * i / ways, np.pi * (3 - np.sqrt(5)) * i
    around = np.stack([np.sqrt(1 - y * y) * np.cos(a), y, np.sqrt(1 - y * y) * np.sin(a)], 1)
    X, Y, Z = np.eye(3)
    seen, last = np.zeros(len(P), bool), 0
    worn = [np.concatenate([np.arange(parts[n][0], parts[n][0] + parts[n][1])[~parts[n][2]] for n in ('head',) + o]) for o in OUTFITS]
    for k in range(poses):
        u, local = rng.uniform, {}
        D = around @ rotv(rng.normal(size=3), u(0, np.pi))  # (turned any way, for what lies between them)
        local['spine'] = rotv(X, u(-0.4, 0.9)) @ rotv(Y, u(-0.5, 0.5)) @ rotv(Z, u(-0.4, 0.4))
        local['head'] = rotv(X, u(-0.7, 0.7)) @ rotv(Y, u(-1, 1)) @ rotv(Z, u(-0.4, 0.4))
        for s, m in (('L', 1), ('R', -1)):
            local['up' + s] = rotv(Y, m * u(-0.6, 0.6)) @ rotv(X, -u(-0.8, 2.9)) @ rotv(Z, m * u(-0.2, 1.6))
            local['fore' + s] = rotv(X, -u(0, 2.4))
            local['hand' + s] = rotv(Z, m * u(-0.7, 1.4)) @ rotv(X, u(-0.3, 0.3))
            local['thigh' + s] = rotv(Y, m * u(-0.4, 0.4)) @ rotv(X, -u(-0.4, 1.9)) @ rotv(Z, m * u(-0.2, 0.8))
            local['shin' + s], local['foot' + s] = rotv(X, u(0, 2.3)), rotv(X, u(-0.5, 0.9))
        if k % 3:
            for b, (lo, hi) in FALLS.items():
                for s, m in ((('', 1),) if b in ('spine', 'head') else (('L', 1), ('R', -1))):
                    r = u(lo, hi) * [1, m, m]
                    local[b + s] = rotv(r, min(np.linalg.norm(r), 2.7))
            for s, m in (('L', 1), ('R', -1)):
                local['hand' + s] = rotv(Y, u(-1.45, 1.45)) @ local['hand' + s]
        c = u(0, 1)
        M = posed(table, local, dict(fingers1=1.4 * c, fingers2=1.6 * c, index1=1.3 * c, index2=1.6 * c, thumb1=0.5 * c, thumb2=0.7 * c))
        A, t = np.array([M[n][0] for n in BONES]), np.array([M[n][1] for n in BONES])
        V = P + sum(d * u(0, 0.8) * (u() < 0.5) for d in shifts)
        Q = sum(w[:, j, None] * (np.einsum('nij,nj->ni', A[B[:, j]], V) + t[B[:, j]]) for j in range(4))
        for v in worn:
            far = Q[v] @ D.T
            most, has = far.max(0), seen[v]
            short = np.flatnonzero(most - far[has].max(0) > near) if has.any() else np.arange(ways)
            for d in short:
                if not has.any() or most[d] - far[has, d].max() > near:  # (a point just added may serve several ways)
                    has[far[:, d].argmax()] = True
                    last = k
            seen[v[has]] = True
    print('points that touch the ground: %d (the last one needed in pose %d of %d)' % (seen.sum(), last, poses))
    # (what one side of the body needs the other needs too: the poses had not
    # laid it on every place of both)
    for n, (first, count, studs) in parts.items():
        at = P[first:first + count]
        for k in np.flatnonzero(seen[first:first + count]):
            off = np.linalg.norm(at - at[k] * [-1, 1, 1], axis=1)
            if off[off.argmin()] < near:
                seen[first + off.argmin()] = True
    print('with those of the other side: %d' % seen.sum())
    return np.flatnonzero(seen)


def write_figure(path, fit, face, O, pieces, morphs, extra):
    """`morphs`: how the human changes; `extra`: name -> {piece: how its
    points move}, for what is no change of the human"""
    text = lambda t, n: t.encode().ljust(n, b'\0')
    out = [struct.pack('<I', len(BONES))]
    for name, P, R, A in bone_table(fit, O):
        out.append(text(name, 12) + pack(P.astype('<f4'), R.astype('<f4'), A.astype('<f4')))
    out.append(pack(np.array([*face.eye, face.eye_r, face.zc, *face.neck], '<f4')) + struct.pack('<I', len(face.raw)) + pack(face.raw.astype('<f4'), face.lat.astype('<f4')))
    # the points each level uses, the lighter ones first
    names, order, first, n, lods = list(pieces), {}, {}, 0, {}
    for name, p in pieces.items():
        P = p.points(O)
        L = levels_of_detail(p, P, welded_normals(p, P))
        o = []
        for T in reversed(L):
            t = np.unique(T)
            o.append(t[~np.isin(t, np.concatenate(o))] if o else t)
        order[name], first[name] = np.concatenate(o), n
        n += len(order[name])
        new = np.full(len(P), -1)
        new[order[name]] = first[name] + np.arange(len(order[name]))
        lods[name] = [new[T] for T in L]
        print('%-9s %5d points, triangles %s' % (name, len(order[name]), [len(t) for t in L]))
    assert n < 65536
    index, k = [], 0
    out.append(struct.pack('<I', len(names)))
    for name in names:
        out.append(text(name, 12) + struct.pack('<II', first[name], len(order[name])))
        for T in lods[name]:
            out.append(struct.pack('<II', k, 3 * len(T)))
            index.append(T.ravel())
            k += 3 * len(T)
    rows = lambda f: np.concatenate([f(pieces[name])[order[name]] for name in names])
    P, N = rows(lambda p: p.points(O)), rows(lambda p: welded_normals(p, p.points(O)))
    lo, hi = P.min(0), P.max(0)
    W = rows(lambda p: p.W)
    B = np.argsort(-W, axis=1, kind='stable')[:, :4]
    w = np.take_along_axis(W, B, 1)
    w = np.round(w / w.sum(1, keepdims=True) * 255)
    w[:, 0] += 255 - w.sum(1)
    weld = np.concatenate([first[name] + first_same(pieces[name].weld[order[name]][:, None]) for name in names])
    out.append(struct.pack('<I', n) + pack(lo.astype('<f4'), hi.astype('<f4')))
    out.append(planar(np.round((P - lo) / (hi - lo) * 65535), '<u2') + planar(np.round(N * 32767), '<i2'))
    out.append(planar(np.round(np.clip(rows(lambda p: p.uv) / 2.5, -1, 1) * 32767), '<i2') + planar(np.round(np.clip(rows(lambda p: p.aux) * 2, -1, 1) * 32767), '<i2'))
    out.append(planar(rows(lambda p: p.slot), 'u1') + planar(np.round(np.clip(rows(lambda p: p.color), 0, 1) * 255), 'u1'))
    out.append(planar(B, 'u1') + planar(w, 'u1') + planar(weld, '<u2'))
    out.append(struct.pack('<I', k) + pack(np.concatenate(index).astype('<u2')))
    build = [rows(lambda p, V=fit(fit.h.man() + morphs[m]): p.points(V)) - P for m in ('strong', 'slight', 'heavy', 'lean', 'african', 'asian')]
    parts = {name: (first[name], len(order[name]), pieces[name].color[order[name], 1] > (0.5 if name == 'boots' else 2)) for name in names}
    touch = touching(bone_table(fit, O), parts, P, B, w / 255, build)
    print('%d of them can touch the ground' % len(touch))
    out.append(struct.pack('<I', len(touch)) + pack(touch.astype('<u2')))
    # --- the variations
    base = {name: pieces[name].points(O)[order[name]] for name in names}
    B0 = fit.h.man()

    def variation(m):
        V, parts = O if m in extra else fit(B0 + morphs[m]), []
        for i, name in enumerate(names):
            p = pieces[name]
            if m in extra:
                if name not in extra[m]:
                    continue
                d = extra[m][name][order[name]]
            elif hasattr(p, 'cloth') and np.abs(p.part.at(V) - p.part.at(O)).max() < 1e-5:
                continue
            else:
                d = p.points(V)[order[name]] - base[name]
            top = np.abs(d).max()
            if top < 2e-4:
                continue
            q = np.round(d / top * 127)
            k = np.flatnonzero(np.abs(q).max(1) > 0)
            parts.append(struct.pack('<IfI', i, top / 127, len(k)) + pack(np.diff(k, prepend=0).astype('<u2')) + planar(q[k], 'i1'))
        return text(m, 20) + struct.pack('<I', len(parts)) + b''.join(parts)
    out.append(struct.pack('<I', len(morphs) + len(extra)))
    out += forked(variation, list(morphs) + list(extra))
    raw = b''.join(out)
    z = zlib.compressobj(9, zlib.DEFLATED, -15)
    data = z.compress(raw) + z.flush()
    with open(path, 'wb') as f:
        f.write(b'RSF27FIG' + struct.pack('<II', 1, len(raw)) + data)
    print('%s: %d points, %d variations, %d bytes (%d unpacked)' % (path, n, len(morphs) + len(extra), len(data) + 16, len(raw)))


def glove(human, fit, kit, O):
    """how the hand grows into a goalkeeper's glove"""
    p = kit.parts['hands']
    Q, nb = p.at(O), kit.nb(p)
    N = smooth(normals(Q, p.T), nb, 6)
    t = fit.along(Q, 'fore', 'fore')
    return fair(Q + N * (0.0055 * sstep(0.93, 0.955, t))[:, None], nb, 6) - Q


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    data, out = sys.argv[1:]
    human = Human(data)
    fit, kit, face, O, pieces = assemble(human)
    morphs = {**variations(human, human.man()), **expressions(human)}
    os.makedirs(out, exist_ok=True)
    write_figure(os.path.join(out, 'figure.bin'), fit, face, O, pieces, morphs, {'glove': {'hands': glove(human, fit, kit, O)}})
    from PIL import Image
    head = pieces['head']
    ear = np.where(np.isin(np.arange(len(head.W)), np.unique(head.T)), head.color[:, 3], 1.0)
    maps = face_maps(face, Part([{i: 1.0} for i in range(len(head.W))], head.T), head.points(O), ear)
    Image.fromarray(np.round(maps * 255).astype(np.uint8), 'RGBA').save(os.path.join(out, 'face_maps.png'), optimize=True)


if __name__ == '__main__':
    main()
