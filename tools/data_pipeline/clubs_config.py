"""Static configuration of the clubs bundled with RSF27 Stage 1.

Participants were verified on 2026-12-07 against the English Wikipedia season
articles "2026 Campeonato Brasileiro Série A", "2026–27 Premier League" and
"2026–27 La Liga" (team lists, promotion/relegation and stadium tables).

`strength` is an RSF27-internal estimate (NOT an official or third-party
rating) used only to anchor the approximate player-rating model.
"""

LEAGUES = [
    {
        "id": "bra-serie-a",
        "name": "Campeonato Brasileiro Série A",
        "shortName": "Brasileirão",
        "country": "BRA",
        "season": "2026",
        "seasonStart": "2026-01-28",
        "seasonEnd": "2026-12-02",
        "tier": 1,
        "format": "Pontos corridos, 38 rodadas",
        "wiki": "2026 Campeonato Brasileiro Série A",
        "promoted": ["bra-coritiba", "bra-athletico-pr", "bra-chapecoense", "bra-remo"],
        "relegatedLastSeason": ["Ceará", "Fortaleza", "Juventude", "Sport"],
        "colors": ["#0B8A3E", "#F2C200"],
    },
    {
        "id": "eng-premier-league",
        "name": "Premier League",
        "shortName": "Premier League",
        "country": "ENG",
        "season": "2026/27",
        "seasonStart": "2026-08-21",
        "seasonEnd": "2027-05-30",
        "tier": 1,
        "format": "Pontos corridos, 38 rodadas",
        "wiki": "2026–27 Premier League",
        "promoted": ["eng-coventry-city", "eng-ipswich-town", "eng-hull-city"],
        "relegatedLastSeason": ["West Ham United", "Burnley", "Wolverhampton Wanderers"],
        "colors": ["#3D195B", "#00FF85"],
    },
    {
        "id": "esp-la-liga",
        "name": "La Liga",
        "shortName": "La Liga",
        "country": "ESP",
        "season": "2026/27",
        "seasonStart": "2026-08-15",
        "seasonEnd": "2027-05-30",
        "tier": 1,
        "format": "Pontos corridos, 38 rodadas",
        "wiki": "2026–27 La Liga",
        "promoted": ["esp-racing-santander", "esp-deportivo", "esp-malaga"],
        "relegatedLastSeason": ["Mallorca", "Girona", "Oviedo"],
        "colors": ["#FF4B44", "#1E1E3C"],
    },
]

# id, wiki title, display name, short (3 letters), city, region, stadium, capacity, strength
_BRA = [
    ("bra-athletico-pr", "Club Athletico Paranaense", "Athletico Paranaense", "CAP", "Curitiba", "Paraná", "Arena da Baixada", 42372, 71),
    ("bra-atletico-mg", "Clube Atlético Mineiro", "Atlético Mineiro", "CAM", "Belo Horizonte", "Minas Gerais", "Arena MRV", 44892, 75),
    ("bra-bahia", "Esporte Clube Bahia", "Bahia", "BAH", "Salvador", "Bahia", "Arena Fonte Nova", 50052, 74),
    ("bra-botafogo", "Botafogo FR", "Botafogo", "BOT", "Rio de Janeiro", "Rio de Janeiro", "Estádio Olímpico Nilton Santos", 44661, 76),
    ("bra-chapecoense", "Associação Chapecoense de Futebol", "Chapecoense", "CHA", "Chapecó", "Santa Catarina", "Arena Condá", 20089, 68),
    ("bra-corinthians", "SC Corinthians Paulista", "Corinthians", "COR", "São Paulo", "São Paulo", "Neo Química Arena", 47252, 74),
    ("bra-coritiba", "Coritiba Foot Ball Club", "Coritiba", "CFC", "Curitiba", "Paraná", "Estádio Couto Pereira", 40502, 70),
    ("bra-cruzeiro", "Cruzeiro EC", "Cruzeiro", "CRU", "Belo Horizonte", "Minas Gerais", "Mineirão", 66658, 76),
    ("bra-flamengo", "CR Flamengo", "Flamengo", "FLA", "Rio de Janeiro", "Rio de Janeiro", "Maracanã", 78838, 79),
    ("bra-fluminense", "Fluminense FC", "Fluminense", "FLU", "Rio de Janeiro", "Rio de Janeiro", "Maracanã", 78838, 75),
    ("bra-gremio", "Grêmio FBPA", "Grêmio", "GRE", "Porto Alegre", "Rio Grande do Sul", "Arena do Grêmio", 60540, 73),
    ("bra-internacional", "SC Internacional", "Internacional", "INT", "Porto Alegre", "Rio Grande do Sul", "Estádio Beira-Rio", 49055, 74),
    ("bra-mirassol", "Mirassol Futebol Clube", "Mirassol", "MIR", "Mirassol", "São Paulo", "Estádio José Maria de Campos Maia", 14534, 71),
    ("bra-palmeiras", "SE Palmeiras", "Palmeiras", "PAL", "São Paulo", "São Paulo", "Nubank Parque", 43713, 78),
    ("bra-bragantino", "Red Bull Bragantino", "Red Bull Bragantino", "RBB", "Bragança Paulista", "São Paulo", "Estádio Cícero de Souza Marques", 12000, 73),
    ("bra-remo", "Clube do Remo", "Remo", "REM", "Belém", "Pará", "Mangueirão", 53645, 68),
    ("bra-santos", "Santos FC", "Santos", "SAN", "Santos", "São Paulo", "Vila Belmiro", 16068, 73),
    ("bra-sao-paulo", "São Paulo FC", "São Paulo", "SAO", "São Paulo", "São Paulo", "MorumBIS", 66671, 74),
    ("bra-vasco", "CR Vasco da Gama", "Vasco da Gama", "VAS", "Rio de Janeiro", "Rio de Janeiro", "São Januário", 24584, 73),
    ("bra-vitoria", "Esporte Clube Vitória", "Vitória", "VIT", "Salvador", "Bahia", "Barradão", 30793, 70),
]

