// Etapa 2.5: goalkeeper kits (primary and secondary) in the lineups and the
// match, chosen without clashing with the kits on the pitch.
#include <string>

#include "TestFramework.hpp"
#include "core/Json.hpp"
#include "leagues/Database.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "matchday/MatchBuilder.hpp"
#include "quickmatch/MatchSetup.hpp"
#include "teams/Club.hpp"

using namespace rsf;

namespace {

Database& kitsDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("kits-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

Kit plainKit(const char* id, KitType type, Rgb shirt, Rgb shorts) {
  Kit k;
  k.id = id;
  k.name = id;
  k.type = type;
  k.primary = shirt;
  k.secondary = Rgb{255, 255, 255};
  k.tertiary = k.secondary;
  k.shorts = shorts;
  k.socks = shirt;
  return k;
}

}  // namespace

TEST_CASE("uniformes: todo clube tem goleiro principal e secundário, distintos dos uniformes de linha") {
  Database& db = kitsDb();
  int clubs = 0;
  for (const Club* c : db.allClubs()) {
    ++clubs;
    auto gks = c->goalkeeperKits();
    REQUIRE(gks.size() >= 2);
    CHECK(gks[0] == c->goalkeeperKit());  // the primary one comes first
    CHECK_EQ(gks[0]->id, std::string("gk"));
    CHECK(gks[1]->type == KitType::Goalkeeper);
    CHECK(gks[0]->id != gks[1]->id);
    // the secondary one is far from the primary and from the home kit
    CHECK(colorDistance(gks[1]->primary, gks[0]->primary) > 120.0f);
    CHECK(colorDistance(gks[1]->primary, c->homeKit().dominant()) > 100.0f);
    // goalkeeper kits are never offered as outfield kits
    for (const Kit* k : selectableKits(*c)) CHECK(k->type != KitType::Goalkeeper);
  }
  CHECK(clubs >= 50);
}

TEST_CASE("uniformes: goleiro troca para o secundário quando o principal se confunde em campo") {
  Club a;
  a.id = "a";
  a.name = "A";
  a.primary = Rgb{200, 30, 40};
  a.kits = {plainKit("home", KitType::Home, Rgb{200, 30, 40}, Rgb{255, 255, 255}),
            plainKit("gk", KitType::Goalkeeper, Rgb{0x1F, 0xAA, 0x59}, Rgb{0x1F, 0xAA, 0x59}),
            plainKit("gk2", KitType::Goalkeeper, Rgb{0xF2, 0xC2, 0x00}, Rgb{0xF2, 0xC2, 0x00})};
  Kit greenOutfield = plainKit("home", KitType::Home, Rgb{0x1E, 0xA8, 0x57}, Rgb{0x1E, 0xA8, 0x57});
  Kit blueOutfield = plainKit("home", KitType::Home, Rgb{30, 60, 170}, Rgb{255, 255, 255});
  // against a blue side the primary (green) keeper kit is fine
  CHECK_EQ(chooseKeeperKit(a, a.kits[0], blueOutfield, nullptr), std::string("gk"));
  // against a green side it would look like an opponent: the secondary is worn
  CHECK_EQ(chooseKeeperKit(a, a.kits[0], greenOutfield, nullptr), std::string("gk2"));
  // the visiting keeper also avoids the home keeper
  Kit yellowKeeper = plainKit("gk", KitType::Goalkeeper, Rgb{0xF2, 0xC2, 0x00}, Rgb{0xF2, 0xC2, 0x00});
  Kit greenKeeper = plainKit("gk", KitType::Goalkeeper, Rgb{0x1F, 0xAA, 0x59}, Rgb{0x1F, 0xAA, 0x59});
  CHECK_EQ(chooseKeeperKit(a, a.kits[0], blueOutfield, &greenKeeper), std::string("gk2"));
  CHECK_EQ(chooseKeeperKit(a, a.kits[0], blueOutfield, &yellowKeeper), std::string("gk"));
  // same strong hue, different lightness: fine for outfield kits, not for a keeper
  Kit darkGreen = plainKit("home", KitType::Home, Rgb{0x00, 0x64, 0x37}, Rgb{0xFF, 0xFF, 0xFF});
  CHECK(!kitsClash(greenKeeper, darkGreen));
  CHECK(keeperKitClash(greenKeeper, darkGreen));
  CHECK_EQ(chooseKeeperKit(a, a.kits[0], darkGreen, nullptr), std::string("gk2"));
  // greys and whites are not a hue: a black keeper against white shirts is fine
  Kit black = plainKit("gk", KitType::Goalkeeper, Rgb{0x22, 0x22, 0x26}, Rgb{0x22, 0x22, 0x26});
  Kit white = plainKit("home", KitType::Home, Rgb{0xFF, 0xFF, 0xFF}, Rgb{0x11, 0x11, 0x11});
  CHECK(!keeperKitClash(black, white));
  // keeperKitOr: by id, else the primary
  CHECK_EQ(keeperKitOr(a, "gk2").id, std::string("gk2"));
  CHECK_EQ(keeperKitOr(a, "home").id, std::string("gk"));  // an outfield kit is never a keeper kit
  CHECK_EQ(keeperKitOr(a, "").id, std::string("gk"));
  // a club without goalkeeper kits still gets a dark keeper kit
  Club bare;
  bare.kits = {a.kits[0]};
  CHECK(keeperKitOr(bare, "").type == KitType::Goalkeeper);
}

TEST_CASE("uniformes: escolha do goleiro é mantida na partida rápida e segue os uniformes de linha") {
  Database& db = kitsDb();
  Settings prefs;
  MatchSetup m;
  m.home.clubId = "bra-flamengo";
  m.away.clubId = "bra-palmeiras";
  prepareMatchDefaults(db, m, prefs);
  const Club* h = db.club(m.home.clubId);
  const Club* a = db.club(m.away.clubId);
  REQUIRE(h && a);
  // automatic choice: keepers distinct from both outfield kits and from each other
  const Kit& hk = kitOrHome(*h, m.home.kitId);
  const Kit& ak = kitOrHome(*a, m.away.kitId);
  const Kit& hgk = keeperKitOr(*h, m.home.keeperKitId);
  const Kit& agk = keeperKitOr(*a, m.away.keeperKitId);
  CHECK(hgk.type == KitType::Goalkeeper);
  CHECK(agk.type == KitType::Goalkeeper);
  CHECK(!m.home.keeperKitChosen);
  CHECK(!keeperKitClash(hgk, hk) && !keeperKitClash(hgk, ak));
  CHECK(!keeperKitClash(agk, hk) && !keeperKitClash(agk, ak) && !keeperKitClash(agk, hgk));
  // Flamengo's green keeper kit would read as a Palmeiras (dark green) shirt
  if (const Kit* green = h->kitById("gk"); green && ak.id == "home") {
    CHECK(keeperKitClash(*green, ak));
    CHECK(m.home.keeperKitId != std::string("gk"));
  }

  // the player's own choice stays when the outfield kits change
  auto gks = h->goalkeeperKits();
  std::string other = gks[1]->id == m.home.keeperKitId ? gks[0]->id : gks[1]->id;
  m.home.keeperKitId = other;
  m.home.keeperKitChosen = true;
  m.home.kitId = selectableKits(*h).back()->id;
  refreshKeeperKits(db, m);
  CHECK_EQ(m.home.keeperKitId, other);
  // ... and reaches the match sheet
  match::TeamSheet sheet = match::makeTeamSheet(db, *h, m.home.kitId, m.home.lineup, m.home.keeperKitId);
  CHECK_EQ(sheet.keeperKit.id, other);
  CHECK(sheet.keeperKit.type == KitType::Goalkeeper);
  CHECK(sheet.kit.type != KitType::Goalkeeper);
  // no choice: the club's primary goalkeeper kit
  CHECK_EQ(match::makeTeamSheet(db, *h, m.home.kitId, m.home.lineup).keeperKit.id, std::string("gk"));
  // a kit id that no longer exists is replaced by the automatic choice
  m.away.keeperKitId = "removed";
  m.away.keeperKitChosen = true;
  refreshKeeperKits(db, m);
  CHECK(a->kitById(m.away.keeperKitId) != nullptr);
  CHECK(!m.away.keeperKitChosen);
  // a new opponent resets the automatic choice of that side only
  m.away.clubId = "bra-fluminense";
  if (db.club(m.away.clubId)) {
    prepareMatchDefaults(db, m, prefs);
    CHECK_EQ(m.home.keeperKitId, other);
    CHECK(keeperKitOr(*db.club(m.away.clubId), m.away.keeperKitId).type == KitType::Goalkeeper);
  }
}

TEST_CASE("uniformes: goleiros sem conflito em todos os confrontos de uma liga") {
  Database& db = kitsDb();
  Settings prefs;
  auto clubs = clubsInCollection(db, "bra-serie-a");
  if (clubs.empty()) clubs = db.allClubs();
  int pairs = 0, clean = 0, amongPlayers = 0;
  for (size_t i = 0; i < clubs.size() && i < 20; ++i)
    for (size_t j = 0; j < clubs.size() && j < 20; ++j) {
      if (i == j) continue;
      MatchSetup m;
      m.home.clubId = clubs[i]->id;
      m.away.clubId = clubs[j]->id;
      prepareMatchDefaults(db, m, prefs);
      const Kit& hk = kitOrHome(*clubs[i], m.home.kitId);
      const Kit& ak = kitOrHome(*clubs[j], m.away.kitId);
      if (kitsClash(hk, ak)) continue;  // the kit screen asks for another outfield kit first
      ++pairs;
      const Kit& hgk = keeperKitOr(*clubs[i], m.home.keeperKitId);
      const Kit& agk = keeperKitOr(*clubs[j], m.away.keeperKitId);
      bool players = !keeperKitClash(hgk, hk) && !keeperKitClash(hgk, ak) && !keeperKitClash(agk, hk) && !keeperKitClash(agk, ak);
      if (players) ++amongPlayers;
      if (players && !keeperKitClash(agk, hgk)) ++clean;
    }
  std::printf("    confrontos sem conflito de goleiro: %d de %d (goleiro distinto dos jogadores de linha: %d)\n", clean, pairs,
              amongPlayers);
  CHECK(pairs > 50);
  CHECK(clean * 100 >= pairs * 99);  // practically every match (the kit screen warns about the rest)
  // the keepers may only end up dressed alike (allowed by Law 4), never like the outfield players
  CHECK_EQ(amongPlayers, pairs);
}

TEST_CASE("uniformes: clube personalizado ganha o goleiro secundário e o guarda ao salvar") {
  Json j = Json::parse(R"({
    "id": "custom-gk-test", "name": "Clube Teste", "colors": {"primary": "#1E2A78", "secondary": "#FFFFFF"},
    "kits": [
      {"id": "home", "name": "Principal", "type": "home", "primary": "#1E2A78", "secondary": "#FFFFFF", "shorts": "#FFFFFF", "socks": "#1E2A78"},
      {"id": "gk", "name": "Goleiro do clube", "type": "goalkeeper", "primary": "#FF7A00", "secondary": "#111111", "shorts": "#FF7A00", "socks": "#FF7A00"}
    ]
  })");
  Club c;
  std::string err;
  REQUIRE(clubFromJson(j, c, &err));
  auto gks = c.goalkeeperKits();
  REQUIRE(gks.size() == 2);
  CHECK_EQ(gks[0]->name, std::string("Goleiro do clube"));  // the club's own keeper kit stays the primary
  CHECK(gks[0]->primary == (Rgb{0xFF, 0x7A, 0x00}));
  CHECK(colorDistance(gks[1]->primary, gks[0]->primary) > 120.0f);
  // saved and loaded again: both keeper kits, same ids, nothing added twice
  Club back;
  REQUIRE(clubFromJson(clubToJson(c), back, &err));
  auto again = back.goalkeeperKits();
  REQUIRE(again.size() == 2);
  CHECK_EQ(again[0]->id, gks[0]->id);
  CHECK_EQ(again[1]->id, gks[1]->id);
  CHECK(again[1]->primary == gks[1]->primary);
  CHECK_EQ(back.kits.size(), c.kits.size());
  // the lineup kit of a player in goal is the keeper's one
  CHECK(&lineupKit(true, c.homeKit(), *gks[0]) == gks[0]);
  CHECK(&lineupKit(false, c.homeKit(), *gks[0]) == &c.homeKit());
}

