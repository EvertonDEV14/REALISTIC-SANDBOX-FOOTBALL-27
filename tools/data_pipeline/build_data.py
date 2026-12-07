"""Builds the RSF27 data/ folder from cached Wikipedia pages.

Usage:
  python3 -I tools/data_pipeline/build_data.py --cache <dir> --out data [--report]

Facts (names, numbers, nationalities, birth dates, heights, positions, stadiums,
head coaches) come from English Wikipedia. Ratings and attributes are RSF27's
own approximations (see docs/DATA.md) — never official values.
"""
import argparse
import datetime as dt
import json
import math
import os
import random
import re
import sys
import unicodedata
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import clubs_config  # noqa: E402
import countries  # noqa: E402
import kits_config  # noqa: E402
import rating_model as rm  # noqa: E402
import squads  # noqa: E402
import wiki  # noqa: E402

try:
    import rating_overrides  # noqa: E402
    OVERRIDES = rating_overrides.OVERRIDES
except ImportError:  # pragma: no cover
    OVERRIDES = {}

REF_DATE = dt.date(2026, 12, 1)
USED_OVERRIDES: set = set()
ACCESS_DATE = "2026-12-07"
SCHEMA = 1


def slug(text: str) -> str:
    t = unicodedata.normalize("NFKD", text)
    t = "".join(ch for ch in t if not unicodedata.combining(ch))
    t = t.replace("ø", "o").replace("Ø", "O").replace("ß", "ss").replace("ł", "l").replace("Ł", "L").replace("æ", "ae").replace("đ", "d").replace("ı", "i")
    t = re.sub(r"[^A-Za-z0-9]+", "-", t).strip("-").lower()
    return t or "x"


def latin_only(text: str) -> str:
    """Drops non-Latin-script runs (e.g. Cyrillic native spellings) so names fit the game fonts."""
    def latin(ch: str) -> bool:
        o = ord(ch)
        return (o < 0x250                      # Basic Latin .. Latin Extended-B
                or 0x2B0 <= o < 0x300          # spacing modifier letters (e.g. ʻ)
                or 0x1E00 <= o < 0x1F00        # Latin Extended Additional
                or 0x2000 <= o < 0x2070)       # general punctuation
    kept = "".join(ch for ch in text if latin(ch))
    return re.sub(r"\s+", " ", kept).strip()


def age_on(birth: str | None):
    if not birth:
        return None
    y, m, d = (int(x) for x in birth.split("-"))
    try:
        b = dt.date(y, m, d)
    except ValueError:
        return None
    return REF_DATE.year - b.year - ((REF_DATE.month, REF_DATE.day) < (b.month, b.day))


# ---------------------------------------------------------------- positions
POS_TOKENS = [
    (r"goal ?keeper|goalie", "GK"),
    (r"right[- ]?wing[- ]?back", "RWB"),
    (r"left[- ]?wing[- ]?back", "LWB"),
    (r"(centre|center|central)[- ]?(back|half|defender)|sweeper|libero", "CB"),
    (r"right[- ]?(full[- ]?back|back|defender)", "RB"),
    (r"left[- ]?(full[- ]?back|back|defender)", "LB"),
    (r"wing[- ]?back", "WB?"),
    (r"full[- ]?back|side[- ]?back|lateral", "FB?"),
    (r"(defensive|holding)[- ]midfield", "CDM"),
    (r"attacking[- ]midfield|playmaker|number 10", "CAM"),
    (r"right[- ]?(sided )?midfield|right[- ]?wide midfield", "RM"),
    (r"left[- ]?(sided )?midfield|left[- ]?wide midfield", "LM"),
    (r"wide[- ]midfield", "WM?"),
    (r"(central|centre|center|box[- ]to[- ]box)[- ]midfield", "CM"),
    (r"right[- ]?wing(er)?\b", "RW"),
    (r"left[- ]?wing(er)?\b", "LW"),
    (r"wing(er)?\b|wide forward|inside forward", "W?"),
    (r"second striker|support striker|shadow striker", "ST"),
    (r"(centre|center)[- ]?forward|striker|forward|attacker", "ST"),
    (r"midfield", "CM"),
    (r"defender|defence|defense", "CB"),
]
FS_FALLBACK = {"GK": "GK", "DF": "CB", "MF": "CM", "FW": "ST"}
NATURAL_ALTS = {"LB": ["LWB"], "RB": ["RWB"], "LWB": ["LB"], "RWB": ["RB"], "CDM": ["CM"], "CM": ["CDM", "CAM"],
                "CAM": ["CM"], "LW": ["LM"], "RW": ["RM"], "LM": ["LW"], "RM": ["RW"], "ST": [], "CB": [], "GK": []}