_ENG = [
    ("eng-arsenal", "Arsenal F.C.", "Arsenal", "ARS", "Londres", "Inglaterra", "Emirates Stadium", 60704, 85),
    ("eng-aston-villa", "Aston Villa F.C.", "Aston Villa", "AVL", "Birmingham", "Inglaterra", "Villa Park", 36887, 80),
    ("eng-bournemouth", "AFC Bournemouth", "Bournemouth", "BOU", "Bournemouth", "Inglaterra", "Dean Court", 12357, 77),
    ("eng-brentford", "Brentford F.C.", "Brentford", "BRE", "Londres", "Inglaterra", "Brentford Community Stadium", 17250, 77),
    ("eng-brighton", "Brighton & Hove Albion F.C.", "Brighton & Hove Albion", "BHA", "Falmer", "Inglaterra", "Falmer Stadium", 32176, 78),
    ("eng-chelsea", "Chelsea F.C.", "Chelsea", "CHE", "Londres", "Inglaterra", "Stamford Bridge", 40044, 83),
    ("eng-coventry-city", "Coventry City F.C.", "Coventry City", "COV", "Coventry", "Inglaterra", "Coventry Building Society Arena", 32609, 72),
    ("eng-crystal-palace", "Crystal Palace F.C.", "Crystal Palace", "CRY", "Londres", "Inglaterra", "Selhurst Park", 25194, 78),
    ("eng-everton", "Everton F.C.", "Everton", "EVE", "Liverpool", "Inglaterra", "Hill Dickinson Stadium", 52769, 77),
    ("eng-fulham", "Fulham F.C.", "Fulham", "FUL", "Londres", "Inglaterra", "Craven Cottage", 28107, 77),
    ("eng-hull-city", "Hull City A.F.C.", "Hull City", "HUL", "Kingston upon Hull", "Inglaterra", "MKM Stadium", 24983, 71),
    ("eng-ipswich-town", "Ipswich Town F.C.", "Ipswich Town", "IPS", "Ipswich", "Inglaterra", "Portman Road", 30056, 72),
    ("eng-leeds-united", "Leeds United F.C.", "Leeds United", "LEE", "Leeds", "Inglaterra", "Elland Road", 37633, 75),
    ("eng-liverpool", "Liverpool F.C.", "Liverpool", "LIV", "Liverpool", "Inglaterra", "Anfield", 61276, 85),
    ("eng-manchester-city", "Manchester City F.C.", "Manchester City", "MCI", "Manchester", "Inglaterra", "City of Manchester Stadium", 61038, 85),
    ("eng-manchester-united", "Manchester United F.C.", "Manchester United", "MUN", "Manchester", "Inglaterra", "Old Trafford", 74158, 80),
    ("eng-newcastle-united", "Newcastle United F.C.", "Newcastle United", "NEW", "Newcastle upon Tyne", "Inglaterra", "St James' Park", 52729, 81),
    ("eng-nottingham-forest", "Nottingham Forest F.C.", "Nottingham Forest", "NFO", "West Bridgford", "Inglaterra", "City Ground", 31212, 78),
    ("eng-sunderland", "Sunderland A.F.C.", "Sunderland", "SUN", "Sunderland", "Inglaterra", "Stadium of Light", 48095, 75),
    ("eng-tottenham", "Tottenham Hotspur F.C.", "Tottenham Hotspur", "TOT", "Londres", "Inglaterra", "Tottenham Hotspur Stadium", 62850, 80),
]

