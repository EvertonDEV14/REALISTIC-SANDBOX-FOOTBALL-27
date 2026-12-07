"""RSF27 rating model (single source of truth, exported to data/rules/rating_model.json).

Overall (1-99) is a position-weighted sum of 28 detailed attributes. The six
headline attributes (Ritmo, Finalização, Passe, Drible, Defesa, Físico) are
weighted averages of their attribute groups. Weights are RSF27's own design.
"""

DETAIL_ATTRIBUTES = [
    # key, Portuguese label, group
    ("acceleration", "Aceleração", "pace"),
    ("sprintSpeed", "Velocidade", "pace"),
    ("positioning", "Posicionamento ofensivo", "shooting"),
    ("finishing", "Finalização", "shooting"),
    ("shotPower", "Força do chute", "shooting"),
    ("longShots", "Chute de longe", "shooting"),
    ("vision", "Visão de jogo", "passing"),
    ("crossing", "Cruzamento", "passing"),
    ("shortPassing", "Passe curto", "passing"),
    ("longPassing", "Passe longo", "passing"),
    ("agility", "Agilidade", "dribbling"),
    ("reactions", "Reação", "dribbling"),
    ("ballControl", "Controle de bola", "dribbling"),
    ("dribbling", "Drible", "dribbling"),
    ("composure", "Compostura", "dribbling"),
    ("interceptions", "Interceptação", "defending"),
    ("heading", "Cabeceio", "defending"),
    ("marking", "Marcação", "defending"),
    ("tackling", "Desarme", "defending"),
    ("jumping", "Impulsão", "physical"),
    ("stamina", "Fôlego", "physical"),
    ("strength", "Força", "physical"),
    ("aggression", "Agressividade", "physical"),
    ("gkDiving", "Elasticidade", "goalkeeping"),
    ("gkHandling", "Manejo", "goalkeeping"),
    ("gkKicking", "Reposição", "goalkeeping"),
    ("gkReflexes", "Reflexos", "goalkeeping"),
    ("gkPositioning", "Posicionamento (GOL)", "goalkeeping"),
]

FACE_STATS = {
    "pace": {"label": "Ritmo", "short": "RIT", "weights": {"acceleration": 0.45, "sprintSpeed": 0.55}},
    "shooting": {"label": "Finalização", "short": "FIN", "weights": {"positioning": 0.20, "finishing": 0.45, "shotPower": 0.20, "longShots": 0.15}},
    "passing": {"label": "Passe", "short": "PAS", "weights": {"vision": 0.25, "crossing": 0.20, "shortPassing": 0.35, "longPassing": 0.20}},
    "dribbling": {"label": "Drible", "short": "DRI", "weights": {"agility": 0.15, "reactions": 0.10, "ballControl": 0.30, "dribbling": 0.35, "composure": 0.10}},
    "defending": {"label": "Defesa", "short": "DEF", "weights": {"interceptions": 0.25, "heading": 0.10, "marking": 0.30, "tackling": 0.35}},
    "physical": {"label": "Físico", "short": "FÍS", "weights": {"jumping": 0.10, "stamina": 0.25, "strength": 0.45, "aggression": 0.20}},
}

GK_FACE_STATS = {
    "diving": {"label": "Elasticidade", "short": "ELA", "weights": {"gkDiving": 1.0}},
    "handling": {"label": "Manejo", "short": "MAN", "weights": {"gkHandling": 1.0}},
    "kicking": {"label": "Reposição", "short": "REP", "weights": {"gkKicking": 1.0}},
    "reflexes": {"label": "Reflexos", "short": "REF", "weights": {"gkReflexes": 1.0}},
    "speed": {"label": "Velocidade", "short": "VEL", "weights": {"acceleration": 0.5, "sprintSpeed": 0.5}},
    "gkPositioning": {"label": "Posicionamento", "short": "POS", "weights": {"gkPositioning": 1.0}},
}