def map_positions(text: str, fs_pos: str) -> list[str]:
    out = []
    for part in re.split(r"[,/;]| and |\bor\b", (text or "").lower()):
        part = part.strip()
        if not part:
            continue
        for pat, code in POS_TOKENS:
            if re.search(pat, part):
                if code not in out:
                    out.append(code)
                break
    fb = FS_FALLBACK.get(fs_pos, "CM")
    if not out:
        out = [fb]
    # Keep the goalkeeper flag consistent with the squad listing
    if fs_pos == "GK" and out[0] != "GK":
        out = ["GK"]
    if fs_pos != "GK" and out[0] == "GK":
        out = [fb]
    return out


def resolve_sides(players: list[dict]) -> None:
    counts = {"L": 0, "R": 0}
    for p in players:
        if p["positions"][0] in ("LB", "LWB", "LM", "LW"):
            counts["L"] += 1
        if p["positions"][0] in ("RB", "RWB", "RM", "RW"):
            counts["R"] += 1
    side_map = {"WB?": ("LWB", "RWB"), "FB?": ("LB", "RB"), "WM?": ("LM", "RM"), "W?": ("LW", "RW")}
    for i, p in enumerate(players):
        res = []
        main_side = None
        for j, code in enumerate(p["positions"]):
            if code in side_map:
                if j == 0:
                    side = "L" if counts["L"] < counts["R"] or (counts["L"] == counts["R"] and i % 2 == 0) else "R"
                    counts[side] += 1
                    main_side = side
                else:
                    side = main_side or ("R" if counts["R"] <= counts["L"] else "L")
                code = side_map[code][0 if side == "L" else 1]
            else:
                if j == 0 and code[0] in "LR" and code not in ("LB", "RB") and code[0] in ("L", "R"):
                    main_side = code[0]
                if j == 0 and code in ("LB", "RB"):
                    main_side = code[0]
            if code not in res:
                res.append(code)
        # add natural alternatives
        for alt in NATURAL_ALTS.get(res[0], []):
            if len(res) >= 3:
                break
            if alt not in res:
                res.append(alt)
        p["positions"] = res[:4]


# ---------------------------------------------------------------- ratings
def fame_score(info: dict, other: str, number=None, is_gk=False, age=None) -> float:
    b = info.get("articleBytes") or 1500
    caps = info.get("seniorCaps") or 0
    apps = info.get("clubApps") or 0
    s = 1.0 * (math.log10(max(b, 800)) - 3.6) + 0.33 * math.log1p(caps) + 0.18 * (math.log1p(apps) - 4.0)
    # Public squad signals: shirt #1 is usually the first-choice keeper; low numbers
    # are usually first-team regulars, very high numbers academy graduates.
    if number is not None:
        if is_gk and number == 1:
            s += 0.8
        elif number <= 11:
            s += 0.2
        elif number <= 23:
            s += 0.05
        elif number >= 40:
            s -= 0.35
        elif number >= 30:
            s -= 0.15
    # Long careers inflate article size and caps: normalise veterans.
    if age is not None and age > 29:
        s -= 0.06 * (age - 29)
    if re.search(r"^captain|\bcaptain\b(?!.*vice)", other or "", re.I) and "vice" not in (other or "").lower() and not re.search(r"\d", other or ""):
        s += 0.35
    elif other and "captain" in other.lower():
        s += 0.15
    return s


def outfield_offset(r: int) -> float:
    if r <= 10:
        return 4.0 - 0.75 * r
    if r <= 20:
        return -3.5 - 0.45 * (r - 10)
    return -8.0 - 0.35 * (r - 20)