_ESP = [
    ("esp-alaves", "Deportivo Alavés", "Alavés", "ALA", "Vitoria-Gasteiz", "País Basco", "Mendizorrotza", 19840, 74),
    ("esp-athletic", "Athletic Bilbao", "Athletic Club", "ATH", "Bilbao", "País Basco", "San Mamés", 53289, 79),
    ("esp-atletico-madrid", "Atlético Madrid", "Atlético de Madrid", "ATM", "Madri", "Comunidade de Madri", "Metropolitano", 70813, 83),
    ("esp-barcelona", "FC Barcelona", "Barcelona", "BAR", "Barcelona", "Catalunha", "Camp Nou", 62652, 85),
    ("esp-celta", "RC Celta de Vigo", "Celta de Vigo", "CEL", "Vigo", "Galícia", "Balaídos", 24870, 77),
    ("esp-deportivo", "Deportivo de A Coruña", "Deportivo La Coruña", "DEP", "A Coruña", "Galícia", "Riazor", 32660, 72),
    ("esp-elche", "Elche CF", "Elche", "ELC", "Elche", "Comunidade Valenciana", "Estadio Martínez Valero", 31388, 74),
    ("esp-espanyol", "RCD Espanyol", "Espanyol", "ESP", "Cornellà de Llobregat", "Catalunha", "RCDE Stadium", 37776, 75),
    ("esp-getafe", "Getafe CF", "Getafe", "GET", "Getafe", "Comunidade de Madri", "Coliseum", 16500, 75),
    ("esp-levante", "Levante UD", "Levante", "LEV", "Valência", "Comunidade Valenciana", "Ciutat de València", 26354, 73),
    ("esp-malaga", "Málaga CF", "Málaga", "MAL", "Málaga", "Andaluzia", "La Rosaleda", 30044, 71),
    ("esp-osasuna", "CA Osasuna", "Osasuna", "OSA", "Pamplona", "Navarra", "El Sadar", 23576, 75),
    ("esp-racing-santander", "Racing de Santander", "Racing Santander", "RAC", "Santander", "Cantábria", "El Sardinero", 22308, 71),
    ("esp-rayo-vallecano", "Rayo Vallecano", "Rayo Vallecano", "RAY", "Madri", "Comunidade de Madri", "Campo de Fútbol de Vallecas", 14708, 75),
    ("esp-real-betis", "Real Betis", "Real Betis", "BET", "Sevilha", "Andaluzia", "Estadio La Cartuja", 70000, 79),
    ("esp-real-madrid", "Real Madrid CF", "Real Madrid", "RMA", "Madri", "Comunidade de Madri", "Santiago Bernabéu", 83186, 86),
    ("esp-real-sociedad", "Real Sociedad", "Real Sociedad", "RSO", "San Sebastián", "País Basco", "Anoeta", 39313, 78),
    ("esp-sevilla", "Sevilla FC", "Sevilla", "SEV", "Sevilha", "Andaluzia", "Ramón Sánchez-Pizjuán", 43883, 76),
    ("esp-valencia", "Valencia CF", "Valencia", "VAL", "Valência", "Comunidade Valenciana", "Mestalla", 49430, 76),
    ("esp-villarreal", "Villarreal CF", "Villarreal", "VIL", "Vila-real", "Comunidade Valenciana", "Estadio de la Cerámica", 23008, 80),
]


def all_clubs():
    out = []
    for league, country, rows in (("bra-serie-a", "BRA", _BRA), ("eng-premier-league", "ENG", _ENG),
                                  ("esp-la-liga", "ESP", _ESP)):
        for (cid, wiki, name, short, city, region, stadium, cap, strength) in rows:
            out.append({
                "id": cid, "wiki": wiki, "name": name, "shortName": short, "city": city,
                "region": region, "stadium": stadium, "capacity": cap, "strength": strength,
                "league": league, "country": country,
            })
    return out
