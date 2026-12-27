#!/usr/bin/env python3
"""Builds the captured movement of the game (assets/models/motion.bin): how
real people carry the pelvis, the trunk and the arms walking and running.

Two motion capture archives are read, both under the Creative Commons
Attribution 4.0 licence (credits: assets/models/motion-CC-BY.txt):

  * Carter, Chen, Cazzola, Trewartha, Preatoni (2024), University of Bath:
    fifty runners on a treadmill, markers on the whole body, walking at 3 and
    5 km/h and running at four speeds (https://doi.org/10.15125/BATH-01341).
    The men of it are used.
  * Mason, Starke, Komura (2022), the 100STYLE dataset: the dejected walk
    (https://doi.org/10.5281/zenodo.8127870).

    python3 -I tools/motion/build_motion.py fetch <folder>
    python3 -I tools/motion/build_motion.py build <folder> assets/models
    python3 -I tools/motion/build_motion.py show assets/models/motion.bin

`fetch` gets only what is needed, by ranges of the archives (the first seconds
of each trial, about 0.9 GB in all; needs curl), and leaves it in <folder>;
`build` reads that. Both need numpy. The game only reads motion.bin; nothing
of the original files goes with it.

What `build` does:
  1. finds pelvis, trunk, shoulders, elbows, wrists, hips, knees and ankles
     from the markers, and from them the angles of the game's figure
     (render/PlayerModel.cpp: Angles), against how each person stands;
  2. cuts the trial into strides (left foot down at 0), takes the mean of
     those nearest to the middle one, and of that and its mirror image: a
     stride with the same swing on both sides;
  3. keeps the mean and the first four harmonics of each angle (within 0.011
     rad of the strides themselves), for walking at 1.1 and running at 3.2
     m/s, and how they go with the speed (the same for everybody; within
     0.01 to 0.05 rad of the trials at the other speeds).
"""
import csv
import io
import os
import re
import struct
import subprocess
import sys
import zlib

import numpy as np

BATH = 'https://researchdata.bath.ac.uk/1341/'
STYLE = 'https://zenodo.org/api/records/8127870/files/100STYLE.zip/content'
# The trials used of each person, and how much of the (compressed) file holds
# enough strides of it.
TRIALS = dict(Static=2.2e6, walk_slow=5.5e6, walk_fast=5.5e6, flatrun_slow=5e6, flatrun_norm=5e6, flatrun_fast=5e6, flatrun_fixed=5e6)
DEJECTED = 'Depressed_FW.bvh'
HEAD_UP = 0.313  # rad: how far the head of that skeleton is tipped ahead of the trunk in the normal walk of the same person (Neutral_FW.bvh)

SAMPLES = 32    # of a stride, while it is worked on
HARMONICS = 4
WALK, RUN = 1.1, 3.2  # m/s: the speeds the strides are kept at

# What is kept of a stride (render/Motion.hpp reads them in this order): the
# angles of the figure (rad) and how far the pelvis goes off its even way (m,
# of a person of 1.80 m), with the harmonics each may have: one that is the
# same for both sides goes twice through a stride, one that goes from side to
# side has only odd ones; the right arm does what the left one did half a
# stride before.
BOTH, SIDES, ARM = (0, 2, 4), (1, 3), (0, 1, 2, 3, 4)
CHANNELS = [('pelvis.x', BOTH), ('pelvis.y', SIDES), ('pelvis.z', SIDES), ('spine.x', BOTH), ('spine.y', SIDES), ('spine.z', SIDES),
            ('shoulder.x', ARM), ('shoulder.y', ARM), ('shoulder.z', ARM), ('elbow', ARM),
            ('off.x', SIDES), ('off.y', BOTH)]
HEAD = [('head.x', BOTH), ('head.y', SIDES), ('head.z', SIDES)]  # (of the dejected walk; the runners had no markers on the head)


# ---------------------------------------------------------------------------
# Getting the files
# ---------------------------------------------------------------------------
def curl(*args):
    p = subprocess.run(['curl', '-sSL', '-m', '170', '--retry', '3', *args], capture_output=True)
    if p.returncode:
        raise RuntimeError(p.stderr.decode()[:300])
    return p.stdout


def span(url, a, b):
    """bytes a..b of a remote file"""
    for _ in range(3):
        d = curl('-r', f'{a}-{b}', url)
        if len(d) == b - a + 1:
            return d
    raise RuntimeError(f'{url}: got {len(d)} bytes of {b - a + 1}')