POSITIONS = {
    # code: (pt-BR abbreviation, pt-BR name, line, weights)
    "GK": ("GOL", "Goleiro", "goalkeeper", {"gkDiving": .21, "gkHandling": .21, "gkKicking": .05, "gkReflexes": .23, "gkPositioning": .21, "reactions": .09}),
    "CB": ("ZAG", "Zagueiro", "defense", {"marking": .16, "tackling": .17, "interceptions": .13, "heading": .11, "strength": .11, "reactions": .07, "jumping": .05, "aggression": .06, "shortPassing": .05, "ballControl": .04, "sprintSpeed": .03, "composure": .02}),
    "RB": ("LD", "Lateral-direito", "defense", {"tackling": .13, "marking": .10, "interceptions": .11, "crossing": .10, "sprintSpeed": .09, "acceleration": .06, "stamina": .09, "shortPassing": .08, "reactions": .07, "ballControl": .07, "heading": .04, "dribbling": .06}),
    "LB": ("LE", "Lateral-esquerdo", "defense", {"tackling": .13, "marking": .10, "interceptions": .11, "crossing": .10, "sprintSpeed": .09, "acceleration": .06, "stamina": .09, "shortPassing": .08, "reactions": .07, "ballControl": .07, "heading": .04, "dribbling": .06}),
    "RWB": ("ALD", "Ala direito", "defense", {"crossing": .13, "stamina": .11, "sprintSpeed": .09, "acceleration": .06, "dribbling": .09, "ballControl": .08, "shortPassing": .10, "tackling": .10, "interceptions": .09, "marking": .07, "reactions": .08}),
    "LWB": ("ALE", "Ala esquerdo", "defense", {"crossing": .13, "stamina": .11, "sprintSpeed": .09, "acceleration": .06, "dribbling": .09, "ballControl": .08, "shortPassing": .10, "tackling": .10, "interceptions": .09, "marking": .07, "reactions": .08}),
    "CDM": ("VOL", "Volante", "midfield", {"interceptions": .14, "marking": .10, "tackling": .14, "shortPassing": .14, "longPassing": .10, "ballControl": .08, "reactions": .07, "strength": .07, "stamina": .06, "aggression": .05, "vision": .05}),
    "CM": ("MC", "Meio-campista", "midfield", {"shortPassing": .17, "longPassing": .13, "vision": .13, "ballControl": .14, "reactions": .08, "dribbling": .07, "stamina": .06, "interceptions": .05, "composure": .07, "longShots": .05, "tackling": .05}),
    "CAM": ("MEI", "Meia ofensivo", "midfield", {"shortPassing": .16, "vision": .14, "ballControl": .15, "dribbling": .13, "positioning": .08, "reactions": .07, "finishing": .07, "longShots": .06, "agility": .05, "composure": .05, "acceleration": .04}),
    "RM": ("MD", "Meia direita", "midfield", {"crossing": .12, "dribbling": .14, "ballControl": .13, "shortPassing": .12, "vision": .07, "longPassing": .04, "acceleration": .07, "sprintSpeed": .07, "stamina": .06, "reactions": .07, "positioning": .06, "finishing": .05}),
    "LM": ("ME", "Meia esquerda", "midfield", {"crossing": .12, "dribbling": .14, "ballControl": .13, "shortPassing": .12, "vision": .07, "longPassing": .04, "acceleration": .07, "sprintSpeed": .07, "stamina": .06, "reactions": .07, "positioning": .06, "finishing": .05}),
    "RW": ("PD", "Ponta direita", "attack", {"crossing": .09, "dribbling": .16, "ballControl": .14, "finishing": .10, "positioning": .08, "shortPassing": .09, "vision": .06, "acceleration": .08, "sprintSpeed": .07, "agility": .05, "reactions": .06, "longShots": .02}),
    "LW": ("PE", "Ponta esquerda", "attack", {"crossing": .09, "dribbling": .16, "ballControl": .14, "finishing": .10, "positioning": .08, "shortPassing": .09, "vision": .06, "acceleration": .08, "sprintSpeed": .07, "agility": .05, "reactions": .06, "longShots": .02}),
    "ST": ("ATA", "Atacante", "attack", {"finishing": .18, "positioning": .13, "shotPower": .10, "heading": .10, "ballControl": .10, "dribbling": .07, "reactions": .08, "acceleration": .05, "sprintSpeed": .06, "strength": .05, "composure": .04, "longShots": .04}),
}

RATING_BANDS = [
    (90, 99, "Excepcional"), (85, 89, "Nível mundial"), (80, 84, "Alto nível"), (75, 79, "Muito bom"),
    (70, 74, "Bom"), (60, 69, "Intermediário"), (50, 59, "Em desenvolvimento"), (1, 49, "Iniciante"),
]

ATTR_KEYS = [a[0] for a in DETAIL_ATTRIBUTES]


def weighted(attrs: dict, weights: dict) -> int:
    """Exact integer rounding shared with the game (src/players/RatingModel.cpp):
    weights are hundredths, result = (sum(w100 * attr) + 50) // 100, clamped to 1..99."""
    total = sum(round(wt * 100) * attrs[k] for k, wt in weights.items())
    return max(1, min(99, (total + 50) // 100))


def overall(attrs: dict, pos: str) -> int:
    return weighted(attrs, POSITIONS[pos][3])


def face(attrs: dict, key: str) -> int:
    return weighted(attrs, FACE_STATS[key]["weights"])


def to_json() -> dict:
    for code, (_, _, _, w) in POSITIONS.items():
        assert abs(sum(w.values()) - 1.0) < 1e-6, (code, sum(w.values()))
    for key, f in list(FACE_STATS.items()) + list(GK_FACE_STATS.items()):
        assert abs(sum(f["weights"].values()) - 1.0) < 1e-6, key
    return {
        "schemaVersion": 1,
        "description": "Modelo de avaliação RSF27: overall 1-99 calculado a partir de 28 atributos detalhados com pesos por posição. Cálculo exato: pesos em centésimos, resultado = (soma(peso*100 * atributo) + 50) div 100, limitado a 1..99.",
        "attributes": [{"key": k, "label": l, "group": g} for k, l, g in DETAIL_ATTRIBUTES],
        "faceStats": [{"key": k, "label": v["label"], "short": v["short"], "weights": v["weights"]} for k, v in FACE_STATS.items()],
        "goalkeeperFaceStats": [{"key": k, "label": v["label"], "short": v["short"], "weights": v["weights"]} for k, v in GK_FACE_STATS.items()],
        "positions": [{"code": c, "short": s, "name": n, "line": line, "weights": w} for c, (s, n, line, w) in POSITIONS.items()],
        "bands": [{"min": a, "max": b, "label": l} for a, b, l in RATING_BANDS],
    }
