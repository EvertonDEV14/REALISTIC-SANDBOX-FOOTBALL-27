"""Parsing of club squad lists and player infoboxes from wikitext."""
import re

import wiki

FS_NAMES = {"fs player", "football squad player", "fs2 player", "football squad player2"}


def parse_squad(club_text: str) -> list[dict]:
    """Extracts the current first-team squad (loans out are excluded)."""
    text = wiki.strip_comments(club_text)
    body = None
    for pats in ([r"^current squad$", r"^first[- ]team squad$", r"^first team$", r"^squad$"],
                 [r"current squad", r"first[- ]team", r"^players$", r"senior squad", r"squad"]):
        body = wiki.section(text, pats)
        if body and wiki.find_templates(body, FS_NAMES):
            break
        body = None
    if body is None:
        return []
    # Only the first {{Fs start}} ... {{Fs end}} block is the first team; later
    # blocks are youth teams, "other players under contract" or loans out.
    m_start = re.search(r"\{\{\s*(fs start|football squad start)", body, re.I)
    if m_start:
        m_end = re.search(r"\{\{\s*(fs end|football squad end)", body[m_start.end():], re.I)
        body = body[m_start.start(): m_start.end() + (m_end.start() if m_end else len(body))]
    else:
        sub = re.search(r"(?m)^=+", body)
        if sub:
            body = body[:sub.start()]
    players = []
    for _, inner in wiki.find_templates(body, FS_NAMES):
        _, pos_args, named = wiki.split_params(inner)
        name_raw = named.get("name", "")
        link = wiki.first_link_target(name_raw)
        name = wiki.plain(name_raw)
        if not name:
            continue
        no = re.sub(r"[^0-9]", "", named.get("no", ""))
        players.append({
            "number": int(no) if no else None,
            "nat": named.get("nat", "").strip().upper(),
            "pos": named.get("pos", "").strip().upper(),
            "name": name,
            "link": link,
            "other": wiki.plain(named.get("other", "")),
        })
    return players


def _first_date(value: str):
    m = re.search(r"\{\{\s*(?:birth date and age|birth date|bda|dob|birth-date and age|birth date and age2)\s*\|"
                  r"\s*(?:df\s*=\s*\w+\s*\|\s*|mf\s*=\s*\w+\s*\|\s*)?(\d{4})\s*\|\s*(\d{1,2})\s*\|\s*(\d{1,2})", value, re.I)
    if m:
        return f"{int(m.group(1)):04d}-{int(m.group(2)):02d}-{int(m.group(3)):02d}"
    m = re.search(r"(\d{1,2})\s+(January|February|March|April|May|June|July|August|September|October|November|December)\s+(\d{4})", value)
    if m:
        months = ["january", "february", "march", "april", "may", "june", "july", "august", "september",
                  "october", "november", "december"]
        return f"{int(m.group(3)):04d}-{months.index(m.group(2).lower()) + 1:02d}-{int(m.group(1)):02d}"
    return None


def _height_cm(value: str):
    m = re.search(r"\{\{\s*height\s*\|\s*m\s*=\s*([0-9.]+)", value or "", re.I)
    if m:
        v = float(m.group(1))
        return int(round(v * 100)) if v < 3 else int(round(v))
    m = re.search(r"\{\{\s*(?:height|convert)\s*\|\s*([0-9.]+)\s*\|\s*(m|cm)", value or "", re.I)
    if m:
        v = float(m.group(1))
        return int(round(v * 100)) if m.group(2).lower() == "m" else int(round(v))
    m = re.search(r"(\d\.\d{2})\s*m", value or "")
    if m:
        return int(round(float(m.group(1)) * 100))
    return None


def parse_player(text: str) -> dict:
    """Extracts infobox facts from a player article."""
    if not text:
        return {}
    clean = wiki.strip_comments(text)
    box = wiki.infobox(clean, {"infobox football biography", "infobox football biography 2"})
    out = {"articleBytes": len(text)}
    if not box:
        return out
    out["fullName"] = wiki.plain(box.get("full_name") or box.get("fullname") or "")
    out["birthDate"] = _first_date(box.get("birth_date", ""))
    out["height"] = _height_cm(box.get("height", ""))
    out["positionText"] = wiki.plain(box.get("position", ""))
    # Senior national team caps (ignore youth / olympic / B teams)
    caps = 0
    nat_team = None
    for k, v in box.items():
        m = re.match(r"nationalteam(\d+)$", k)
        if not m:
            continue
        team = wiki.plain(v)
        if re.search(r"\bU-?\s?\d{2}\b|under-|olympic|youth|\bB\b|amateur|futsal|beach", team, re.I):
            continue
        c = re.sub(r"[^0-9]", "", box.get(f"nationalcaps{m.group(1)}", ""))
        if c:
            caps += int(c)
            nat_team = nat_team or team
    out["seniorCaps"] = caps
    out["nationalTeam"] = nat_team
    # Club career appearances
    apps = 0
    for k, v in box.items():
        if re.match(r"caps\d+$", k):
            c = re.sub(r"[^0-9]", "", v.split("(")[0])
            if c:
                apps += int(c)
    out["clubApps"] = apps
    return out