def members(url):
    """the index of a remote ZIP"""
    size = int(re.findall(r'(?im)^content-length:\s*(\d+)', curl('-I', url).decode())[-1])
    base = max(0, size - 70000)
    tail = span(url, base, size - 1)
    k = tail.rfind(b'PK\x05\x06')
    length, at = struct.unpack('<II', tail[k + 12:k + 20])
    d = tail[at - base:at - base + length] if at >= base else span(url, at, at + length - 1)
    out, p = [], 0
    while d[p:p + 4] == b'PK\x01\x02':
        method, = struct.unpack('<H', d[p + 10:p + 12])
        packed, _, n, x, c = struct.unpack('<IIHHH', d[p + 20:p + 34])
        offset, = struct.unpack('<I', d[p + 42:p + 46])
        out.append(dict(name=d[p + 46:p + 46 + n].decode('utf-8', 'replace'), method=method, packed=packed, at=offset))
        p += 46 + n + x + c
    return out


def member(url, e, most=None):
    """a member of a remote ZIP, or what its first `most` compressed bytes hold"""
    n, x = struct.unpack('<HH', span(url, e['at'], e['at'] + 29)[26:30])
    a = e['at'] + 30 + n + x
    d = span(url, a, a + min(int(most or e['packed']), e['packed']) - 1)
    return zlib.decompressobj(-15).decompress(d) if e['method'] == 8 else d


def read_c3d(b):
    """points (metres; x to the left, y up, z ahead) of a C3D file, also of one cut short"""
    points, analog = struct.unpack('<2H', b[2:6])
    scale, = struct.unpack('<f', b[12:16])
    start, = struct.unpack('<H', b[16:18])
    rate, = struct.unpack('<f', b[20:24])
    if b[1] != 0x50 or scale >= 0:
        raise RuntimeError('not a C3D file of numbers with a point')
    # the labels of the points
    p, group, labels = (b[0] - 1) * 512 + 4, {}, {}
    while True:
        n, g = struct.unpack('<bb', b[p:p + 2])
        if n == 0:
            break
        name, q = b[p + 2:p + 2 + abs(n)].decode('latin1').upper(), p + 2 + abs(n)
        off, = struct.unpack('<h', b[q:q + 2])
        if g < 0:
            group[-g] = name
        elif name.startswith('LABELS') and struct.unpack('<b', b[q + 2:q + 3])[0] == -1:
            wide, count = b[q + 4], b[q + 5]
            labels[(g, name)] = [b[q + 6 + i * wide:q + 6 + (i + 1) * wide].decode('latin1').strip() for i in range(count)]
        if off == 0:
            break
        p = q + off
    names = [x for (g, name), v in sorted(labels.items(), key=lambda i: i[0][1]) if group.get(g) == 'POINT' for x in v][:points]
    width, first = (points * 4 + analog) * 4, (start - 1) * 512
    frames = (len(b) - first) // width
    d = np.frombuffer(b[first:first + frames * width], '<f4').reshape(frames, -1)[:, :points * 4].reshape(frames, points, 4)
    at = d[:, :, [1, 2, 0]] / 1000.0
    at[d[:, :, 3] < 0] = np.nan
    return names, at, rate


def fetch(folder):
    os.makedirs(folder, exist_ok=True)
    page = curl(BATH).decode('utf-8', 'replace')
    links = {}
    for link in re.findall(r'href="([^"]+)"', page):
        name = link.split('/')[-1]
        if re.fullmatch(r'P\d+\.zip', name) or name == 'Participant_Info.csv':
            links[name] = link if link.startswith('http') else 'https://researchdata.bath.ac.uk' + link
    info = os.path.join(folder, 'Participant_Info.csv')
    if not os.path.exists(info):
        open(info, 'wb').write(curl(links['Participant_Info.csv']))
    for who in sorted(people(folder)):
        todo = [t for t in TRIALS if not os.path.exists(f'{folder}/{who}_{t}.npz')]
        if not todo:
            continue
        url = links[who + '.zip']
        index = members(url)
        for t in todo:
            e = [e for e in index if f'{who}_{t}_' in e['name'] and e['name'].endswith('.c3d')]
            if not e:
                print(who, t, 'is not there')
                continue
            names, at, rate = read_c3d(member(url, e[0], TRIALS[t]))
            np.savez_compressed(f'{folder}/{who}_{t}.npz', P=at[::2].astype(np.float32), rate=rate / 2, labels=np.array(names))
            print(who, t, at.shape, flush=True)
    if not os.path.exists(os.path.join(folder, DEJECTED)):
        index = members(STYLE)
        for name in (DEJECTED, 'Frame_Cuts.csv'):
            e = next(e for e in index if e['name'].endswith('/' + name))
            open(os.path.join(folder, name), 'wb').write(member(STYLE, e))


