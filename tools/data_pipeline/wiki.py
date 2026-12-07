"""Wikipedia helpers for the RSF27 data pipeline.

Downloads page wikitext through the public Special:Export endpoint (batched,
polite delays, local cache) and offers a tiny wikitext template parser.
Only public encyclopedic facts are extracted (names, numbers, positions,
nationalities, birth dates, stadiums, kit colours).
"""
from __future__ import annotations

import json
import os
import re
import time
import urllib.parse
import urllib.request
import xml.etree.ElementTree as ET

USER_AGENT = "RSF27DataBuilder/0.1 (https://github.com/EvertonDEV14/REALISTIC-SANDBOX-FOOTBALL-27)"
EXPORT_URL = "https://{lang}.wikipedia.org/wiki/Special:Export"
NS = "{http://www.mediawiki.org/xml/export-0.11/}"


class PageCache:
    """Stores fetched wikitext as JSON files keyed by language + title."""

    def __init__(self, directory: str):
        self.directory = directory
        os.makedirs(directory, exist_ok=True)

    def _path(self, lang: str, title: str) -> str:
        safe = urllib.parse.quote(title.replace(" ", "_"), safe="")
        if len(safe) > 180:
            safe = safe[:150] + "_" + str(abs(hash(title)) % 10**8)
        return os.path.join(self.directory, f"{lang}__{safe}.json")

    def get(self, lang: str, title: str):
        p = self._path(lang, title)
        if os.path.exists(p):
            with open(p, encoding="utf-8") as f:
                return json.load(f)
        return None

    def put(self, lang: str, title: str, data: dict) -> None:
        with open(self._path(lang, title), "w", encoding="utf-8") as f:
            json.dump(data, f, ensure_ascii=False)


def _export_batch(lang: str, titles: list[str]) -> dict[str, str]:
    body = urllib.parse.urlencode({
        "pages": "\n".join(titles),
        "curonly": "1",
        "action": "submit",
    }).encode("utf-8")
    req = urllib.request.Request(EXPORT_URL.format(lang=lang), data=body,
                                 headers={"User-Agent": USER_AGENT})
    for attempt in range(6):
        try:
            with urllib.request.urlopen(req, timeout=90) as resp:
                xml_bytes = resp.read()
            break
        except urllib.error.HTTPError as e:  # type: ignore[attr-defined]
            if e.code in (429, 503) and attempt < 5:
                time.sleep(10 * (attempt + 1))
                continue
            raise
        except Exception:
            if attempt < 5:
                time.sleep(5 * (attempt + 1))
                continue
            raise
    root = ET.fromstring(xml_bytes)
    out: dict[str, str] = {}
    for page in root.iter(NS + "page"):
        title = page.findtext(NS + "title") or ""
        text_el = page.find(f"{NS}revision/{NS}text")
        out[title] = text_el.text if text_el is not None and text_el.text else ""
    return out


REDIRECT_RE = re.compile(r"^\s*#REDIRECT\s*\[\[([^\]|#]+)", re.IGNORECASE)


def normalize_title(t: str) -> str:
    t = t.replace("_", " ").strip()
    return t[:1].upper() + t[1:] if t else t


def fetch_pages(cache: PageCache, lang: str, titles: list[str], batch: int = 40,
                delay: float = 1.5, follow_redirects: bool = True) -> dict[str, dict]:
    """Returns {requested_title: {"title": final_title, "text": wikitext}}.

    Missing pages get text "" and missing=True.
    """
    result: dict[str, dict] = {}
    pending = []
    for t in titles:
        nt = normalize_title(t)
        cached = cache.get(lang, nt)
        if cached is not None:
            result[t] = cached
        else:
            pending.append((t, nt))
    for i in range(0, len(pending), batch):
        chunk = pending[i:i + batch]
        got = _export_batch(lang, [nt for _, nt in chunk])
        time.sleep(delay)
        for orig, nt in chunk:
            text = got.get(nt)
            entry = {"title": nt, "text": text or "", "missing": text is None}
            result[orig] = entry
            cache.put(lang, nt, entry)
    if follow_redirects:
        redirects = {}
        for orig, entry in result.items():
            m = REDIRECT_RE.match(entry.get("text") or "")
            if m:
                redirects[orig] = normalize_title(m.group(1))
        if redirects:
            targets = fetch_pages(cache, lang, sorted(set(redirects.values())), batch, delay, False)
            for orig, target in redirects.items():
                if target in targets:
                    result[orig] = targets[target]
    return result


# --------------------------------------------------------------------------
# Wikitext parsing helpers
# --------------------------------------------------------------------------