GK_OFFSETS = [1.5, -4.0, -8.0, -11.0, -13.0, -15.0, -16.0]


def assign_ratings(club: dict, players: list[dict]) -> None:
    S = club["strength"]
    gks = [p for p in players if p["positions"][0] == "GK"]
    outs = [p for p in players if p["positions"][0] != "GK"]
    for group, offsets in ((gks, None), (outs, None)):
        group.sort(key=lambda p: -p["_fame"])
        for r, p in enumerate(group):
            off = (GK_OFFSETS[min(r, len(GK_OFFSETS) - 1)] if group is gks else outfield_offset(r))
            age = p.get("_age")
            if age is not None:
                if age < 21 and r > 2:
                    off -= (21 - age) * 1.1
                elif age < 21:
                    off -= (21 - age) * 0.5
                if age > 31:
                    off -= (age - 31) * 0.9
                if age > 34:
                    off -= (age - 34) * 0.8
            p["_target"] = int(round(S + off))
    for p in players:
        key = f"{club['id']}|{p['name']}"
        if key in OVERRIDES:
            p["_target"] = OVERRIDES[key]
            USED_OVERRIDES.add(key)
        p["_target"] = max(40, min(95, p["_target"]))


def potential_for(rng: random.Random, ovr: int, age) -> int:
    if age is None:
        age = 25
    if age <= 18:
        bonus = rng.randint(10, 18)
    elif age <= 20:
        bonus = rng.randint(7, 14)
    elif age <= 22:
        bonus = rng.randint(4, 10)
    elif age <= 24:
        bonus = rng.randint(2, 6)
    elif age <= 26:
        bonus = rng.randint(0, 3)
    else:
        bonus = 0
    return max(ovr, min(94, ovr + bonus))


# ---------------------------------------------------------------- attributes
PROFILES = {
    # relative offsets per attribute (missing => default for the line)
    "GK": {"_out": -38, "acceleration": -22, "sprintSpeed": -22, "reactions": 0, "composure": -10, "jumping": -15,
           "strength": -12, "stamina": -30, "shortPassing": -25, "longPassing": -22, "gkDiving": 1, "gkHandling": -1,
           "gkKicking": -6, "gkReflexes": 2, "gkPositioning": 0},
    "CB": {"_out": -12, "marking": 3, "tackling": 3, "interceptions": 1, "heading": 2, "strength": 3, "jumping": 1,
           "aggression": 0, "reactions": -1, "shortPassing": -5, "longPassing": -8, "ballControl": -8, "composure": -3,
           "acceleration": -10, "sprintSpeed": -6, "agility": -14, "dribbling": -20, "finishing": -32, "positioning": -30,
           "shotPower": -16, "longShots": -28, "crossing": -24, "vision": -18, "stamina": -6},
    "FB": {"_out": -8, "tackling": 2, "marking": -1, "interceptions": 0, "crossing": 1, "sprintSpeed": 3, "acceleration": 3,
           "stamina": 4, "shortPassing": -2, "reactions": -1, "ballControl": -2, "dribbling": -3, "heading": -10,
           "finishing": -26, "positioning": -16, "longShots": -22, "vision": -12, "strength": -6, "agility": 0},
    "CDM": {"_out": -6, "interceptions": 3, "marking": 1, "tackling": 2, "shortPassing": 1, "longPassing": 0, "strength": 1,
            "stamina": 2, "aggression": 2, "vision": -3, "ballControl": -2, "dribbling": -8, "finishing": -20,
            "positioning": -14, "acceleration": -8, "sprintSpeed": -8, "agility": -6},
    "CM": {"_out": -4, "shortPassing": 3, "longPassing": 1, "vision": 2, "ballControl": 2, "composure": 1, "stamina": 2,
           "dribbling": -2, "interceptions": -8, "marking": -12, "tackling": -8, "finishing": -10, "positioning": -6,
           "heading": -14, "strength": -6},
    "CAM": {"_out": -4, "shortPassing": 2, "vision": 3, "ballControl": 3, "dribbling": 2, "agility": 3, "composure": 1,
            "finishing": -3, "positioning": 0, "longShots": 0, "interceptions": -32, "marking": -38, "tackling": -36,
            "heading": -20, "strength": -12, "aggression": -14},
    "WM": {"_out": -5, "crossing": 3, "dribbling": 2, "ballControl": 1, "shortPassing": 0, "acceleration": 4, "sprintSpeed": 4,
           "stamina": 3, "finishing": -6, "interceptions": -24, "marking": -28, "tackling": -26, "heading": -20,
           "strength": -12},
    "W": {"_out": -5, "dribbling": 4, "ballControl": 3, "acceleration": 5, "sprintSpeed": 4, "agility": 5, "crossing": -1,
          "finishing": -2, "positioning": 0, "shortPassing": -2, "vision": -3, "interceptions": -36, "marking": -42,
          "tackling": -40, "heading": -20, "strength": -14, "aggression": -16},
    "ST": {"_out": -6, "finishing": 4, "positioning": 4, "shotPower": 3, "heading": 2, "ballControl": 0, "reactions": 1,
           "strength": 1, "composure": 1, "dribbling": -3, "longShots": -2, "vision": -10, "crossing": -14,
           "shortPassing": -6, "longPassing": -18, "interceptions": -42, "marking": -46, "tackling": -44, "stamina": -8,
           "aggression": -12},
}
PROFILE_OF = {"GK": "GK", "CB": "CB", "LB": "FB", "RB": "FB", "LWB": "FB", "RWB": "FB", "CDM": "CDM", "CM": "CM",
              "CAM": "CAM", "LM": "WM", "RM": "WM", "LW": "W", "RW": "W", "ST": "ST"}