def people(folder):
    """the men of the archive: {code: height (m), own easy pace (km/h)}"""
    rows = csv.DictReader(io.open(os.path.join(folder, 'Participant_Info.csv'), encoding='utf-8-sig'))
    return {r['Participant_code']: (float(r['height (cm)']) / 100, float(r['Norm_Speed (km/h)'])) for r in rows if r['Sex'] == 'Male'}


# ---------------------------------------------------------------------------
# Markers and joints to angles
# ---------------------------------------------------------------------------
def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def dot(a, b):
    return (a * b).sum(-1, keepdims=True)


def yxz(R):
    """x, y, z of R = Ry(y) Rx(x) Rz(z): how the figure turns its joints"""
    return np.stack([-np.arcsin(np.clip(R[:, 1, 2], -1, 1)), np.arctan2(R[:, 0, 2], R[:, 2, 2]), np.arctan2(R[:, 1, 0], R[:, 1, 1])], 1)


def upright(left, up):
    """frame (columns left, up, ahead) with `up` kept and left made square to it"""
    y = unit(up)
    z = unit(np.cross(left, y))
    return np.stack([np.cross(y, z), y, z], -1)


def steady(p, rate, cut=12.0):
    """short gaps closed in a straight line, then a low pass that keeps the time"""
    p = p.copy()
    ok = np.isfinite(p[:, 0])
    if ok.mean() < 0.5:
        raise RuntimeError('a marker is missing')
    n = np.arange(len(p))
    s = 0.1325 * rate / cut
    r = int(4 * s + 1)
    k = np.exp(-0.5 * (np.arange(-r, r + 1) / s) ** 2)
    for i in range(3):
        p[~ok, i] = np.interp(n[~ok], n[ok], p[ok, i])
        p[:, i] = np.convolve(np.pad(p[:, i], r, mode='edge'), k / k.sum(), 'valid')
    return p


def arm(up, fore, front, side):
    """{flexion, twist, abduction} and bend of an arm from the directions of
    its two parts in the frame of the trunk (`front`: where the elbow opens
    to while it is too straight to say)"""
    bend = np.arccos(np.clip((up * fore).sum(1), -1, 1))
    k = np.clip((bend[:, None] - 0.15) / 0.25, 0, 1)
    z = unit(k * unit(fore - dot(fore, up) * up) + (1 - k) * unit(front - dot(front, up) * up))
    a = yxz(np.stack([np.cross(-up, z), -up, z], -1))
    return np.stack([-a[:, 0], side * np.unwrap(a[:, 1]), side * a[:, 2], bend], 1)


MARKERS = ['SJN', 'CV7', 'LSAJ', 'RSAJ', 'LHLE', 'RHLE', 'LRSP', 'LUSP', 'RRSP', 'RUSP', 'RASIS', 'LASIS', 'RPSIS', 'LPSIS', 'LCAL', 'RCAL', 'LHAL', 'RHAL']