TEST_CASE("uniformes: partida veste os goleiros escolhidos e o árbitro se distingue deles") {
  Database& db = kitsDb();
  Settings prefs;
  MatchSetup m;
  m.home.clubId = "bra-flamengo";
  m.away.clubId = "bra-palmeiras";
  prepareMatchDefaults(db, m, prefs);
  const Club* h = db.club(m.home.clubId);
  const Club* a = db.club(m.away.clubId);
  REQUIRE(h && a);
  matchday::MatchBundle b = matchday::buildMatch(db, m, prefs, db.paths());
  const Kit& hgk = keeperKitOr(*h, m.home.keeperKitId);
  const Kit& agk = keeperKitOr(*a, m.away.keeperKitId);
  // the keeper (slot 0) wears the goalkeeper kit chosen on the kit screen; nobody else does
  CHECK_EQ(b.config.teams[0].keeperKit.id, hgk.id);
  CHECK_EQ(b.config.teams[1].keeperKit.id, agk.id);
  CHECK(b.scene.players[0].kit.primary == hgk.primary);
  CHECK(b.scene.players[11].kit.primary == agk.primary);
  CHECK(b.scene.players[0].role == render::FigureRole::Keeper);
  for (size_t i = 1; i < 11; ++i) {
    CHECK(b.scene.players[i].kit.type != KitType::Goalkeeper);
    CHECK(b.scene.players[11 + i].kit.type != KitType::Goalkeeper);
  }
  // the referee adapts to the keepers too
  const Kit& ref = b.scene.officials[0].kit;
  CHECK(colorDistance(ref.primary, hgk.dominant()) > 150.0f);
  CHECK(colorDistance(ref.primary, agk.dominant()) > 150.0f);
  CHECK(colorDistance(ref.primary, b.config.teams[0].kit.dominant()) > 150.0f);
  CHECK(colorDistance(ref.primary, b.config.teams[1].kit.dominant()) > 150.0f);
  // a keeper kit picked by the player reaches the match
  auto gks = h->goalkeeperKits();
  REQUIRE(gks.size() >= 2);
  std::string other = gks[0]->id == m.home.keeperKitId ? gks[1]->id : gks[0]->id;
  m.home.keeperKitId = other;
  m.home.keeperKitChosen = true;
  matchday::MatchBundle b2 = matchday::buildMatch(db, m, prefs, db.paths());
  CHECK_EQ(b2.config.teams[0].keeperKit.id, other);
  CHECK(b2.scene.players[0].kit.primary == h->kitById(other)->primary);
}