GK_KEYS = {"gkDiving", "gkHandling", "gkKicking", "gkReflexes", "gkPositioning"}
ARCHETYPE_MEAN = {"W": 0.8, "FB": 0.5, "WM": 0.5, "ST": 0.3, "CAM": 0.3, "CM": 0.0, "CDM": -0.3, "CB": -0.6}


def clamp(v):
    return max(1, min(99, int(round(v))))


def generate_attributes(pid: str, pos: str, target: int, age, height) -> dict:
    rng = random.Random(zlib.crc32(pid.encode("utf-8")))
    prof = PROFILES[PROFILE_OF[pos]]
    attrs = {}
    for k in rm.ATTR_KEYS:
        if pos != "GK" and k in GK_KEYS:
            attrs[k] = rng.randint(6, 15)
            continue
        base = prof.get(k, prof["_out"])
        attrs[k] = target + base + rng.gauss(0, 3.2)
    # physical archetype: >0 = quick/agile, <0 = strong/aerial (biased by role and height)
    if pos != "GK":
        mean = ARCHETYPE_MEAN.get(PROFILE_OF[pos], 0.0)
        if height:
            mean -= (height - 181) / 10.0
        arche = rng.gauss(mean, 0.8)
        for k in ("acceleration", "sprintSpeed", "agility"):
            attrs[k] += 4.0 * arche
        for k in ("strength", "jumping"):
            attrs[k] -= 4.0 * arche
        # attributes that do not count for the role drift toward mid values
        weights_now = rm.POSITIONS[pos][3]
        for k in attrs:
            if k not in weights_now and k not in GK_KEYS:
                attrs[k] = 0.75 * attrs[k] + 0.25 * 62
    if height:
        h = (height - 181) / 8.0
        for k in ("heading", "jumping", "strength"):
            if pos != "GK" or k != "heading":
                attrs[k] += 4.0 * h
        for k in ("agility", "acceleration"):
            attrs[k] -= 3.0 * h
    if age is not None:
        if age > 30:
            for k in ("acceleration", "sprintSpeed", "agility"):
                attrs[k] -= (age - 30) * 2.2
            attrs["stamina"] -= (age - 30) * 1.4
            for k in ("reactions", "composure", "vision"):
                attrs[k] += 2.5
        if age < 21:
            for k in ("composure", "reactions"):
                attrs[k] -= (21 - age) * 1.5
            for k in ("acceleration", "sprintSpeed", "agility", "stamina"):
                attrs[k] += 2
    weights = rm.POSITIONS[pos][3]
    for _ in range(40):
        cur = {k: clamp(v) for k, v in attrs.items()}
        ov = rm.overall(cur, pos)
        if ov == target:
            return cur
        delta = target - sum(cur[k] * w for k, w in weights.items())
        for k in attrs:
            if pos != "GK" and k in GK_KEYS:
                continue
            if pos == "GK" and k not in GK_KEYS and k != "reactions":
                attrs[k] += delta * 0.35
                continue
            attrs[k] += delta * (1.0 if k in weights else 0.6)
    return {k: clamp(v) for k, v in attrs.items()}