def body(path, seconds=None):
    """pelvis, trunk and arms of a trial from its markers"""
    d = np.load(path)
    rate, names = float(d['rate']), [str(x) for x in d['labels']]
    n = int(seconds * rate) if seconds else len(d['P'])
    m = {k: steady(d['P'][:n, names.index(k)].astype(float), rate) for k in MARKERS}
    front, back = 0.5 * (m['LASIS'] + m['RASIS']), 0.5 * (m['LPSIS'] + m['RPSIS'])
    left = m['LASIS'] - m['RASIS'] + m['LPSIS'] - m['RPSIS']
    z = unit(front - back)
    x = unit(left - dot(left, z) * z)
    pelvis = np.stack([x, np.cross(z, x), z], -1)
    middle, neck = 0.55 * back + 0.45 * front, 0.5 * (m['SJN'] + m['CV7'])
    trunk = upright(m['LSAJ'] - m['RSAJ'], neck - middle)
    arms = []
    for s, side in (('L', 1.0), ('R', -1.0)):
        shoulder = m[s + 'SAJ'] - 0.045 * trunk[:, :, 1] - side * 0.012 * trunk[:, :, 0]
        wrist, elbow = 0.5 * (m[s + 'RSP'] + m[s + 'USP']), m[s + 'HLE']
        for _ in range(4):  # the joint lies inwards of the marker on its outer side, along its own axis
            up = unit(elbow - shoulder)
            axis = np.cross(up, unit(wrist - elbow))
            k = np.clip((np.linalg.norm(axis, axis=1, keepdims=True) - 0.2) / 0.3, 0, 1)
            axis = unit(axis)
            across = trunk[:, :, 0]
            elbow = m[s + 'HLE'] - side * 0.035 * unit(k * np.sign(dot(axis, across)) * axis + (1 - k) * across)
        arms.append((shoulder, elbow, wrist))
    feet = [(m[s + 'CAL'], m[s + 'HAL']) for s in 'LR']
    return dict(rate=rate, pelvis=pelvis, trunk=trunk, middle=middle, arms=arms, feet=feet)


def standing(path):
    """how far the pelvis and the trunk of somebody standing upright are tipped, as the markers have them"""
    b = body(path, 4.0)
    tips = []
    for R in (b['pelvis'], b['trunk']):
        u, _, v = np.linalg.svd(np.median(R, 0))
        tips.append(yxz((u @ v)[None])[0, 0])
    return np.array(tips)


def tipped(a):
    c, s = np.cos(a), np.sin(a)
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]])


def angles(b, rest):
    """the channels of a stride (and the right arm) over a trial"""
    pelvis, trunk = b['pelvis'] @ tipped(rest[0]).T, b['trunk'] @ tipped(rest[1]).T
    out = [yxz(pelvis), yxz(np.swapaxes(pelvis, 1, 2) @ trunk)]
    inwards = np.swapaxes(trunk, 1, 2)
    ahead = np.tile([0.0, 0.0, 1.0], (len(trunk), 1))
    for (shoulder, elbow, wrist), side in zip(b['arms'], (1.0, -1.0)):
        up, fore = (np.einsum('nij,nj->ni', inwards, unit(v)) for v in (elbow - shoulder, wrist - elbow))
        out.append(arm(up, fore, ahead, side))
    return np.concatenate(out + [b['middle'][:, :2]], 1)


# ---------------------------------------------------------------------------
# Strides
# ---------------------------------------------------------------------------
# The columns of angles(): pelvis, spine, left arm, right arm, off.x, off.y
MIRROR = [(0, 0, 1), (1, 1, -1), (2, 2, -1), (3, 3, 1), (4, 4, -1), (5, 5, -1)] + [(6 + i, 10 + i, 1) for i in range(4)] + \
         [(10 + i, 6 + i, 1) for i in range(4)] + [(14, 14, -1), (15, 15, 1)]


def landings(heel, toes, rate, speed):
    """frames where a foot comes down on the belt: low, and going back with it"""
    low = np.minimum(heel[:, 1] - np.quantile(heel[:, 1], 0.05), toes[:, 1] - np.quantile(toes[:, 1], 0.05))
    down = (np.gradient(0.5 * (heel[:, 2] + toes[:, 2])) * rate < -0.6 * speed) & (low < 0.035)
    out = []
    for k in np.flatnonzero(down[1:] & ~down[:-1]) + 1:
        if not out or k - out[-1] > 0.35 * rate:
            out.append(k)
    return np.array(out)


def strides(A, left, right):
    """each stride from one landing of the left foot to the next, and how long it took (frames)"""
    out, took = [], []
    usual = np.median(np.diff(left))
    for a, b in zip(left[:-1], left[1:]):
        if abs((b - a) / usual - 1) > 0.08 or ((right > a) & (right < b)).sum() != 1:
            continue
        t = a + (b - a) * np.arange(SAMPLES) / SAMPLES
        out.append(np.stack([np.interp(t, np.arange(len(A)), A[:, k]) for k in range(A.shape[1])], 1))
        took.append(b - a)
    return np.array(out), np.array(took)


