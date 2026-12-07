"""Country table for RSF27: FIFA trigram, Portuguese name, simplified vector flag.

Flags are *simplified provisional drawings* described with a few primitives
(stripes, rect, circle, star, crescent, cross, saltire, tri, diamond) in
normalised coordinates, rendered procedurally by the game (FlagRenderer).
"""

def S(dir_, colors, weights=None):
    d = {"t": "stripes", "dir": dir_, "colors": colors}
    if weights:
        d["weights"] = weights
    return d

def R(x, y, w, h, c): return {"t": "rect", "x": x, "y": y, "w": w, "h": h, "c": c}
def C(cx, cy, r, c): return {"t": "circle", "cx": cx, "cy": cy, "r": r, "c": c}
def ST(cx, cy, r, c): return {"t": "star", "cx": cx, "cy": cy, "r": r, "c": c}
def CR(cx, cy, r, c, bg, dx=0.25): return {"t": "crescent", "cx": cx, "cy": cy, "r": r, "c": c, "bg": bg, "dx": dx}
def X(c, t, cx=0.5, cy=0.5, box=None):
    """Cross centred at (cx, cy); bars span the whole flag or only `box` = [x, y, w, h].
    Bar thickness `t` is relative to the flag height."""
    d = {"t": "cross", "c": c, "w": t, "cx": cx, "cy": cy}
    if box:
        d["box"] = list(box)
    return d
def SA(c, t, box=None):
    """Diagonal cross from the corners of the flag (or of `box`)."""
    d = {"t": "saltire", "c": c, "w": t}
    if box:
        d["box"] = list(box)
    return d
def T(pts, c): return {"t": "tri", "pts": pts, "c": c}
def D(cx, cy, w, h, c): return {"t": "diamond", "cx": cx, "cy": cy, "w": w, "h": h, "c": c}

CANTON = (0, 0, 0.5, 0.5)
UNION_CANTON = [R(0, 0, 0.5, 0.5, "#012169"), SA("#FFFFFF", 0.06, CANTON), X("#FFFFFF", 0.1, 0.25, 0.25, CANTON), X("#C8102E", 0.06, 0.25, 0.25, CANTON)]