def strip_comments(text: str) -> str:
    text = re.sub(r"<!--.*?-->", "", text, flags=re.S)
    text = re.sub(r"<ref[^>/]*/>", "", text)
    text = re.sub(r"<ref[^>]*>.*?</ref>", "", text, flags=re.S)
    return text


def find_templates(text: str, names: set[str]) -> list[tuple[int, str]]:
    """Finds top-level-or-nested templates whose (lowercased) name is in names.

    Returns list of (offset, raw_template_inner_text).
    """
    out = []
    i = 0
    n = len(text)
    while True:
        i = text.find("{{", i)
        if i < 0:
            break
        # find matching close
        depth = 0
        j = i
        while j < n - 1:
            if text[j:j + 2] == "{{":
                depth += 1
                j += 2
                continue
            if text[j:j + 2] == "}}":
                depth -= 1
                j += 2
                if depth == 0:
                    break
                continue
            j += 1
        inner = text[i + 2:j - 2]
        name = inner.split("|", 1)[0].strip().lower().replace("_", " ")
        if name in names:
            out.append((i, inner))
            i = j
        else:
            i += 2
    return out


def split_params(inner: str) -> tuple[str, list[str], dict[str, str]]:
    """Splits template inner text on top-level pipes."""
    parts = []
    depth_t = depth_l = 0
    cur = []
    k = 0
    while k < len(inner):
        two = inner[k:k + 2]
        if two == "{{":
            depth_t += 1; cur.append(two); k += 2; continue
        if two == "}}":
            depth_t -= 1; cur.append(two); k += 2; continue
        if two == "[[":
            depth_l += 1; cur.append(two); k += 2; continue
        if two == "]]":
            depth_l -= 1; cur.append(two); k += 2; continue
        ch = inner[k]
        if ch == "|" and depth_t == 0 and depth_l == 0:
            parts.append("".join(cur)); cur = []; k += 1; continue
        cur.append(ch); k += 1
    parts.append("".join(cur))
    name = parts[0].strip()
    positional, named = [], {}
    for p in parts[1:]:
        if "=" in p and re.match(r"^\s*[\w ]+\s*=", p):
            key, val = p.split("=", 1)
            named[key.strip().lower()] = val.strip()
        else:
            positional.append(p.strip())
    return name, positional, named


LINK_RE = re.compile(r"\[\[([^\]|]+)(?:\|([^\]]+))?\]\]")


def first_link_target(value: str) -> str | None:
    m = LINK_RE.search(value or "")
    return normalize_title(m.group(1)) if m else None


def plain(value: str) -> str:
    """Converts a small wikitext fragment to plain text."""
    if not value:
        return ""
    v = strip_comments(value)
    # templates commonly used inline
    v = re.sub(r"\{\{\s*(?:nowrap|small|sortname)\s*\|([^{}]*)\}\}",
               lambda m: " ".join(x for x in m.group(1).split("|")[:2] if "=" not in x), v, flags=re.I)
    v = re.sub(r"\{\{\s*(?:nts|nobr)\s*\|([^{}|]*)[^{}]*\}\}", r"\1", v, flags=re.I)
    v = LINK_RE.sub(lambda m: m.group(2) or m.group(1), v)
    v = re.sub(r"\{\{[^{}]*\}\}", "", v)
    v = re.sub(r"\{\{[^{}]*\}\}", "", v)
    v = re.sub(r"<br\s*/?>", " ", v, flags=re.I)
    v = re.sub(r"<[^>]+>", "", v)
    v = v.replace("'''", "").replace("''", "")
    v = re.sub(r"&nbsp;", " ", v)
    v = re.sub(r"\s+", " ", v)
    return v.strip(" ,;")


def section(text: str, heading_patterns: list[str]) -> str | None:
    """Returns the body of the first section whose heading matches a pattern
    (case-insensitive regex), up to the next heading of same or higher level."""
    lines = text.split("\n")
    for idx, line in enumerate(lines):
        m = re.match(r"^(=+)\s*(.*?)\s*\1\s*$", line)
        if not m:
            continue
        level = len(m.group(1))
        title = plain(m.group(2))
        if any(re.search(p, title, re.I) for p in heading_patterns):
            body = []
            for line2 in lines[idx + 1:]:
                m2 = re.match(r"^(=+)\s*(.*?)\s*\1\s*$", line2)
                if m2 and len(m2.group(1)) <= level:
                    break
                body.append(line2)
            return "\n".join(body)
    return None


def infobox(text: str, names: set[str]) -> dict[str, str]:
    t = find_templates(text, names)
    if not t:
        return {}
    _, _, named = split_params(t[0][1])
    return named