def typical(S, mirror, angles_only):
    """the mean of the strides nearest to the middle one, and of that and its mirror image"""
    middle = np.median(S, 0)
    far = np.sqrt(((S[:, :, :angles_only] - middle[:, :angles_only]) ** 2).mean((1, 2)))
    m = S[far <= np.quantile(far, 0.8)].mean(0)
    later = np.roll(m, -SAMPLES // 2, axis=0)
    other = np.empty_like(m)
    for a, b, sign in mirror:
        other[:, a] = sign * later[:, b]
    return 0.5 * (m + other)


def coefficients(m, columns, channels):
    """mean, and cosine and sine of the harmonics each channel has (an angle is c0 + sum ck cos k + sk sin k)"""
    out = []
    F = np.fft.rfft(m, axis=0) / SAMPLES
    for column, (_, harmonics) in zip(columns, channels):
        for k in harmonics:
            out += [F[0, column].real] if k == 0 else [2 * F[k, column].real, -2 * F[k, column].imag]
    return np.array(out)


COLUMNS = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 14, 15]
SIZE = sum(1 if k == 0 else 2 for _, h in CHANNELS for k in h)


def runners(folder):
    """{(who, trial): speed, seconds a stride takes, coefficients}; the pelvis goes as far as that of somebody 1.80 m tall"""
    men = people(folder)
    rest = {}
    for who in men:
        try:
            rest[who] = standing(f'{folder}/{who}_Static.npz')
        except (OSError, RuntimeError, ValueError) as e:
            print(who, 'standing:', e)
    usual = np.median(list(rest.values()), 0)
    out = {}
    for who, (tall, own) in men.items():
        tips = np.where(np.abs(rest.get(who, usual) - usual) < 0.25, rest.get(who, usual), usual)
        for trial, kmh in dict(walk_slow=3, walk_fast=5, flatrun_slow=0.9 * own, flatrun_norm=own, flatrun_fast=1.1 * own, flatrun_fixed=12).items():
            try:
                b = body(f'{folder}/{who}_{trial}.npz')
            except (OSError, RuntimeError, ValueError) as e:
                print(who, trial + ':', e)
                continue
            speed = kmh / 3.6
            left, right = (landings(*f, b['rate'], speed) for f in b['feet'])
            S, took = strides(angles(b, tips), left, right) if len(left) > 3 else ([], [])
            if len(S) < 4:
                print(who, trial, 'has only', len(S), 'strides')
                continue
            m = typical(S, MIRROR, 14)
            m[:, 14:] = (m[:, 14:] - m[:, 14:].mean(0)) * 1.80 / tall
            out[(who, trial)] = (speed, took.mean() / b['rate'], coefficients(m, COLUMNS, CHANNELS))
    return out


def own_ways(trials, walking, at):
    """each person's stride at the speed `at` and how a stride goes with the speed, whoever makes it (per m/s)"""
    mine = {k: v for k, v in trials.items() if k[1].startswith('walk') == walking}
    who = sorted({k[0] for k in mine})
    top = bottom = 0.0
    for w in who:
        v = np.array([x[0] for k, x in mine.items() if k[0] == w])
        c = np.array([np.append(x[2], x[1]) for k, x in mine.items() if k[0] == w])
        top = top + (v - v.mean()) @ (c - c.mean(0))
        bottom += ((v - v.mean()) ** 2).sum()
    slope = top / bottom
    base = {w: np.mean([np.append(x[2], x[1]) - (x[0] - at) * slope for k, x in mine.items() if k[0] == w], 0) for w in who}
    return base, slope


# ---------------------------------------------------------------------------
# The dejected walk
# ---------------------------------------------------------------------------
def read_bvh(path):
    """world rotations (columns) and places (metres) of the joints of a BVH file"""
    names, parent, offset, channels, stack, now, end = [], [], [], [], [], -1, False
    with open(path) as f:
        for line in f:
            w = line.split()
            if not w:
                continue
            if w[0] in ('ROOT', 'JOINT'):
                names.append(w[1])
                parent.append(now)
                offset.append(np.zeros(3))
                channels.append([])
                stack.append(now)
                now = len(names) - 1
            elif w[0] == 'End':
                end = True
                stack.append(now)
            elif w[0] == 'OFFSET' and not end:
                offset[now] = np.array([float(x) for x in w[1:4]])
            elif w[0] == 'CHANNELS':
                channels[now] = w[2:]
            elif w[0] == '}':
                now, end = stack.pop(), False
            elif w[:2] == ['Frame', 'Time:']:
                dt = float(w[2])
                break
        data = np.array([[float(x) for x in line.split()] for line in f if line.strip()])
    n = len(data)
    R, P, at = {}, {}, 0
    for j, name in enumerate(names):
        turn, place = np.tile(np.eye(3), (n, 1, 1)), np.tile(offset[j], (n, 1))
        for c in channels[j]:
            v, at = data[:, at], at + 1
            axis = 'XYZ'.index(c[0])
            if c.endswith('position'):
                place[:, axis] = v
                continue
            a, b = (axis + 1) % 3, (axis + 2) % 3
            m = np.tile(np.eye(3), (n, 1, 1))
            m[:, a, a] = m[:, b, b] = np.cos(np.radians(v))
            m[:, b, a] = np.sin(np.radians(v))
            m[:, a, b] = -m[:, b, a]
            turn = turn @ m
        if parent[j] < 0:
            R[name], P[name] = turn, place
        else:
            up = names[parent[j]]
            R[name], P[name] = R[up] @ turn, P[up] + np.einsum('nij,nj->ni', R[up], place)
    return R, {k: v / 100.0 for k, v in P.items()}, 1.0 / dt