# ---------------------------------------------------------------- clubs
def parse_club_info(text: str) -> dict:
    box = wiki.infobox(wiki.strip_comments(text), {"infobox football club"})
    info = {}
    m = re.search(r"\b(18[5-9]\d|19\d\d|20[0-2]\d)\b", box.get("founded", ""))
    if m:
        info["founded"] = int(m.group(1))
    nick = box.get("nickname", "")
    nick = re.sub(r"\{\{\s*(ubl|hlist|plainlist|unbulleted list)\s*\|", "", nick, flags=re.I)
    parts = re.split(r"<br\s*/?>|\|", nick)
    names = []
    for prt in parts:
        p = wiki.plain(re.sub(r"\([^)]*\)", "", prt)).strip(" }{*")
        if p and len(p) < 40 and p not in names:
            names.append(p)
    if names:
        info["nicknames"] = names[:4]
    coach = wiki.plain(box.get("manager", ""))
    if coach and coach.lower() not in ("vacant", "vago"):
        info["headCoach"] = coach
    full = wiki.plain(box.get("fullname", ""))
    if full:
        info["fullName"] = full
    pres = wiki.plain(box.get("chairman", "") or box.get("president", ""))
    if pres:
        info["president"] = pres[:60]
    return info


def crest_for(club: dict, colors) -> dict:
    h = zlib.crc32(club["id"].encode())
    shapes = ["shield", "round", "pointed", "modern", "classic", "badge"]
    patterns = ["plain", "stripes", "halves", "sash", "chevron", "band"]
    return {
        "type": "procedural",
        "shape": shapes[h % len(shapes)],
        "pattern": patterns[(h // 7) % len(patterns)],
        "primary": colors[0],
        "secondary": colors[1],
        "accent": "#F2F4F8" if colors[0].upper() != "#FFFFFF" else "#1A1F2B",
        "text": club["shortName"],
    }


def kit_json(kid, name, kind, t):
    pattern, c1, c2, shorts, socks = t[:5]
    tert = t[5] if len(t) > 5 else c2
    return {"id": kid, "name": name, "type": kind, "pattern": pattern, "primary": c1, "secondary": c2,
            "tertiary": tert, "shorts": shorts, "socks": socks, "image": None}


def gk_kit(club_id, outfield_colors):
    h = zlib.crc32((club_id + "gk").encode())
    for i in range(len(kits_config.GK_COLORS)):
        c = kits_config.GK_COLORS[(h + i) % len(kits_config.GK_COLORS)]
        if c.upper() not in {x.upper() for x in outfield_colors}:
            return {"id": "gk", "name": "Goleiro", "type": "goalkeeper", "pattern": "plain", "primary": c,
                    "secondary": "#FFFFFF", "tertiary": "#FFFFFF", "shorts": c, "socks": c, "image": None}
    return None


def loan_from(other: str):
    m = re.search(r"on loan from (.+)$", other or "", re.I)
    if not m:
        return None
    s = m.group(1).strip()
    words = s.split()
    for k in range(len(words) // 2, 0, -1):
        suffix = words[-k:]
        rest = words[:-k]
        for i in range(len(rest) - k + 1):
            if rest[i:i + k] == suffix:
                return " ".join(suffix)
    return s


def captain_rank(other: str):
    o = (other or "").lower()
    if "captain" not in o:
        return None
    if re.search(r"\b(2nd|second)\b.*vice|3rd", o):
        return 3
    if "vice" in o or re.search(r"\b2nd\b", o):
        return 2
    m = re.search(r"\b(\d)(st|nd|rd|th)\b", o)
    if m:
        return int(m.group(1))
    return 1


def build(cache_dir: str, out_dir: str, report: bool) -> None:
    cache = wiki.PageCache(cache_dir)
    alias = countries.by_alias()
    clubs = clubs_config.all_clubs()
    pages = wiki.fetch_pages(cache, "en", [c["wiki"] for c in clubs])
    os.makedirs(out_dir, exist_ok=True)

    def write(rel, obj):
        p = os.path.join(out_dir, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "w", encoding="utf-8") as f:
            json.dump(obj, f, ensure_ascii=False, indent=1)
            f.write("\n")

    write("countries.json", {"schemaVersion": SCHEMA, "note": "Bandeiras simplificadas (provisórias) desenhadas pelo jogo.",
                             "countries": countries.to_json()})
    write("rules/rating_model.json", rm.to_json())

    stadiums = {}
    used_ids = set()
    unknown_nat = set()
    stats = {"players": 0, "withBirth": 0, "withHeight": 0}
    league_clubs = {l["id"]: [] for l in clubs_config.LEAGUES}
    for club in clubs:
        page = pages[club["wiki"]]
        squad = squads.parse_squad(page["text"])
        players = []
        for sp in squad:
            info = {}
            if sp["link"]:
                pp = wiki.fetch_pages(cache, "en", [sp["link"]])[sp["link"]]
                info = squads.parse_player(pp.get("text", ""))
            nat = alias.get(sp["nat"].upper())
            if not nat:
                unknown_nat.add(sp["nat"])
                nat = "ZZZ"
            p = {"name": sp["name"], "number": sp["number"], "nationality": nat, "fs": sp["pos"],
                 "positions": map_positions(info.get("positionText", ""), sp["pos"]), "info": info,
                 "other": sp["other"], "link": sp["link"]}
            p["_age"] = age_on(info.get("birthDate"))
            p["_fame"] = fame_score(info, sp["other"], sp["number"], p["positions"][0] == "GK", p["_age"])
            players.append(p)
        resolve_sides(players)
        assign_ratings(club, players)

        out_players = []
        for p in players:
            info = p["info"]
            birth = info.get("birthDate")
            base_id = slug(p["name"]) + ("-" + birth[:4] if birth else "-" + club["shortName"].lower())
            pid = base_id
            n = 2
            while pid in used_ids:
                pid = f"{base_id}-{n}"
                n += 1
            used_ids.add(pid)
            attrs = generate_attributes(pid, p["positions"][0], p["_target"], p["_age"], info.get("height"))
            rng = random.Random(zlib.crc32((pid + "pot").encode()))
            ovr = rm.overall(attrs, p["positions"][0])
            short = p["name"]
            words = p["name"].split()
            if len(p["name"]) > 15 and len(words) > 1:
                short = words[0][0] + ". " + " ".join(words[1:])
            entry = {
                "id": pid,
                "name": p["name"],
                "shortName": short,
                "fullName": latin_only(info.get("fullName") or "") or p["name"],
                "nationality": p["nationality"],
                "birthDate": birth,
                "heightCm": info.get("height"),
                "positions": p["positions"],
                "number": p["number"],
                "attributes": attrs,
                "potential": potential_for(rng, ovr, p["_age"]),
                "captainRank": captain_rank(p["other"]),
                "onLoanFrom": loan_from(p["other"]),
                "miniface": None,
                "source": ("Wikipedia (en): " + p["link"]) if p["link"] else "Wikipedia (en): elenco do clube",
            }
            out_players.append(entry)
            stats["players"] += 1
            stats["withBirth"] += bool(birth)
            stats["withHeight"] += bool(info.get("height"))

        kits = kits_config.KITS[club["id"]]
        colors = kits["colors"]
        kit_list = [kit_json("home", "Principal", "home", kits["home"]), kit_json("away", "Reserva", "away", kits["away"])]
        if kits.get("third"):
            kit_list.append(kit_json("third", "Terceiro", "third", kits["third"]))
        outfield_cols = [k["primary"] for k in kit_list] + [k["secondary"] for k in kit_list]
        g = gk_kit(club["id"], outfield_cols)
        if g:
            kit_list.append(g)

        st_id = slug(club["country"] + "-" + club["stadium"])
        stadiums.setdefault(st_id, {"schemaVersion": SCHEMA, "id": st_id, "name": club["stadium"], "city": club["city"],
                                    "region": club["region"], "country": club["country"], "capacity": club["capacity"],
                                    "surface": "natural", "image": None,
                                    "source": "Wikipedia (en): temporada 2026 / 2026–27, tabela de estádios"})
        cinfo = parse_club_info(page["text"])
        club_json = {
            "schemaVersion": SCHEMA,
            "id": club["id"],
            "name": club["name"],
            "fullName": cinfo.get("fullName") or page["title"],
            "shortName": club["shortName"],
            "country": club["country"],
            "city": club["city"],
            "region": club["region"],
            "leagueId": club["league"],
            "colors": {"primary": colors[0], "secondary": colors[1]},
            "crest": crest_for(club, colors),
            "crestImage": None,
            "kits": kit_list,
            "stadiumId": st_id,
            "info": {k: v for k, v in cinfo.items() if k != "fullName"},
            "media": {"anthem": None, "chant": None},
            "source": f"Wikipedia (en): {page['title']} (acesso {ACCESS_DATE})",
        }
        folder = club["country"].lower()
        write(f"clubs/{folder}/{club['id']}.json", club_json)
        write(f"players/{folder}/{club['id']}.json", {"schemaVersion": SCHEMA, "clubId": club["id"],
                                                         "season": "2026" if club["country"] == "BRA" else "2026/27",
                                                         "players": out_players})
        league_clubs[club["league"]].append(club["id"])

        if report:
            ranked = sorted(out_players, key=lambda e: -rm.overall(e["attributes"], e["positions"][0]))
            avg11 = sum(rm.overall(e["attributes"], e["positions"][0]) for e in ranked[:11]) / 11
            print(f"\n## {club['id']} (S={club['strength']}, top11 avg {avg11:.1f}, n={len(ranked)})")
            print("   " + "; ".join(f"{e['name']} {e['positions'][0]} {rm.overall(e['attributes'], e['positions'][0])}"
                                    f"{'' if not e['birthDate'] else ' ' + str(age_on(e['birthDate']))}" for e in ranked[:14]))

    for st in stadiums.values():
        write(f"stadiums/{st['country'].lower()}/{st['id']}.json", st)
    for lg in clubs_config.LEAGUES:
        lj = {k: v for k, v in lg.items() if k not in ("wiki",)}
        lj["schemaVersion"] = SCHEMA
        lj["clubs"] = league_clubs[lg["id"]]
        lj["source"] = f"Wikipedia (en): {lg['wiki']} (acesso {ACCESS_DATE})"
        write(f"leagues/{lg['id']}.json", lj)
    write("universes/default/universe.json", {
        "schemaVersion": SCHEMA,
        "id": "rsf27-default",
        "name": "Universo Padrão 2026/27",
        "description": "Brasileirão Série A 2026, Premier League 2026/27 e La Liga 2026/27 com elencos reais.",
        "era": 2026,
        "seasonLabel": "2026/27",
        "referenceDate": REF_DATE.isoformat(),
        "leagues": [l["id"] for l in clubs_config.LEAGUES],
        "dataPaths": {"clubs": "data/clubs", "players": "data/players", "leagues": "data/leagues",
                      "stadiums": "data/stadiums"},
        "sources": "Fatos (elencos, números, nacionalidades, datas de nascimento, alturas, posições, estádios, "
                   "técnicos) extraídos da Wikipédia em inglês em " + ACCESS_DATE + ". Avaliações e atributos são "
                   "estimativas próprias do RSF27, não oficiais.",
    })
    unused = sorted(set(OVERRIDES) - USED_OVERRIDES)
    if unused:
        print("WARNING unmatched overrides:", unused)
    print(f"\nplayers={stats['players']} withBirth={stats['withBirth']} withHeight={stats['withHeight']} "
          f"stadiums={len(stadiums)} unknownNat={sorted(unknown_nat)}")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--cache", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--report", action="store_true")
    a = ap.parse_args()
    build(a.cache, a.out, a.report)
