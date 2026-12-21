// What the stands do: intensity that follows the match, songs of the drum
// sections that are never cut in a phrase, reactions that neither pile up
// nor repeat, the "olé" and the penalty roar.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <vector>

#include "TestFramework.hpp"
#include "audio/CrowdDirector.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "render/CrowdMood.hpp"

using namespace rsf;
using render::CrowdReaction;
using render::CrowdShout;

namespace {

constexpr float kDt = 1.0f / 60.0f;

std::array<float, sfx::kMatchShotCount> shotSeconds() {
  std::array<float, sfx::kMatchShotCount> s{};
  s.fill(0.5f);
  s[static_cast<size_t>(sfx::MatchShot::Roar)] = 4.8f;
  s[static_cast<size_t>(sfx::MatchShot::Groan)] = 2.6f;
  s[static_cast<size_t>(sfx::MatchShot::Gasp)] = 1.3f;
  s[static_cast<size_t>(sfx::MatchShot::Applause)] = 3.4f;
  s[static_cast<size_t>(sfx::MatchShot::Jeers)] = 2.6f;
  s[static_cast<size_t>(sfx::MatchShot::Ole)] = 1.7f;
  return s;
}

std::array<int, sfx::kMatchShotCount> variants() {
  std::array<int, sfx::kMatchShotCount> v{};
  for (int i = 0; i < sfx::kMatchShotCount; ++i) v[static_cast<size_t>(i)] = sfx::matchShotVariants(static_cast<sfx::MatchShot>(i));
  return v;
}

std::array<ChantTrack, 2> songs() {
  ChantTrack home{true, true, 41.9f, 40.2f}, away{true, true, 30.8f, 29.4f};
  return {home, away};
}

// Plays the chant streams the way the match audio does: a stream plays from
// its start when the director starts it, wraps at its end, stops when told.
struct FakeStreams {
  std::array<float, 2> pos{};
  std::array<bool, 2> playing{};
  std::array<float, 2> seconds{41.9f, 30.8f};
  std::vector<std::pair<int, float>> stops;  // (side, position)
  void step(CrowdDirector& d, float dt, const CrowdFeel& f) {
    d.update(dt, f, pos);
    for (int s = 0; s < 2; ++s) {
      auto i = static_cast<size_t>(s);
      if (d.takeChantStart(s)) {
        playing[i] = true;
        pos[i] = 0.0f;
      } else if (playing[i] && !d.chantRunning(s)) {
        playing[i] = false;
        stops.push_back({s, pos[i]});
      }
      if (playing[i]) {
        pos[i] += dt;
        if (pos[i] >= seconds[i]) pos[i] -= seconds[i];
      }
    }
  }
};

Database& moodDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("crowd-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

match::Match moodMatch() {
  Database& db = moodDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  match::MatchConfig cfg;
  cfg.teams[0] = match::makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = match::makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = -1;
  cfg.halfMinutes = 5.0f;
  cfg.seed = 5;
  return match::Match(cfg);
}

match::MatchEvent passBy(int team) {
  match::MatchEvent e{};
  e.type = match::EventType::Kick;
  e.team = team;
  e.value = 14.0f;
  e.extra = static_cast<int>(match::KickType::Pass);
  return e;
}

int count(const std::vector<CrowdReaction>& rs, CrowdShout k, int side) {
  return static_cast<int>(std::count_if(rs.begin(), rs.end(), [&](const CrowdReaction& r) { return r.kind == k && r.side == side; }));
}

}  // namespace

TEST_CASE("torcida: a intensidade sobe rápido com o perigo e o chute e acalma devagar") {
  CrowdDirector d;
  d.reset(songs(), shotSeconds(), variants(), 3u);
  FakeStreams st;
  CrowdFeel calm;
  for (int k = 0; k < 60 * 6; ++k) st.step(d, kDt, calm);
  float bedCalm = d.levels().bed, agitCalm = d.levels().agitation, chantCalm = d.levels().chant[0];
  CHECK(agitCalm < 0.05f);
  CHECK(chantCalm > 0.3f);  // the home section sings from the start
  // an attack of the home team near the box
  CrowdFeel attack;
  attack.tension[0] = 0.9f;
  for (int k = 0; k < 30; ++k) st.step(d, kDt, attack);
  CHECK(d.levels().agitation > 0.6f);
  CHECK(d.levels().bed > bedCalm);
  // the shot: the stands jump at once
  CrowdFeel shot = attack;
  shot.pulse[0] = 1.0f;
  for (int k = 0; k < 15; ++k) st.step(d, kDt, shot);
  CHECK(d.levels().agitation > 0.85f);
  // the home fans stopped singing to watch it
  CHECK(d.levels().chant[0] < chantCalm * 0.8f);
  // the danger is over: the noise does not drop like a switch
  for (int k = 0; k < 30; ++k) st.step(d, kDt, calm);
  CHECK(d.levels().agitation > 0.3f);
  for (int k = 0; k < 60 * 5; ++k) st.step(d, kDt, calm);
  CHECK(d.levels().agitation < 0.05f);
  // the level never jumps from one frame to the next
  float maxStep = 0.0f, prev = d.levels().agitation;
  CrowdFeel swing;
  for (int k = 0; k < 600; ++k) {
    swing.tension[0] = (k / 60) % 2 ? 1.0f : 0.0f;
    st.step(d, kDt, swing);
    maxStep = std::max(maxStep, std::fabs(d.levels().agitation - prev));
    prev = d.levels().agitation;
  }
  std::printf("  agitação: calma %.2f, ataque > 0.6, maior variação por quadro %.3f\n", agitCalm, maxStep);
  CHECK(maxStep < 0.12f);
}

TEST_CASE("torcida: gol, a torcida que marca explode e canta, a outra se cala") {
  CrowdDirector d;
  d.reset(songs(), shotSeconds(), variants(), 4u);
  FakeStreams st;
  CrowdFeel calm;
  for (int k = 0; k < 60 * 30; ++k) st.step(d, kDt, calm);
  // goal for the away team
  auto cue = d.react(CrowdReaction{CrowdShout::GoalRoar, 1, 1.0f});
  REQUIRE(cue.has_value());
  CHECK(cue->shot == sfx::MatchShot::Roar);
  CHECK(cue->side == 1);
  CHECK(cue->gain > 0.8f);
  CHECK(d.goalRoaring());
  // nothing else of the scorers' side is heard over the roar
  CHECK(!d.react(CrowdReaction{CrowdShout::Groan, 1, 0.8f}).has_value());
  CHECK(!d.react(CrowdReaction{CrowdShout::Applause, 1, 0.9f}).has_value());
  CrowdFeel goal;
  goal.joy[1] = 1.0f;
  goal.sadness[0] = 1.0f;
  for (int k = 0; k < 60; ++k) st.step(d, kDt, goal);
  // the roar covers the singing and the agitated layer
  CHECK(d.levels().agitation < 0.3f);
  // the scorers' section starts its song at once and sings louder after the roar
  CHECK(d.chantRunning(1));
  for (int k = 0; k < 60 * 4; ++k) {
    goal.joy[1] = std::max(0.0f, goal.joy[1] - kDt / 9.0f);
    goal.sadness[0] = std::max(0.0f, goal.sadness[0] - kDt / 7.0f);
    st.step(d, kDt, goal);
  }
  std::printf("  depois do gol visitante: canto visitante %.2f, canto da casa %.2f\n", d.levels().chant[1], d.levels().chant[0]);
  CHECK(d.levels().chant[1] > 0.4f);
  CHECK(d.levels().chant[0] < 0.25f);  // the home fans go quiet
}

TEST_CASE("torcida: um canto nunca é cortado no meio e as duas baterias se revezam") {
  CrowdDirector d;
  d.reset(songs(), shotSeconds(), variants(), 7u);
  FakeStreams st;
  CrowdFeel calm;
  int both = 0, bothCalm = 0, home = 0, away = 0, frames = 0, starts = 0;
  std::array<bool, 2> was{};
  std::array<float, 2> lastStop{-1.0f, -1.0f};
  float minAnswer = 1e9f;
  for (int k = 0; k < 60 * 60 * 12; ++k) {  // twelve minutes
    CrowdFeel f = calm;
    // an away goal at 6 minutes forces the away song
    if (k >= 60 * 360 && k < 60 * 369) f.joy[1] = 1.0f - static_cast<float>(k - 60 * 360) / (60.0f * 9.0f);
    st.step(d, kDt, f);
    ++frames;
    home += st.playing[0] ? 1 : 0;
    away += st.playing[1] ? 1 : 0;
    both += st.playing[0] && st.playing[1] ? 1 : 0;
    // before the goal nothing forces a song: the two sections never overlap
    bothCalm += k < 60 * 360 && st.playing[0] && st.playing[1] ? 1 : 0;
    const float t = static_cast<float>(k) * kDt;
    for (int s = 0; s < 2; ++s) {
      auto i = static_cast<size_t>(s);
      if (!st.playing[i] && was[i]) lastStop[i] = t;
      if (st.playing[i] && !was[i]) {
        ++starts;
        // a section answers the other one after a breath, not on the same beat
        if (k < 60 * 360 && lastStop[1 - i] >= 0.0f) minAnswer = std::min(minAnswer, t - lastStop[1 - i]);
      }
    }
    was = st.playing;
  }
  // every stop fell in the silence after a song
  for (auto [side, pos] : st.stops) {
    float gap = side == 0 ? 40.2f : 29.4f;
    if (pos < gap) std::printf("  canto cortado: lado %d em %.1f s\n", side, pos);
    CHECK(pos >= gap);
  }
  std::printf("  12 min: casa canta %.0f%%, visitante %.0f%%, juntas %.0f%%, %zu paradas, %d inícios\n", 100.0 * home / frames,
              100.0 * away / frames, 100.0 * both / frames, st.stops.size(), starts);
  CHECK(st.stops.size() >= 3);
  CHECK(home > frames * 4 / 10);
  CHECK(home < frames * 95 / 100);
  CHECK(away > frames / 10);
  CHECK(bothCalm == 0);
  std::printf("  menor intervalo entre o fim de um canto e a resposta da outra torcida: %.1f s\n", minAnswer);
  CHECK(minAnswer >= 1.0f);
  CHECK(both < frames / 8);  // only the celebration of the away goal covers the home song
}

TEST_CASE("torcida: reações não se acumulam nem se repetem") {
  CrowdDirector d;
  d.reset(songs(), shotSeconds(), variants(), 9u);
  FakeStreams st;
  CrowdFeel calm;
  // applause for a tackle, then a goal 0.2 s later: the applause fades out
  auto a = d.react(CrowdReaction{CrowdShout::Applause, 0, 0.4f});
  REQUIRE(a.has_value());
  for (int k = 0; k < 12; ++k) st.step(d, kDt, calm);
  auto g = d.react(CrowdReaction{CrowdShout::GoalRoar, 0, 1.0f});
  REQUIRE(g.has_value());
  CHECK(d.cueFade(g->id) == 1.0f);
  float prev = d.cueFade(a->id);
  CHECK(prev <= 1.0f);
  bool monotone = true;
  for (int k = 0; k < 30; ++k) {
    st.step(d, kDt, calm);
    float f = d.cueFade(a->id);
    if (f > prev + 1e-6f) monotone = false;
    prev = f;
  }
  CHECK(monotone);
  CHECK(prev == 0.0f);  // gone after 0.5 s, without a cut (it faded)
  // a groan of the same side while the roar sounds: not heard
  CHECK(!d.react(CrowdReaction{CrowdShout::Groan, 0, 0.7f}).has_value());
  // the other side reacts on its own
  CHECK(d.react(CrowdReaction{CrowdShout::Whistles, 1, 0.6f}).has_value());

  // the same reaction many times: never the same take twice in a row, the
  // pitch and the level vary
  CrowdDirector e;
  e.reset(songs(), shotSeconds(), variants(), 11u);
  FakeStreams st2;
  int last = -1, repeats = 0;
  std::set<int> pitches, gains;
  for (int n = 0; n < 24; ++n) {
    auto c = e.react(CrowdReaction{CrowdShout::Applause, 0, 0.6f});
    REQUIRE(c.has_value());
    if (c->variant == last) ++repeats;
    last = c->variant;
    pitches.insert(static_cast<int>(std::lround(c->pitch * 1000.0f)));
    gains.insert(static_cast<int>(std::lround(c->gain * 1000.0f)));
    for (int k = 0; k < 60 * 4; ++k) st2.step(e, kDt, calm);  // the applause is over
  }
  CHECK_EQ(repeats, 0);
  CHECK(pitches.size() > 12);
  CHECK(gains.size() > 12);
  // both sides gasp at the post: two different takes
  auto p0 = e.react(CrowdReaction{CrowdShout::Gasp, 0, 1.0f});
  auto p1 = e.react(CrowdReaction{CrowdShout::Gasp, 1, 0.7f});
  REQUIRE(p0.has_value());
  REQUIRE(p1.has_value());
  CHECK(p0->variant != p1->variant);
  // "olé" with every pass, not on top of the previous one
  for (int k = 0; k < 60 * 3; ++k) st2.step(e, kDt, calm);
  CHECK(e.react(CrowdReaction{CrowdShout::Ole, 0, 0.5f}).has_value());
  for (int k = 0; k < 30; ++k) st2.step(e, kDt, calm);
  CHECK(!e.react(CrowdReaction{CrowdShout::Ole, 0, 0.56f}).has_value());  // 0.5 s later: still shouting
  for (int k = 0; k < 45; ++k) st2.step(e, kDt, calm);
  CHECK(e.react(CrowdReaction{CrowdShout::Ole, 0, 0.62f}).has_value());  // the next pass
}

TEST_CASE("torcida: olé numa sequência de passes e festa num pênalti marcado") {
  match::Match m = moodMatch();
  render::CrowdMoodTracker t;
  // level score: the olés start after eight passes in a row
  for (int k = 0; k < 7; ++k) t.onEvent(passBy(0), m);
  CHECK_EQ(count(t.takeReactions(), CrowdShout::Ole, 0), 0);
  t.onEvent(passBy(0), m);
  t.onEvent(passBy(0), m);
  CHECK_EQ(count(t.takeReactions(), CrowdShout::Ole, 0), 2);
  // the rival wins the ball: the count starts again
  match::MatchEvent pos{};
  pos.type = match::EventType::Possession;
  pos.team = 1;
  t.onEvent(pos, m);
  t.onEvent(passBy(0), m);
  CHECK_EQ(count(t.takeReactions(), CrowdShout::Ole, 0), 0);
  // ahead on the score, five passes are enough
  m.teams[1].score = 1;
  for (int k = 0; k < 5; ++k) t.onEvent(passBy(1), m);
  CHECK_EQ(count(t.takeReactions(), CrowdShout::Ole, 1), 1);
  // a penalty is given to the home side: its fans roar, the visitors protest
  match::MatchEvent pen{};
  pen.type = match::EventType::Whistle;
  pen.team = 0;
  pen.extra = static_cast<int>(match::RestartKind::Penalty);
  t.onEvent(pen, m);
  auto rs = t.takeReactions();
  CHECK_EQ(count(rs, CrowdShout::Cheer, 0), 1);
  CHECK_EQ(count(rs, CrowdShout::Whistles, 1), 1);
  // a whistle for a free kick is no penalty
  pen.extra = static_cast<int>(match::RestartKind::FreeKick);
  t.onEvent(pen, m);
  CHECK(t.takeReactions().empty());
}

TEST_CASE("torcida: a festa do gol dura enquanto os jogadores comemoram") {
  match::Match play = moodMatch();
  match::Match celebrating = moodMatch();
  match::MatchAccess::scoreGoal(celebrating, celebrating.first(0) + match::kPlayersPerTeam - 1);
  REQUIRE(celebrating.phase() == match::Phase::GoalPause);
  REQUIRE(play.phase() != match::Phase::GoalPause);
  match::MatchEvent goal{};
  goal.type = match::EventType::Goal;
  goal.team = 0;
  render::CrowdMoodTracker during, after;
  during.onEvent(goal, celebrating);
  after.onEvent(goal, play);
  CHECK(during.joy(0) == 1.0f);
  for (int k = 0; k < 7 * 60; ++k) {
    during.update(kDt, celebrating);
    after.update(kDt, play);
  }
  // seven seconds on (the crowd shot of the goal scene): the scorer's fans
  // still up with their arms raised, the others not celebrating at all
  CHECK(during.joy(0) > 0.7f);
  CHECK(during.joy(1) == 0.0f);
  CHECK(during.mood().cheer.x > 0.7f);
  // with the ball back in play the celebration fades as it always did
  CHECK(after.joy(0) < 0.3f);
  for (int k = 0; k < 25 * 60; ++k) during.update(kDt, celebrating);
  CHECK(during.joy(0) < 0.2f);  // even a long pause (a replay) ends it
}