def smoothed(x, n):
    k = np.hanning(n + 2)[1:-1]
    return np.stack([np.convolve(np.pad(c, (n // 2, n - 1 - n // 2), mode='edge'), k / k.sum(), 'valid') for c in x.T], 1)


def dejected(folder):
    """the coefficients of the dejected walk (its head too), and its speed and the time of a stride"""
    R, P, rate = read_bvh(os.path.join(folder, DEJECTED))
    row = next(r for r in csv.DictReader(open(os.path.join(folder, 'Frame_Cuts.csv'))) if r['STYLE_NAME'] == DEJECTED.split('_')[0])
    cut = slice(int(row['FW_START']), int(row['FW_STOP']))
    R, P = {k: v[cut] for k, v in R.items()}, {k: v[cut] for k, v in P.items()}
    # (how long a stride takes first, then his way without his going from side
    # to side with each: over two of them, this window leaves nothing of it)
    _, _, took = strides_along(R, P, rate, 0.6)
    A, S, took = strides_along(R, P, rate, 2.0 * took[0] / rate)
    m = typical(np.array(S), MIRROR + [(16, 16, 1), (17, 17, -1), (18, 18, -1)], 14)
    m[:, 14:16] -= m[:, 14:16].mean(0)
    m[:, 16] -= HEAD_UP
    print(f'the dejected walk: {len(S)} strides at {took[1]:.2f} m/s, {took[0] / rate:.2f} s each')
    return coefficients(m, COLUMNS + [16, 17, 18], CHANNELS + HEAD), took[1], took[0] / rate


def strides_along(R, P, rate, window):
    """what the walk of a BVH file has at each frame, its strides (straight on, at an even pace) and {frames, speed} of
    them; his way is that of the hips over a `window` (s)"""
    way = smoothed(P['Hips'][:, [0, 2]], int(window * rate) | 1)
    going = np.gradient(way, axis=0) * rate
    yaw = np.unwrap(np.arctan2(going[:, 0], going[:, 1]))
    H = np.zeros((len(yaw), 3, 3))  # the world turned so that he walks along z
    H[:, 0, 0] = H[:, 2, 2] = np.cos(yaw)
    H[:, 2, 0] = np.sin(yaw)
    H[:, 0, 2] = -H[:, 2, 0]
    H[:, 1, 1] = 1.0
    turned = lambda v: np.einsum('nij,nj->ni', H, v)
    pelvis, chest, head = (H @ R[j] for j in ('Hips', 'Chest4', 'Head'))
    y = unit(turned(P['Neck'] - P['Chest']))
    x = unit(chest[:, :, 0] - dot(chest[:, :, 0], y) * y)
    trunk = np.stack([x, y, np.cross(x, y)], -1)
    inwards = np.swapaxes(trunk, 1, 2)
    columns = [yxz(pelvis), yxz(np.swapaxes(pelvis, 1, 2) @ trunk)]
    for s, side in (('Left', 1.0), ('Right', -1.0)):
        up, fore = (np.einsum('nij,nj->ni', inwards, unit(turned(P[b] - P[a]))) for a, b in ((s + 'Shoulder', s + 'Elbow'), (s + 'Elbow', s + 'Wrist')))
        columns.append(arm(up, fore, np.einsum('nij,nj->ni', inwards, turned(R[s + 'Shoulder'][:, :, 2])), side))
    off = turned(P['Hips'] - np.stack([way[:, 0], 0 * way[:, 0], way[:, 1]], 1))
    A = np.concatenate(columns + [off[:, :2], yxz(inwards @ head)], 1)
    # a foot lands where it is furthest ahead of him and stops
    speed = np.linalg.norm(going, axis=1)
    land = []
    for s in ('Left', 'Right'):
        ankle = P[s + 'Ankle']
        ahead = smoothed(turned(ankle - P['Hips'])[:, 2:], 5)[:, 0]
        moves = np.linalg.norm(np.gradient(ankle[:, [0, 2]], axis=0) * rate, axis=1)
        out = []
        for k in range(3, len(ahead) - 3):
            if ahead[k] == ahead[max(0, k - 12):k + 13].max() and ahead[k] > 0.1:
                still = np.flatnonzero(moves[k:k + 20] < 0.35)
                if len(still):
                    out.append(k + still[0])
        land.append(np.array(out))
    S, took = [], []
    left, right = land
    for a, b in zip(left[:-1], left[1:]):  # (straight on, at an even pace)
        if ((right > a) & (right < b)).sum() != 1 or abs(yaw[b] - yaw[a]) / (b - a) * rate > 0.25 or speed[a:b].min() < 0.4:
            continue
        t = a + (b - a) * np.arange(SAMPLES) / SAMPLES
        S.append(np.stack([np.interp(t, np.arange(len(A)), A[:, k]) for k in range(A.shape[1])], 1))
        took.append((b - a, speed[a:b].mean()))
    return A, S, np.median(took, 0)


# ---------------------------------------------------------------------------
# The file: whole numbers of 1/8192 rad or m (seconds for the time a stride
# takes), little-endian
# ---------------------------------------------------------------------------
MAGIC, VERSION, ONE = b'RSFM', 1, 8192.0


def build(folder, out):
    trials = runners(folder)
    walks, walk_goes = own_ways(trials, True, WALK)
    runs, run_goes = own_ways(trials, False, RUN)
    who = sorted(set(walks) & set(runs))
    sad, sad_speed, sad_time = dejected(folder)
    head = struct.pack('<4sHHHHfff', MAGIC, VERSION, len(who), SIZE, len(sad), WALK, RUN, sad_speed)
    # each stride: its coefficients, then how long it takes
    rows = [walk_goes, run_goes, np.append(sad, sad_time)] + [x for w in who for x in (walks[w], runs[w])]
    d = np.concatenate(rows) * ONE
    if np.abs(d).max() > 32767:
        raise RuntimeError('an angle out of range')
    open(os.path.join(out, 'motion.bin'), 'wb').write(head + np.round(d).astype('<i2').tobytes())
    print(f'{len(who)} people, {len(trials)} trials, {SIZE} numbers a stride; {len(head) + 2 * len(d)} bytes')


def read(path):
    b = open(path, 'rb').read()
    magic, version, count, size, sad, walk, run, sad_speed = struct.unpack('<4sHHHHfff', b[:24])
    assert magic == MAGIC and version == VERSION and size == SIZE
    d = np.frombuffer(b[24:], '<i2') / ONE
    rows, at = [], 0
    for n in [size + 1, size + 1, sad + 1] + [size + 1] * 2 * count:
        rows.append(d[at:at + n])
        at += n
    return rows[0], rows[1], rows[2], rows[3::2], rows[4::2], sad_speed


def show(path):
    walk_goes, run_goes, sad, walks, runs, sad_speed = read(path)
    t = 2 * np.pi * np.arange(16) / 16
    for title, row in (('walking', np.mean(walks, 0)), ('running', np.mean(runs, 0)), (f'dejected, {sad_speed:.2f} m/s', sad)):
        print(f'== {title}: a stride takes {row[-1]:.3f} s')
        at = 0
        for name, harmonics in CHANNELS + (HEAD if row is sad else []):
            y = np.zeros(16)
            for k in harmonics:
                if k:
                    y += row[at] * np.cos(k * t) + row[at + 1] * np.sin(k * t)
                else:
                    y += row[at]
                at += 2 if k else 1
            print(f'   {name:10s} ' + ' '.join(f'{x:+.3f}' for x in y))


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'fetch':
        fetch(sys.argv[2])
    elif len(sys.argv) == 4 and sys.argv[1] == 'build':
        build(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 3 and sys.argv[1] == 'show':
        show(sys.argv[2])
    else:
        sys.exit(__doc__)
