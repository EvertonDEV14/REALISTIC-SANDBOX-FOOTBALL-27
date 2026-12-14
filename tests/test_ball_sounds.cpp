// Ball sounds of a match: each contact makes one sound, chosen from how the
// ball was played (foot, head, hands, body), and a throw makes none.
#include <cstdio>
#include <map>

#include "TestFramework.hpp"
#include "audio/MatchAudio.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/TeamSheetBuilder.hpp"

using namespace rsf;
using namespace rsf::match;
using sfx::MatchShot;

namespace {

Database& soundDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("ball-sounds-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

MatchEvent event(EventType type, float value, int extra) {
  MatchEvent e;
  e.type = type;
  e.team = 0;
  e.player = 3;
  e.value = value;
  e.extra = extra;
  return e;
}

bool contact(const MatchEvent& e) {
  return e.type == EventType::Kick || e.type == EventType::Touch || e.type == EventType::Save ||
         e.type == EventType::Block;
}

bool thrown(int kick) {
  return kick == static_cast<int>(KickType::ThrowShort) || kick == static_cast<int>(KickType::ThrowLong);
}

}  // namespace

TEST_CASE("som da bola: cada contato tem o seu som e o toque fica mudo quando o chute, a defesa ou o bloqueio já soam") {
  auto kick = [](KickType k) { return ballSound(event(EventType::Kick, 15.0f, static_cast<int>(k))); };
  auto touch = [](TouchKind k) { return ballSound(event(EventType::Touch, 8.0f, static_cast<int>(k))); };

  // kicks: the foot or the head; a throw has no foot on the ball
  CHECK(kick(KickType::Pass).shot == MatchShot::KickPass);
  CHECK(kick(KickType::Pass).gain > 0.0f);
  CHECK(kick(KickType::Shot).shot == MatchShot::KickShot);
  CHECK(kick(KickType::GoalKick).shot == MatchShot::KickShot);
  CHECK(kick(KickType::Header).shot == MatchShot::Header);
  CHECK(kick(KickType::ThrowShort).gain == 0.0f);
  CHECK(kick(KickType::ThrowLong).gain == 0.0f);

  // touches that are the only event of their contact
  for (TouchKind k : {TouchKind::Control, TouchKind::Deflect, TouchKind::Tackle}) {
    CHECK(touch(k).shot == MatchShot::Touch);
    CHECK(touch(k).gain > 0.0f);
  }
  // the keeper's hands on a ball that was not a shot: gloves, not a foot
  CHECK(touch(TouchKind::Catch).shot == MatchShot::Catch);
  CHECK(touch(TouchKind::Catch).gain > 0.0f);
  CHECK(touch(TouchKind::Parry).shot == MatchShot::Parry);
  CHECK(touch(TouchKind::Parry).gain > 0.0f);
  // the Kick, Save and Block events make the sound of these
  for (TouchKind k : {TouchKind::Strike, TouchKind::Save, TouchKind::Block}) CHECK(touch(k).gain == 0.0f);

  // saves: caught or parried
  CHECK(ballSound(event(EventType::Save, 20.0f, 0)).shot == MatchShot::Catch);
  CHECK(ballSound(event(EventType::Save, 20.0f, 1)).shot == MatchShot::Parry);
  CHECK(ballSound(event(EventType::Block, 20.0f, 0)).gain > 0.0f);
  // a faster ball sounds louder against the gloves
  CHECK(ballSound(event(EventType::Touch, 18.0f, static_cast<int>(TouchKind::Catch))).gain >
        ballSound(event(EventType::Touch, 4.0f, static_cast<int>(TouchKind::Catch))).gain);
  // events that are not the ball's make no ball sound
  CHECK(ballSound(event(EventType::Whistle, 0.0f, 0)).gain == 0.0f);
  CHECK(ballSound(event(EventType::Goal, 0.0f, 0)).gain == 0.0f);
}

TEST_CASE("som da bola: na partida cada contato faz um som só, e lateral e reposição com a mão não têm som de pé") {
  Database& db = soundDb();
  int kicks = 0, strikeTouches = 0, throws = 0, loudThrows = 0, doubled = 0, twoTouchEvents = 0, steps = 0;
  std::map<int, int> kinds;
  for (uint64_t seed : {7ull, 8ull}) {
    const Club* h = db.club("bra-flamengo");
    const Club* a = db.club("bra-palmeiras");
    REQUIRE(h && a);
    MatchConfig cfg;
    cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
    cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
    cfg.humanTeam = -1;
    cfg.halfMinutes = 5.0f;
    cfg.seed = seed;
    Match m(cfg);
    for (int k = 0; k < 60 * 60 * 14; ++k) {
      m.step();
      ++steps;
      if (m.phase() == Phase::HalfTime && m.phaseTime() > 2.0f) m.continueAfterBreak();
      if (m.phase() == Phase::FullTime) break;
      std::map<int, int> sounds, touches;
      for (const MatchEvent& e : m.events) {
        if (!contact(e) || e.player < 0) continue;
        if (ballSound(e).gain > 0.0f) ++sounds[e.player];
        if (e.type == EventType::Touch) {
          ++touches[e.player];
          ++kinds[e.extra];
        }
      }
      for (const auto& [p, n] : sounds) doubled += n > 1 ? 1 : 0;
      for (const auto& [p, n] : touches) twoTouchEvents += n > 1 ? 1 : 0;
      for (const MatchEvent& e : m.events) {
        if (e.type != EventType::Kick) continue;
        ++kicks;
        // the kick is still a touch of the ball (assists, offside, last touch)
        for (const MatchEvent& f : m.events)
          if (f.type == EventType::Touch && f.player == e.player && f.extra == static_cast<int>(TouchKind::Strike))
            ++strikeTouches;
        if (thrown(e.extra)) {
          ++throws;
          if (sounds[e.player] > 0) ++loudThrows;
        }
      }
    }
  }
  std::printf("    %d passos, %d chutes, %d arremessos | toques: domínio %d, desvio %d, carrinho %d, mãos %d/%d, "
              "chute %d, defesa %d, bloqueio %d\n",
              steps, kicks, throws, kinds[static_cast<int>(TouchKind::Control)],
              kinds[static_cast<int>(TouchKind::Deflect)], kinds[static_cast<int>(TouchKind::Tackle)],
              kinds[static_cast<int>(TouchKind::Catch)], kinds[static_cast<int>(TouchKind::Parry)],
              kinds[static_cast<int>(TouchKind::Strike)], kinds[static_cast<int>(TouchKind::Save)],
              kinds[static_cast<int>(TouchKind::Block)]);
  REQUIRE(kicks > 300);
  CHECK(doubled == 0);         // one sound for one contact
  CHECK(twoTouchEvents == 0);  // one Touch event a player and a step
  CHECK(strikeTouches == kicks);
  REQUIRE(throws > 0);
  CHECK(loudThrows == 0);
  CHECK(kinds[static_cast<int>(TouchKind::Control)] > 100);
}