# code, Portuguese name, aliases (English names used by sources), flag primitives
COUNTRIES = [
    ("ALB", "Albânia", ["Albania"], [S("h", ["#E41E20"]), D(0.5, 0.5, 0.22, 0.45, "#000000")]),
    ("ALG", "Argélia", ["Algeria"], [S("v", ["#006233", "#FFFFFF"]), CR(0.5, 0.5, 0.26, "#D21034", None, 0.22), ST(0.56, 0.5, 0.11, "#D21034")]),
    ("ANG", "Angola", ["Angola"], [S("h", ["#CC092F", "#000000"]), ST(0.5, 0.5, 0.16, "#FFCB00")]),
    ("ARG", "Argentina", ["Argentina"], [S("h", ["#74ACDF", "#FFFFFF", "#74ACDF"]), C(0.5, 0.5, 0.1, "#F6B40E")]),
    ("AUS", "Austrália", ["Australia"], [S("h", ["#012169"])] + UNION_CANTON + [ST(0.25, 0.75, 0.12, "#FFFFFF"), ST(0.75, 0.3, 0.07, "#FFFFFF"), ST(0.85, 0.55, 0.07, "#FFFFFF"), ST(0.7, 0.8, 0.07, "#FFFFFF")]),
    ("AUT", "Áustria", ["Austria"], [S("h", ["#C8102E", "#FFFFFF", "#C8102E"])]),
    ("BEL", "Bélgica", ["Belgium"], [S("v", ["#000000", "#FDDA24", "#EF3340"])]),
    ("BFA", "Burkina Faso", ["Burkina Faso"], [S("h", ["#EF2B2D", "#009E49"]), ST(0.5, 0.5, 0.17, "#FCD116")]),
    ("BIH", "Bósnia e Herzegovina", ["Bosnia and Herzegovina"], [S("h", ["#002395"]), T([0.3, 0, 0.75, 0, 0.75, 1], "#FECB00"), ST(0.28, 0.1, 0.05, "#FFFFFF"), ST(0.4, 0.35, 0.05, "#FFFFFF"), ST(0.52, 0.6, 0.05, "#FFFFFF"), ST(0.64, 0.85, 0.05, "#FFFFFF")]),
    ("BOL", "Bolívia", ["Bolivia"], [S("h", ["#D52B1E", "#F9E300", "#007934"])]),
    ("BRA", "Brasil", ["Brazil"], [S("h", ["#009C3B"]), D(0.5, 0.5, 0.84, 0.76, "#FFDF00"), C(0.5, 0.5, 0.2, "#002776")]),
    ("BUL", "Bulgária", ["Bulgaria"], [S("h", ["#FFFFFF", "#00966E", "#D62612"])]),
    ("CAN", "Canadá", ["Canada"], [S("v", ["#D80621", "#FFFFFF", "#D80621"], [1, 2, 1]), ST(0.5, 0.5, 0.2, "#D80621")]),
    ("CHI", "Chile", ["Chile"], [S("h", ["#FFFFFF", "#D52B1E"]), R(0, 0, 0.333, 0.5, "#0039A6"), ST(0.1665, 0.25, 0.11, "#FFFFFF")]),
    ("CIV", "Costa do Marfim", ["Ivory Coast", "Côte d'Ivoire"], [S("v", ["#F77F00", "#FFFFFF", "#009E60"])]),
    ("CMR", "Camarões", ["Cameroon"], [S("v", ["#007A5E", "#CE1126", "#FCD116"]), ST(0.5, 0.5, 0.13, "#FCD116")]),
    ("COD", "RD Congo", ["DR Congo", "Democratic Republic of the Congo"], [S("h", ["#007FFF"]), T([0, 0.85, 0.85, 0, 1, 0], "#F7D618"), T([0, 1, 0, 0.85, 1, 0.15], "#F7D618"), T([0, 0.92, 0.92, 0, 1, 0.08], "#CE1021"), T([0, 1, 0.08, 1, 1, 0.08], "#CE1021"), ST(0.15, 0.2, 0.12, "#F7D618")]),
    ("COL", "Colômbia", ["Colombia"], [S("h", ["#FCD116", "#003893", "#CE1126"], [2, 1, 1])]),
    ("CPV", "Cabo Verde", ["Cape Verde"], [S("h", ["#003893", "#FFFFFF", "#CF2027", "#FFFFFF", "#003893"], [6, 1, 1, 1, 3]), C(0.38, 0.62, 0.17, "#F7D116"), C(0.38, 0.62, 0.12, "#003893")]),
    ("CRO", "Croácia", ["Croatia"], [S("h", ["#FF0000", "#FFFFFF", "#171796"]), R(0.42, 0.3, 0.16, 0.36, "#FFFFFF"), R(0.42, 0.3, 0.053, 0.09, "#FF0000"), R(0.526, 0.3, 0.053, 0.09, "#FF0000"), R(0.473, 0.39, 0.053, 0.09, "#FF0000"), R(0.42, 0.48, 0.053, 0.09, "#FF0000"), R(0.526, 0.48, 0.053, 0.09, "#FF0000"), R(0.473, 0.57, 0.053, 0.09, "#FF0000")]),
    ("CZE", "República Tcheca", ["Czech Republic", "Czechia"], [S("h", ["#FFFFFF", "#D7141A"]), T([0, 0, 0.5, 0.5, 0, 1], "#11457E")]),
    ("DEN", "Dinamarca", ["Denmark"], [S("h", ["#C8102E"]), X("#FFFFFF", 0.14, 0.37)]),
    ("DOM", "República Dominicana", ["Dominican Republic"], [R(0, 0, 0.5, 0.5, "#002D62"), R(0.5, 0, 0.5, 0.5, "#CE1126"), R(0, 0.5, 0.5, 0.5, "#CE1126"), R(0.5, 0.5, 0.5, 0.5, "#002D62"), X("#FFFFFF", 0.14)]),
    ("ECU", "Equador", ["Ecuador"], [S("h", ["#FFDD00", "#034EA2", "#ED1C24"], [2, 1, 1]), C(0.5, 0.5, 0.12, "#7A5C2E")]),
    ("EGY", "Egito", ["Egypt"], [S("h", ["#CE1126", "#FFFFFF", "#000000"]), C(0.5, 0.5, 0.09, "#C09300")]),
    ("ENG", "Inglaterra", ["England"], [S("h", ["#FFFFFF"]), X("#CE1124", 0.2)]),
    ("ESP", "Espanha", ["Spain"], [S("h", ["#AA151B", "#F1BF00", "#AA151B"], [1, 2, 1])]),
    ("FIN", "Finlândia", ["Finland"], [S("h", ["#FFFFFF"]), X("#002F6C", 0.27, 0.36)]),
    ("FRA", "França", ["France"], [S("v", ["#0055A4", "#FFFFFF", "#EF4135"])]),
    ("GAB", "Gabão", ["Gabon"], [S("h", ["#009E60", "#FCD116", "#3A75C4"])]),
    ("GAM", "Gâmbia", ["Gambia", "The Gambia"], [S("h", ["#CE1126", "#FFFFFF", "#0C1C8C", "#FFFFFF", "#3A7728"], [6, 1, 4, 1, 6])]),
    ("GEO", "Geórgia", ["Georgia"], [S("h", ["#FFFFFF"]), X("#FF0000", 0.2), X("#FF0000", 0.05, 0.2, 0.2, (0.13, 0.09, 0.14, 0.22)), X("#FF0000", 0.05, 0.8, 0.2, (0.73, 0.09, 0.14, 0.22)), X("#FF0000", 0.05, 0.2, 0.8, (0.13, 0.69, 0.14, 0.22)), X("#FF0000", 0.05, 0.8, 0.8, (0.73, 0.69, 0.14, 0.22))]),
    ("GER", "Alemanha", ["Germany"], [S("h", ["#000000", "#DD0000", "#FFCE00"])]),
    ("GHA", "Gana", ["Ghana"], [S("h", ["#CE1126", "#FCD116", "#006B3F"]), ST(0.5, 0.5, 0.16, "#000000")]),
    ("GLP", "Guadalupe", ["Guadeloupe"], [S("h", ["#000000", "#2E8B57"], [3, 1]), C(0.5, 0.38, 0.17, "#FFD700")]),
    ("GNB", "Guiné-Bissau", ["Guinea-Bissau"], [S("h", ["#FCD116", "#009E49"]), R(0, 0, 0.33, 1, "#CE1126"), ST(0.165, 0.5, 0.13, "#000000")]),
    ("GRE", "Grécia", ["Greece"], [S("h", ["#0D5EAF", "#FFFFFF"] * 4 + ["#0D5EAF"]), R(0, 0, 0.37, 0.555, "#0D5EAF"), R(0, 0.222, 0.37, 0.111, "#FFFFFF"), R(0.1295, 0, 0.111, 0.555, "#FFFFFF")]),
    ("GUI", "Guiné", ["Guinea"], [S("v", ["#CE1126", "#FCD116", "#009460"])]),
    ("HAI", "Haiti", ["Haiti"], [S("h", ["#00209F", "#D21034"]), R(0.38, 0.33, 0.24, 0.34, "#FFFFFF")]),
    ("HUN", "Hungria", ["Hungary"], [S("h", ["#CE2939", "#FFFFFF", "#477050"])]),
    ("IDN", "Indonésia", ["Indonesia"], [S("h", ["#FF0000", "#FFFFFF"])]),
    ("IRL", "Irlanda", ["Republic of Ireland", "Ireland"], [S("v", ["#169B62", "#FFFFFF", "#FF883E"])]),
    ("ISL", "Islândia", ["Iceland"], [S("h", ["#02529C"]), X("#FFFFFF", 0.22, 0.36), X("#DC1E35", 0.11, 0.36)]),
    ("ISR", "Israel", ["Israel"], [S("h", ["#FFFFFF", "#0038B8", "#FFFFFF", "#FFFFFF", "#FFFFFF", "#0038B8", "#FFFFFF"], [1, 1, 1, 2, 1, 1, 1]), ST(0.5, 0.5, 0.14, "#0038B8")]),
    ("ITA", "Itália", ["Italy"], [S("v", ["#009246", "#FFFFFF", "#CE2B37"])]),
    ("JAM", "Jamaica", ["Jamaica"], [S("h", ["#009B3A"]), T([0, 0, 0.5, 0.5, 0, 1], "#000000"), T([1, 0, 0.5, 0.5, 1, 1], "#000000"), SA("#FED100", 0.12)]),
    ("JPN", "Japão", ["Japan"], [S("h", ["#FFFFFF"]), C(0.5, 0.5, 0.3, "#BC002D")]),
    ("KEN", "Quênia", ["Kenya"], [S("h", ["#000000", "#FFFFFF", "#BB0000", "#FFFFFF", "#006600"], [6, 1, 6, 1, 6]), D(0.5, 0.5, 0.16, 0.7, "#BB0000")]),
    ("KOR", "Coreia do Sul", ["South Korea", "Korea Republic"], [S("h", ["#FFFFFF"]), C(0.5, 0.5, 0.25, "#CD2E3A"), R(0.25, 0.5, 0.5, 0.25, "#FFFFFF"), C(0.5, 0.5, 0.25, "#0047A0"), {"t": "halfcircle", "cx": 0.5, "cy": 0.5, "r": 0.25, "c": "#CD2E3A"}]),
    ("MAR", "Marrocos", ["Morocco"], [S("h", ["#C1272D"]), ST(0.5, 0.5, 0.22, "#006233"), ST(0.5, 0.5, 0.13, "#C1272D")]),
    ("MEX", "México", ["Mexico"], [S("v", ["#006847", "#FFFFFF", "#CE1126"]), C(0.5, 0.5, 0.13, "#8C6239")]),
    ("MKD", "Macedônia do Norte", ["North Macedonia"], [S("h", ["#D20000"]), SA("#FFE600", 0.12), X("#FFE600", 0.14), C(0.5, 0.5, 0.2, "#D20000"), C(0.5, 0.5, 0.15, "#FFE600")]),
    ("MLI", "Mali", ["Mali"], [S("v", ["#14B53A", "#FCD116", "#CE1126"])]),
    ("MOZ", "Moçambique", ["Mozambique"], [S("h", ["#007168", "#FFFFFF", "#000000", "#FFFFFF", "#FCE100"], [6, 1, 6, 1, 6]), T([0, 0, 0.45, 0.5, 0, 1], "#D21034"), ST(0.15, 0.5, 0.14, "#FCE100")]),
    ("MTN", "Mauritânia", ["Mauritania"], [S("h", ["#D01C1F", "#00A95C", "#D01C1F"], [1, 6, 1]), CR(0.5, 0.56, 0.24, "#FFD700", None, -0.25), ST(0.5, 0.34, 0.09, "#FFD700")]),
    ("NED", "Holanda", ["Netherlands"], [S("h", ["#AE1C28", "#FFFFFF", "#21468B"])]),
    ("NGA", "Nigéria", ["Nigeria"], [S("v", ["#008751", "#FFFFFF", "#008751"])]),
    ("NIR", "Irlanda do Norte", ["Northern Ireland"], [S("h", ["#FFFFFF"]), X("#CC0000", 0.2), C(0.5, 0.5, 0.12, "#FFFFFF"), C(0.5, 0.5, 0.08, "#CC0000")]),
    ("NOR", "Noruega", ["Norway"], [S("h", ["#BA0C2F"]), X("#FFFFFF", 0.25, 0.36), X("#00205B", 0.12, 0.36)]),
    ("NZL", "Nova Zelândia", ["New Zealand"], [S("h", ["#012169"])] + UNION_CANTON + [ST(0.75, 0.25, 0.08, "#C8102E"), ST(0.85, 0.5, 0.08, "#C8102E"), ST(0.7, 0.5, 0.07, "#C8102E"), ST(0.75, 0.8, 0.08, "#C8102E")]),
    ("PAN", "Panamá", ["Panama"], [R(0, 0, 0.5, 0.5, "#FFFFFF"), R(0.5, 0, 0.5, 0.5, "#DA121A"), R(0, 0.5, 0.5, 0.5, "#072357"), R(0.5, 0.5, 0.5, 0.5, "#FFFFFF"), ST(0.25, 0.25, 0.12, "#072357"), ST(0.75, 0.75, 0.12, "#DA121A")]),
    ("PAR", "Paraguai", ["Paraguay"], [S("h", ["#D52B1E", "#FFFFFF", "#0038A8"]), C(0.5, 0.5, 0.1, "#2E7D32"), C(0.5, 0.5, 0.07, "#FFFFFF")]),
    ("PER", "Peru", ["Peru"], [S("v", ["#D91023", "#FFFFFF", "#D91023"])]),
    ("POL", "Polônia", ["Poland"], [S("h", ["#FFFFFF", "#DC143C"])]),
    ("POR", "Portugal", ["Portugal"], [S("v", ["#006600", "#FF0000"], [2, 3]), C(0.4, 0.5, 0.2, "#FFE900"), C(0.4, 0.5, 0.13, "#FF0000"), C(0.4, 0.5, 0.09, "#FFFFFF")]),
    ("ROU", "Romênia", ["Romania"], [S("v", ["#002B7F", "#FCD116", "#CE1126"])]),
    ("RUS", "Rússia", ["Russia"], [S("h", ["#FFFFFF", "#0039A6", "#D52B1E"])]),
    ("SCO", "Escócia", ["Scotland"], [S("h", ["#005EB8"]), SA("#FFFFFF", 0.14)]),
    ("SEN", "Senegal", ["Senegal"], [S("v", ["#00853F", "#FDEF42", "#E31B23"]), ST(0.5, 0.5, 0.14, "#00853F")]),
    ("SRB", "Sérvia", ["Serbia", "SER"], [S("h", ["#C6363C", "#0C4076", "#FFFFFF"]), C(0.35, 0.45, 0.14, "#C6363C")]),
    ("SUI", "Suíça", ["Switzerland"], [S("h", ["#DA291C"]), R(0.425, 0.2, 0.15, 0.6, "#FFFFFF"), R(0.3, 0.4, 0.4, 0.2, "#FFFFFF")]),
    ("SVK", "Eslováquia", ["Slovakia"], [S("h", ["#FFFFFF", "#0B4EA2", "#EE1C25"]), R(0.22, 0.22, 0.16, 0.48, "#EE1C25"), X("#FFFFFF", 0.05, 0.3, 0.42, (0.25, 0.27, 0.10, 0.36))]),
    ("SVN", "Eslovênia", ["Slovenia"], [S("h", ["#FFFFFF", "#005DA4", "#ED1C24"]), R(0.22, 0.15, 0.14, 0.32, "#005DA4")]),
    ("SWE", "Suécia", ["Sweden"], [S("h", ["#006AA7"]), X("#FECC02", 0.2, 0.36)]),
    ("TOG", "Togo", ["Togo"], [S("h", ["#006A4E", "#FFCE00"] * 2 + ["#006A4E"]), R(0, 0, 0.4, 0.6, "#D21034"), ST(0.2, 0.3, 0.17, "#FFFFFF")]),
    ("TUR", "Turquia", ["Turkey", "Türkiye"], [S("h", ["#E30A17"]), CR(0.38, 0.5, 0.25, "#FFFFFF", None, 0.25), ST(0.58, 0.5, 0.1, "#FFFFFF")]),
    ("UKR", "Ucrânia", ["Ukraine"], [S("h", ["#0057B7", "#FFD700"])]),
    ("URU", "Uruguai", ["Uruguay"], [S("h", ["#FFFFFF", "#0038A8"] * 4 + ["#FFFFFF"]), R(0, 0, 0.36, 0.555, "#FFFFFF"), C(0.18, 0.277, 0.14, "#FCD116")]),
    ("USA", "Estados Unidos", ["United States", "USA"], [S("h", ["#B22234", "#FFFFFF"] * 6 + ["#B22234"]), R(0, 0, 0.4, 0.54, "#3C3B6E"), ST(0.1, 0.13, 0.05, "#FFFFFF"), ST(0.2, 0.13, 0.05, "#FFFFFF"), ST(0.3, 0.13, 0.05, "#FFFFFF"), ST(0.15, 0.27, 0.05, "#FFFFFF"), ST(0.25, 0.27, 0.05, "#FFFFFF"), ST(0.1, 0.41, 0.05, "#FFFFFF"), ST(0.2, 0.41, 0.05, "#FFFFFF"), ST(0.3, 0.41, 0.05, "#FFFFFF")]),
    ("UZB", "Uzbequistão", ["Uzbekistan"], [S("h", ["#0099B5", "#CE1126", "#FFFFFF", "#CE1126", "#1EB53A"], [10, 1, 10, 1, 10]), CR(0.15, 0.17, 0.13, "#FFFFFF", None, 0.25)]),
    ("VEN", "Venezuela", ["Venezuela"], [S("h", ["#FFCC00", "#00247D", "#CF142B"]), ST(0.35, 0.55, 0.04, "#FFFFFF"), ST(0.42, 0.45, 0.04, "#FFFFFF"), ST(0.5, 0.42, 0.04, "#FFFFFF"), ST(0.58, 0.45, 0.04, "#FFFFFF"), ST(0.65, 0.55, 0.04, "#FFFFFF")]),
    ("WAL", "País de Gales", ["Wales"], [S("h", ["#FFFFFF", "#00B140"]), D(0.5, 0.5, 0.42, 0.5, "#C8102E")]),
    # Extra nations available in the editors
    ("KSA", "Arábia Saudita", ["Saudi Arabia"], [S("h", ["#006C35"]), R(0.25, 0.6, 0.5, 0.06, "#FFFFFF")]),
    ("QAT", "Catar", ["Qatar"], [S("v", ["#FFFFFF", "#8A1538"], [1, 2])]),
    ("IRN", "Irã", ["Iran"], [S("h", ["#239F40", "#FFFFFF", "#DA0000"]), C(0.5, 0.5, 0.08, "#DA0000")]),
    ("TUN", "Tunísia", ["Tunisia"], [S("h", ["#E70013"]), C(0.5, 0.5, 0.25, "#FFFFFF"), CR(0.5, 0.5, 0.18, "#E70013", "#FFFFFF", 0.25)]),
    ("CRC", "Costa Rica", ["Costa Rica"], [S("h", ["#002B7F", "#FFFFFF", "#CE1126", "#FFFFFF", "#002B7F"], [1, 1, 2, 1, 1])]),
    ("HON", "Honduras", ["Honduras"], [S("h", ["#0073CF", "#FFFFFF", "#0073CF"]), ST(0.5, 0.5, 0.06, "#0073CF")]),
    ("CHN", "China", ["China"], [S("h", ["#EE1C25"]), ST(0.17, 0.25, 0.15, "#FFFF00")]),
    ("RSA", "África do Sul", ["South Africa"], [S("h", ["#E03C31", "#FFFFFF", "#007749", "#FFFFFF", "#001489"], [5, 1, 4, 1, 5]), T([0, 0, 0.42, 0.5, 0, 1], "#FFB81C"), T([0, 0.08, 0.34, 0.5, 0, 0.92], "#000000")]),
    ("CUB", "Cuba", ["Cuba"], [S("h", ["#002A8F", "#FFFFFF"] * 2 + ["#002A8F"]), T([0, 0, 0.45, 0.5, 0, 1], "#CF142B"), ST(0.15, 0.5, 0.13, "#FFFFFF")]),
    ("GUA", "Guatemala", ["Guatemala"], [S("v", ["#4997D0", "#FFFFFF", "#4997D0"])]),
    ("SLV", "El Salvador", ["El Salvador"], [S("h", ["#0F47AF", "#FFFFFF", "#0F47AF"])]),
    ("MNE", "Montenegro", ["Montenegro"], [S("h", ["#C40308"]), C(0.5, 0.5, 0.2, "#D4AF37")]),
    ("LUX", "Luxemburgo", ["Luxembourg"], [S("h", ["#ED2939", "#FFFFFF", "#00A1DE"])]),
    ("ARM", "Armênia", ["Armenia"], [S("h", ["#D90012", "#0033A0", "#F2A800"])]),
    ("IND", "Índia", ["India"], [S("h", ["#FF9933", "#FFFFFF", "#138808"]), C(0.5, 0.5, 0.11, "#000080"), C(0.5, 0.5, 0.08, "#FFFFFF")]),
    ("CGO", "Congo", ["Congo", "Republic of the Congo"], [S("h", ["#009543"]), T([1, 0, 1, 1, 0, 1], "#DC241F"), T([0.35, 1, 1, 0.35, 1, 0.55], "#FBDE4A")]),
    ("BEN", "Benin", ["Benin"], [S("h", ["#FCD116", "#E8112D"]), R(0, 0, 0.4, 1, "#008751")]),
    ("ZAM", "Zâmbia", ["Zambia"], [S("h", ["#198A00"]), R(0.7, 0.45, 0.1, 0.55, "#DE2010"), R(0.8, 0.45, 0.1, 0.55, "#000000"), R(0.9, 0.45, 0.1, 0.55, "#EF7D00")]),
    ("SUR", "Suriname", ["Suriname"], [S("h", ["#377E3F", "#FFFFFF", "#B40A2D", "#FFFFFF", "#377E3F"], [2, 1, 4, 1, 2]), ST(0.5, 0.5, 0.15, "#ECC81D")]),
    ("CUW", "Curaçao", ["Curaçao"], [S("h", ["#002B7F", "#F9E814", "#002B7F"], [5, 1, 2]), ST(0.13, 0.2, 0.07, "#FFFFFF"), ST(0.25, 0.32, 0.09, "#FFFFFF")]),
    ("ZZZ", "Indefinido", ["Unknown"], [S("h", ["#3A4256"]), C(0.5, 0.5, 0.18, "#7C879E")]),
]


def by_alias() -> dict:
    out = {}
    for code, name, aliases, _ in COUNTRIES:
        out[code] = code
        out[name.upper()] = code
        for a in aliases:
            out[a.upper()] = code
    return out


def to_json() -> list:
    return [{"code": code, "name": name, "flag": flag} for code, name, _, flag in COUNTRIES]
