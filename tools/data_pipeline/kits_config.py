"""Provisional 2D kit definitions (traditional club identities).

Patterned shirts on Wikipedia are images, so home-kit patterns (stripes,
hoops, sashes...) are described here manually; away/third colours follow the
2026-27 infobox colours where available. These are placeholders meant to be
replaced by users through the in-game kit editor / image import.

Tuple: (pattern, primary, secondary, shorts, socks[, tertiary])
"""

W, K = "#FFFFFF", "#111111"

KITS = {
    # ------------------------------------------------------------ Brazil
    "bra-athletico-pr": {"colors": ("#C8102E", "#111111"), "home": ("stripes", "#C8102E", K, K, K), "away": ("plain", "#CFCEC8", "#C8102E", "#CFCEC8", "#CFCEC8"), "third": None},
    "bra-atletico-mg": {"colors": ("#111111", "#FFFFFF"), "home": ("stripes", K, W, K, K), "away": ("plain", W, K, W, W), "third": ("plain", "#FF6600", K, K, K)},
    "bra-bahia": {"colors": ("#0033A0", "#E30613"), "home": ("chestband", W, "#0033A0", "#0033A0", "#E30613", "#E30613"), "away": ("plain", "#0033A0", W, W, W), "third": ("plain", "#000070", W, "#000070", "#000070")},
    "bra-botafogo": {"colors": ("#111111", "#FFFFFF"), "home": ("stripes", K, W, K, K), "away": ("plain", K, W, K, K), "third": ("plain", W, K, W, W)},
    "bra-chapecoense": {"colors": ("#007744", "#FFFFFF"), "home": ("plain", "#007744", W, W, "#007744"), "away": ("plain", W, "#007744", "#007744", W), "third": ("plain", "#00503A", W, "#00503A", "#00503A")},
    "bra-corinthians": {"colors": ("#111111", "#FFFFFF"), "home": ("plain", "#FCFAF5", K, K, "#FCFAF5"), "away": ("plain", K, W, "#FCFAF5", K), "third": ("plain", "#0070F9", W, K, "#0070F9")},
    "bra-coritiba": {"colors": ("#00544D", "#FFFFFF"), "home": ("chestband", W, "#00544D", K, "#DDDDDD"), "away": ("plain", "#00544D", W, W, "#002217"), "third": ("plain", "#003366", W, "#003366", "#003366")},
    "bra-cruzeiro": {"colors": ("#1A3EA8", "#FFFFFF"), "home": ("plain", "#1A3EA8", W, W, W), "away": ("plain", W, "#1A3EA8", "#1A3EA8", "#1A3EA8"), "third": None},
    "bra-flamengo": {"colors": ("#C8102E", "#111111"), "home": ("hoops", "#C8102E", K, W, "#C8102E"), "away": ("plain", W, "#C8102E", K, W), "third": ("plain", "#8B0A1E", K, K, "#8B0A1E")},
    "bra-fluminense": {"colors": ("#7A0026", "#006341"), "home": ("tristripes", "#7A0026", "#006341", W, W, W), "away": ("plain", W, "#7A0026", "#9F0000", "#9F0000"), "third": ("plain", "#005659", W, "#005659", "#005659")},
    "bra-gremio": {"colors": ("#0D80BF", "#111111"), "home": ("tristripes", "#0D80BF", K, K, W, W), "away": ("plain", "#FAF9F5", "#0D80BF", "#FAF9F5", W), "third": None},
    "bra-internacional": {"colors": ("#E30613", "#FFFFFF"), "home": ("plain", "#E30613", W, W, W), "away": ("plain", W, "#E30613", W, W), "third": ("plain", "#640102", W, "#640102", "#640102")},
    "bra-mirassol": {"colors": ("#FFE100", "#00843D"), "home": ("plain", "#FFE100", "#00843D", "#FFE100", "#FFE100"), "away": ("plain", W, "#00843D", W, W), "third": ("plain", "#03210A", "#FFE100", "#03210A", "#03210A")},
    "bra-palmeiras": {"colors": ("#006437", "#FFFFFF"), "home": ("plain", "#006437", W, W, "#006437"), "away": ("plain", W, "#006437", "#006437", W), "third": ("plain", "#0041A9", W, "#0041A9", "#0041A9")},
    "bra-bragantino": {"colors": ("#E2001A", "#FFFFFF"), "home": ("plain", W, "#E2001A", "#E2001A", W), "away": ("plain", K, "#E2001A", K, K), "third": ("plain", "#A40004", W, "#A40004", "#A40004")},
    "bra-remo": {"colors": ("#111533", "#FFFFFF"), "home": ("plain", "#111533", W, W, W), "away": ("plain", W, "#111533", "#111533", "#111533"), "third": ("plain", "#C00020", W, "#C00020", "#C00020")},
    "bra-santos": {"colors": ("#FFFFFF", "#111111"), "home": ("plain", W, K, W, W), "away": ("stripes", K, W, K, K), "third": None},
    "bra-sao-paulo": {"colors": ("#E30613", "#111111"), "home": ("chestband", W, "#E30613", W, W, K), "away": ("tristripes", "#E30613", K, K, K, W), "third": ("plain", K, "#E30613", K, K)},
    "bra-vasco": {"colors": ("#111111", "#FFFFFF"), "home": ("sash", K, W, K, K), "away": ("sash", W, K, W, W), "third": None},
    "bra-vitoria": {"colors": ("#E30613", "#111111"), "home": ("hoops", "#E30613", K, W, W), "away": ("plain", W, "#E30613", W, W), "third": None},
    # ------------------------------------------------------------ England
    "eng-arsenal": {"colors": ("#EF0107", "#FFFFFF"), "home": ("sleeves", "#EF0107", W, W, "#EF0107"), "away": ("plain", "#0D1B5C", "#EF0107", "#0D1B5C", "#0D1B5C"), "third": ("plain", "#FAF7B4", "#13223F", "#13223F", "#13223F")},
    "eng-aston-villa": {"colors": ("#670E36", "#95BFE5"), "home": ("sleeves", "#670E36", "#95BFE5", W, "#95BFE5"), "away": ("plain", K, "#95BFE5", K, K), "third": ("plain", "#BBD5F2", "#670E36", "#670E36", "#670E36")},
    "eng-bournemouth": {"colors": ("#DA291C", "#111111"), "home": ("stripes", "#DA291C", K, K, K), "away": ("plain", "#6A1B9A", W, "#6A1B9A", "#6A1B9A"), "third": ("plain", "#FAF9F6", K, K, "#FAF9F6")},
    "eng-brentford": {"colors": ("#E30613", "#FFFFFF"), "home": ("stripes", "#E30613", W, K, K), "away": ("plain", "#000080", W, "#000080", "#000080"), "third": ("plain", "#FFED29", K, "#FFED29", "#FFED29")},
    "eng-brighton": {"colors": ("#0057B8", "#FFFFFF"), "home": ("stripes", "#0057B8", W, "#0057B8", "#0057B8"), "away": ("plain", W, "#0057B8", W, "#0057B8"), "third": ("plain", "#00587E", W, "#00587E", "#00587E")},
    "eng-chelsea": {"colors": ("#034694", "#FFFFFF"), "home": ("plain", "#034694", W, "#034694", W), "away": ("plain", K, "#F0D104", K, "#F0D104"), "third": None},
    "eng-coventry-city": {"colors": ("#62B5E5", "#FFFFFF"), "home": ("plain", "#62B5E5", W, "#62B5E5", "#62B5E5"), "away": ("plain", "#F5F3F1", "#62B5E5", "#F5F3F1", "#F5F3F1"), "third": ("plain", "#E795DF", K, "#E795DF", "#E795DF")},
    "eng-crystal-palace": {"colors": ("#1B458F", "#C4122E"), "home": ("stripes", "#C4122E", "#1B458F", "#1B458F", "#1B458F"), "away": ("plain", K, "#C4122E", K, K), "third": ("plain", "#1B458F", W, "#1B458F", "#1B458F")},
    "eng-everton": {"colors": ("#003399", "#FFFFFF"), "home": ("plain", "#003399", W, W, "#003399"), "away": ("plain", W, "#003399", "#090040", W), "third": ("plain", "#006400", W, "#006400", "#006400")},
    "eng-fulham": {"colors": ("#FFFFFF", "#111111"), "home": ("plain", W, K, K, W), "away": ("plain", "#C8102E", K, "#C8102E", "#C8102E"), "third": ("plain", "#ADD8E6", K, "#ADD8E6", "#ADD8E6")},
    "eng-hull-city": {"colors": ("#F5A12D", "#111111"), "home": ("stripes", "#F5A12D", K, K, "#F5A12D"), "away": ("plain", W, K, K, W), "third": ("plain", "#305CDE", W, W, W)},
    "eng-ipswich-town": {"colors": ("#0333A0", "#FFFFFF"), "home": ("plain", "#0333A0", W, W, "#0333A0"), "away": ("plain", "#F7EBC8", "#0333A0", K, "#F7EBC8"), "third": ("plain", K, W, K, K)},
    "eng-leeds-united": {"colors": ("#FFFFFF", "#1D428A"), "home": ("plain", W, "#1D428A", W, W), "away": ("plain", "#FFCD00", "#1D428A", "#1D428A", "#FFCD00"), "third": ("plain", "#1D428A", "#FFCD00", "#1D428A", "#1D428A")},
    "eng-liverpool": {"colors": ("#C8102E", "#FFFFFF"), "home": ("plain", "#C8102E", W, "#C8102E", "#C8102E"), "away": ("plain", W, "#C8102E", "#DD0000", W), "third": ("plain", K, "#C8102E", K, K)},
    "eng-manchester-city": {"colors": ("#6CABDD", "#1C2C5B"), "home": ("plain", "#6CABDD", W, W, "#1C2C5B"), "away": ("plain", K, "#FCCD10", K, "#FCCD10"), "third": None},
    "eng-manchester-united": {"colors": ("#DA291C", "#111111"), "home": ("plain", "#DA291C", W, W, K), "away": ("plain", "#1E40AF", W, "#1E40AF", "#1E40AF"), "third": ("plain", "#FAF9F6", "#DA291C", "#FAF9F6", "#FAF9F6")},
    "eng-newcastle-united": {"colors": ("#111111", "#FFFFFF"), "home": ("stripes", K, W, K, K), "away": ("plain", "#152640", W, "#0C192C", "#0C192C"), "third": ("plain", "#CBC3E3", K, "#CBC3E3", "#CBC3E3")},
    "eng-nottingham-forest": {"colors": ("#DD0000", "#FFFFFF"), "home": ("plain", "#DD0000", W, W, "#DD0000"), "away": ("plain", "#0A3023", W, "#0A3023", "#0A3023"), "third": None},
    "eng-sunderland": {"colors": ("#EB172B", "#FFFFFF"), "home": ("stripes", "#EB172B", W, K, K), "away": ("plain", "#FF9FBF", K, "#FF9FBF", "#FF9FBF"), "third": ("plain", "#00008B", W, "#00008B", "#00008B")},
    "eng-tottenham": {"colors": ("#132257", "#FFFFFF"), "home": ("plain", W, "#132257", "#132257", W), "away": ("plain", K, W, K, K), "third": ("plain", "#6A1B9A", W, "#6A1B9A", "#6A1B9A")},
    # ------------------------------------------------------------ Spain
    "esp-alaves": {"colors": ("#0761AF", "#FFFFFF"), "home": ("stripes", "#0761AF", W, "#0761AF", "#0761AF"), "away": ("plain", "#1E1E1E", "#0761AF", "#1E1E1E", "#1E1E1E"), "third": None},
    "esp-athletic": {"colors": ("#EE2523", "#FFFFFF"), "home": ("stripes", "#EE2523", W, K, K), "away": ("plain", K, "#EE2523", "#EE2523", "#EE2523"), "third": None},
    "esp-atletico-madrid": {"colors": ("#CB3524", "#272E61"), "home": ("stripes", "#CB3524", W, "#272E61", "#272E61"), "away": ("plain", K, "#CB3524", K, K), "third": None},
    "esp-barcelona": {"colors": ("#004D98", "#A50044"), "home": ("stripes", "#A50044", "#004D98", "#004D98", "#004D98"), "away": ("plain", K, "#EDBB00", K, K), "third": ("plain", "#88D9D3", "#004D98", "#89DAD4", "#88D9D3")},
    "esp-celta": {"colors": ("#8AC3EE", "#FFFFFF"), "home": ("plain", "#8AC3EE", W, W, "#8AC3EE"), "away": ("plain", "#D30430", W, "#D30430", "#D30430"), "third": None},
    "esp-deportivo": {"colors": ("#0050A0", "#FFFFFF"), "home": ("stripes", "#0050A0", W, "#0050A0", "#0050A0"), "away": ("plain", K, "#0050A0", K, K), "third": ("plain", W, "#0050A0", W, W)},
    "esp-elche": {"colors": ("#05642C", "#FFFFFF"), "home": ("chestband", W, "#05642C", W, W), "away": ("plain", "#5F04B4", W, "#5F04B4", "#5F04B4"), "third": ("plain", K, "#05642C", K, K)},
    "esp-espanyol": {"colors": ("#007FC8", "#FFFFFF"), "home": ("stripes", "#007FC8", W, "#007FC8", "#007FC8"), "away": ("plain", "#1E1E1E", "#007FC8", "#1E1E1E", "#1E1E1E"), "third": None},
    "esp-getafe": {"colors": ("#005999", "#FFFFFF"), "home": ("plain", "#005999", W, "#005999", "#005999"), "away": ("plain", "#7B0018", W, "#7B0018", "#7B0018"), "third": ("plain", "#C2DAFF", "#005999", "#C2DAFF", "#C2DAFF")},
    "esp-levante": {"colors": ("#003E7E", "#B4053F"), "home": ("stripes", "#B4053F", "#003E7E", "#003E7E", "#003E7E"), "away": ("plain", W, "#B4053F", W, W), "third": None},
    "esp-malaga": {"colors": ("#103E9E", "#FFFFFF"), "home": ("stripes", W, "#2C79C8", "#103E9E", W), "away": ("plain", "#1E1E1E", "#2C79C8", "#1E1E1E", "#1E1E1E"), "third": ("plain", K, W, K, K)},
    "esp-osasuna": {"colors": ("#D91A21", "#0A346F"), "home": ("plain", "#D91A21", W, "#0A346F", "#0A346F"), "away": ("plain", "#F0EFEB", "#D91A21", "#F0EFEB", "#F0EFEB"), "third": None},
    "esp-racing-santander": {"colors": ("#368F28", "#FFFFFF"), "home": ("plain", W, "#368F28", K, "#368F28"), "away": ("plain", "#2D422C", W, "#2D422C", "#021D01"), "third": None},
    "esp-rayo-vallecano": {"colors": ("#E53027", "#FFFFFF"), "home": ("sash", W, "#E53027", W, W), "away": ("plain", "#E53027", W, "#E53027", "#E53027"), "third": ("plain", "#F1C463", K, "#F1C463", "#F1C463")},
    "esp-real-betis": {"colors": ("#00954C", "#FFFFFF"), "home": ("stripes", "#00954C", W, W, "#00954C"), "away": ("plain", "#005C29", W, "#005C29", "#005C29"), "third": None},
    "esp-real-madrid": {"colors": ("#FFFFFF", "#FEBE10"), "home": ("plain", W, "#FEBE10", W, W), "away": ("plain", "#162E32", "#FEBE10", "#162E32", "#162E32"), "third": None},
    "esp-real-sociedad": {"colors": ("#0067B1", "#FFFFFF"), "home": ("stripes", "#0067B1", W, W, W), "away": ("plain", K, "#0067B1", K, K), "third": ("plain", "#B61D2F", W, "#B61D2F", "#B61D2F")},
    "esp-sevilla": {"colors": ("#E20001", "#FFFFFF"), "home": ("plain", W, "#E20001", W, "#E20001"), "away": ("plain", "#E20001", W, "#E20001", "#E20001"), "third": ("plain", K, "#E20001", K, K)},
    "esp-valencia": {"colors": ("#FFFFFF", "#111111"), "home": ("plain", W, "#EE7F00", K, K), "away": ("plain", "#024560", W, "#024560", "#024560"), "third": None},
    "esp-villarreal": {"colors": ("#FFE667", "#005187"), "home": ("plain", "#FFE667", "#005187", "#FFE667", "#FFE667"), "away": ("plain", "#CBCBCB", "#1880FF", "#CBCBCB", "#CBCBCB"), "third": None},
}

GK_COLORS = ["#1FAA59", "#111111", "#F2C200", "#7B2FBE", "#FF7A00", "#00A6D6", "#E91E63"]
