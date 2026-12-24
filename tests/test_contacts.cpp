// Players in each other's way (official Etapa 3, item 8.2): the contacts they
// take on their feet or that bring them down, the room they leave each other
// when they have no business with one another, the shoulder to shoulder run
// for the ball, and the breath a match takes from them.
//  - What a contact does comes from how hard it was against the footing of
//    who takes it: no draw, the same contact always does the same.
//  - Shaken and still up, his legs give less for under a second, then all of
//    it again.
//  - Two people running at each other pass with room, each on his own right;
//    nobody walks through the referee.
//  - The breath goes in a sprint and comes back in a jog, never above what
//    the match has left in his legs; that goes with the match, not with how
//    many real minutes it lasts.
//  - At a stoppage whoever is short of breath rests, and is up in time.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/BallHold.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "match/Traffic.hpp"
#include "raymath.h"

using namespace rsf;
using match::Act;
using match::Gesture;

namespace {

Database& contactDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("contacts-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

match::MatchConfig contactMatch(uint64_t seed, float halfMinutes) {
  Database& db = contactDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  match::MatchConfig cfg;
  cfg.teams[0] = match::makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = match::makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = -1;
  cfg.halfMinutes = halfMinutes;
  cfg.seed = seed;
  return cfg;
}

// A match in play, the ball and everybody but two opponents far away.
struct Duel {
  match::Match m;
  int one, two;  // of the home and of the away team
  explicit Duel(uint64_t seed) : m(contactMatch(seed, 10.0f)) {
    for (int k = 0; k < 60 * 15 && m.phase() != match::Phase::Play; ++k) m.step();
    one = m.first(0) + 9;
    two = m.first(1) + 9;
    for (int i = 0; i < 2 * match::kPlayersPerTeam; ++i)
      if (i != one && i != two) player(i).body.pos = {-49.0f + 1.2f * static_cast<float>(i), -31.0f};
  }
  match::MatchPlayer& player(int i) { return m.players[static_cast<size_t>(i)]; }
  // `one` running at `speed` along +X, `two` coming in at his side.
  void set(float speed) {
    match::Body& v = player(one).body;
    match::Body& o = player(two).body;
    v.act = o.act = Act::None;
    v.pos = {0.0f, 10.0f};
    v.facing = 0.0f;
    v.vel = {speed, 0.0f};
    o.pos = {0.0f, 9.3f};
    o.facing = PI * 0.5f;
    o.vel = {speed, 2.0f};
    v.mass = o.mass = 76.0f;
    v.firm = o.firm = 0.55f;
    v.stumble = 0.0f;
    v.hitAge = o.hitAge = 1.0e3f;
  }
  // The lightest contact (Match::knock with this much force) that takes him
  // off his feet at `speed`.
  float needed(float speed, float height, float ease = 1.0f) {
    for (float force = 0.0f; force < 12.0f; force += 0.05f) {
      set(speed);
      match::MatchAccess::knock(m, one, two, height, force, 0.0f);
      if (match::MatchAccess::takeContact(m, one, ease)) return force;
    }
    return 12.0f;
  }
};

}  // namespace

TEST_CASE("contato: a mesma pancada derruba quem tem pouco equilíbrio e só abala o mais firme, sem sorteio") {
  REQUIRE(contactDb().club("bra-flamengo") != nullptr);
  Duel d(3);
  REQUIRE(d.m.phase() == match::Phase::Play);
  match::MatchPlayer& p = d.player(d.one);
  auto needs = [&](float balance, float strength, float breath, float speed, float height, float ease = 1.0f) {
    p.sk.balance = balance;
    p.sk.strength = strength;
    p.energy = breath;
    const float a = d.needed(speed, height, ease), b = d.needed(speed, height, ease);
    CHECK(a == b);  // the same contact, the same outcome
    return a;
  };
  const float usual = needs(0.6f, 0.6f, 1.0f, 5.0f, 0.25f);
  const float weak = needs(0.25f, 0.3f, 1.0f, 5.0f, 0.25f), firm = needs(0.95f, 0.9f, 1.0f, 5.0f, 0.25f);
  const float spent = needs(0.6f, 0.6f, 0.3f, 5.0f, 0.25f);
  const float standing = needs(0.6f, 0.6f, 1.0f, 0.0f, 0.25f), sprinting = needs(0.6f, 0.6f, 1.0f, 7.5f, 0.25f);
  const float feet = needs(0.6f, 0.6f, 1.0f, 5.0f, 0.10f), shoulder = needs(0.6f, 0.6f, 1.0f, 5.0f, 0.65f);
  const float fouled = needs(0.6f, 0.6f, 1.0f, 5.0f, 0.25f, match::stagger::kFoulFooting);
  std::printf("    força que derruba a 5 m/s, na canela: comum %.2f; pouco equilíbrio %.2f; firme %.2f; sem fôlego %.2f\n"
              "    parado %.2f, a 7,5 m/s %.2f; nos pés %.2f, no ombro %.2f; em falta %.2f\n",
              usual, weak, firm, spent, standing, sprinting, feet, shoulder, fouled);
  CHECK(weak < usual - 0.2f);
  CHECK(firm > usual + 0.2f);
  CHECK(spent < usual - 0.1f);
  CHECK(standing > usual + 0.3f);  // the run carries him on over legs held
  CHECK(sprinting < usual - 0.2f);
  CHECK(feet < usual - 0.1f);
  CHECK(shoulder > usual + 0.5f);  // braced for it there
  CHECK(fouled < usual - 0.1f);    // not braced for a foul
}

TEST_CASE("contato: quem fica de pé perde passada e força por menos de 1 s, e volta a correr como antes") {
  Duel d(4);
  REQUIRE(d.m.phase() == match::Phase::Play);
  match::MatchPlayer& p = d.player(d.one);
  p.sk.balance = p.sk.strength = 0.6f;
  p.energy = 1.0f;
  const float falls = d.needed(5.0f, 0.65f);
  float before = 0.0f;
  for (float share : {0.35f, 0.6f, 0.95f}) {
    d.set(5.0f);
    const match::motion::Limits usual = p.limits(5.0f, 1.0f);
    match::MatchAccess::knock(d.m, d.one, d.two, 0.65f, share * falls, 0.0f);
    const float push = Vector2Length(p.body.hitPush);
    CHECK(!match::MatchAccess::takeContact(d.m, d.one));
    CHECK(p.body.act != Act::Fall);
    // the push went into his run: he is knocked off his line
    CHECK(p.body.vel.y > 0.6f * push);
    const float shaken = match::stagger::now(p.body);
    CHECK(shaken > before);  // the harder the contact, the more of his balance
    before = shaken;
    const match::motion::Limits off = p.limits(5.0f, 1.0f);
    CHECK(off.drive < usual.drive);
    CHECK(off.turn < usual.turn);
    // finding it again, step by step, all of it within a second
    float last = shaken, over = -1.0f;
    for (float t = 0.0f; t <= 1.2f; t += 1.0f / 60.0f) {
      p.body.hitAge = t;
      const float now = match::stagger::now(p.body);
      CHECK(now <= last + 1e-4f);
      last = now;
      if (now <= 0.0f && over < 0.0f) over = t;
    }
    const match::motion::Limits again = p.limits(5.0f, 1.0f);
    std::printf("    empurrão de %.2f m/s: perde %.0f%% do equilíbrio, recuperado em %.2f s; arranque %.1f -> %.1f -> %.1f m/s²\n", push,
                100.0f * shaken, over, usual.drive, off.drive, again.drive);
    CHECK(over > 0.2f && over <= match::stagger::kTime + 0.02f);
    CHECK(std::fabs(again.drive - usual.drive) < 1e-3f);
    CHECK(std::fabs(again.turn - usual.turn) < 1e-3f);
  }
}

TEST_CASE("contato: em jogo, encontros sem falta raramente derrubam e a falta derruba parte das vezes") {
  int matches = 0, meetings = 0, knockedOver = 0, fouls = 0, foulsDown = 0, stayed = 0, upright = 0;
  for (uint64_t seed : {21ull, 22ull, 23ull, 24ull}) {
    match::Match m(contactMatch(seed, 5.0f));
    ++matches;
    std::array<bool, 2 * match::kPlayersPerTeam> down{};
    for (int s = 0; s < 60 * 60 * 20 && m.phase() != match::Phase::FullTime; ++s) {
      if (m.phase() == match::Phase::HalfTime) m.continueAfterBreak();
      m.step();
      bool foul = false;
      for (const match::MatchEvent& e : m.events) {
        if (e.type != match::EventType::Foul) continue;
        foul = true;
        ++fouls;
        const int v = e.other;
        if (v >= 0 && m.players[static_cast<size_t>(v)].body.act == Act::Fall) ++foulsDown;
      }
      for (size_t i = 0; i < down.size(); ++i) {
        const match::Body& b = m.players[i].body;
        if (b.hitAge < 0.001f && std::fabs(b.hitHeight - 0.65f) < 0.01f) {
          ++meetings;
          if (!foul && b.act == Act::Fall && !down[i]) ++knockedOver;
          if (b.stumble > 0.25f) ++stayed;
        }
        // shaken and up: the match goes on for him (not lying, not frozen)
        if (match::stagger::now(b) > 0.0f && b.act != Act::Fall) ++upright;
        down[i] = b.act == Act::Fall;
      }
    }
  }
  std::printf("    por partida: %.0f encontros sentidos (%.1f bem fortes, de pé), %.1f derrubados por eles; faltas %.1f, das quais caem %.0f%%\n",
              static_cast<double>(meetings) / matches, static_cast<double>(stayed) / matches, static_cast<double>(knockedOver) / matches,
              static_cast<double>(fouls) / matches, fouls ? 100.0 * foulsDown / fouls : 0.0);
  CHECK(meetings > 40);
  CHECK(upright > 0);
  CHECK(knockedOver <= 4 * matches);   // most stay on their feet
  CHECK(fouls >= 4);
  CHECK(foulsDown >= fouls / 3);       // some go down ...
  CHECK(foulsDown < fouls);            // ... some stumble on
}

TEST_CASE("desvio: dois que correm um para o outro passam com espaço, cada um pela sua direita; parado também é contornado") {
  using match::traffic::Walker;
  constexpr float dt = 1.0f / 60.0f;
  struct Runner {
    Vector2 pos, want;
    float bend = 0.0f;
    float widest = 0.0f;
    Vector2 vel() const {
      const float c = std::cos(bend), s = std::sin(bend);
      return {want.x * c - want.y * s, want.x * s + want.y * c};
    }
  };
  // the least distance between them until each has gone 14 m: past the other
  auto run = [&](Runner& a, Runner& b, bool both) {
    float least = 1e9f;
    const int frames = static_cast<int>(60.0f * 14.0f / Vector2Length(a.want));
    for (int f = 0; f < frames; ++f) {
      const Walker wa{a.pos, a.vel()}, wb{b.pos, b.vel()};
      const std::array<Walker, 1> seenByA{wb}, seenByB{wa};
      a.bend = match::traffic::ease(a.bend, match::traffic::bend(a.pos, a.want, seenByA, a.bend), dt);
      if (both) b.bend = match::traffic::ease(b.bend, match::traffic::bend(b.pos, b.want, seenByB, b.bend), dt);
      for (Runner* r : {&a, &b}) {
        const Vector2 v = r->vel();
        r->pos = {r->pos.x + v.x * dt, r->pos.y + v.y * dt};
        r->widest = std::max(r->widest, std::fabs(r->bend));
      }
      least = std::min(least, Vector2Distance(a.pos, b.pos));
    }
    return least;
  };
  for (float speed : {2.0f, 4.0f, 6.5f}) {
    // head on, nearly on the same line
    for (float off : {-0.25f, 0.0f, 0.25f}) {
      Runner a{{-9.0f, 0.0f}, {speed, 0.0f}}, b{{9.0f, off}, {-speed, 0.0f}};
      const float least = run(a, b, true);
      std::printf("    de frente a %.1f m/s, %+.2f m de lado: passam a %.2f m, desvio de até %.0f°\n", speed, off, least, a.widest * RAD2DEG);
      CHECK(least > 0.8f);  // clear of each other (two bodies touch at 0.72 m)
      CHECK(a.widest < match::traffic::kBend + 1e-3f);
      if (off == 0.0f) {
        CHECK(a.pos.y > 0.2f);  // his right (+Y is to the right of +X)
        CHECK(b.pos.y < -0.2f);
      }
      // past him, he goes straight on again
      CHECK(std::fabs(a.bend) < 0.05f);
    }
    // crossing his way
    Runner a{{-7.0f, 0.0f}, {speed, 0.0f}}, b{{0.0f, -7.0f}, {0.0f, speed}};
    const float least = run(a, b, true);
    std::printf("    cruzando a %.1f m/s: passam a %.2f m\n", speed, least);
    CHECK(least > 0.75f);
    // somebody standing there who does not move
    Runner c{{-7.0f, 0.1f}, {speed, 0.0f}}, still{{0.0f, 0.0f}, {0.0f, 0.0f}};
    const float round = run(c, still, false);
    std::printf("    contornando alguém parado a %.1f m/s: a %.2f m\n", speed, round);
    CHECK(round > 0.8f);
  }
  // nobody in the way: straight on
  const std::array<Walker, 1> far{Walker{{0.0f, 5.0f}, {3.0f, 0.0f}}};
  CHECK(match::traffic::bend({0.0f, 0.0f}, {5.0f, 0.0f}, far, 0.0f) == 0.0f);
  CHECK(match::traffic::bend({0.0f, 0.0f}, {5.0f, 0.0f}, {}, 0.0f) == 0.0f);
}

TEST_CASE("desvio: numa partida inteira quase ninguém passa por dentro do árbitro, nem companheiros um pelo outro") {
  int through = 0, mates = 0, matches = 0;
  for (uint64_t seed : {31ull, 32ull, 33ull}) {
    match::Match m(contactMatch(seed, 3.0f));
    ++matches;
    std::array<bool, 2 * match::kPlayersPerTeam> inRef{};
    for (int s = 0; s < 60 * 60 * 14 && m.phase() != match::Phase::FullTime; ++s) {
      if (m.phase() == match::Phase::HalfTime) m.continueAfterBreak();
      m.step();
      if (m.phase() != match::Phase::Play) continue;
      const match::Body& ref = m.officials[0].body;
      for (size_t i = 0; i < inRef.size(); ++i) {
        const match::MatchPlayer& p = m.players[i];
        const bool in = p.active && Vector2Distance(p.body.pos, ref.pos) < 0.45f;
        if (in && !inRef[i]) ++through;
        inRef[i] = in;
        for (size_t j = i + 1; j < inRef.size(); ++j) {
          const match::MatchPlayer& q = m.players[j];
          // two teammates running into each other hard
          if (!p.active || !q.active || p.team != q.team || Vector2Distance(p.body.pos, q.body.pos) > 0.71f) continue;
          const Vector2 n = Vector2Normalize(Vector2Subtract(q.body.pos, p.body.pos));
          if (Vector2DotProduct(Vector2Subtract(p.body.vel, q.body.vel), n) > 3.0f) ++mates;
        }
      }
    }
  }
  std::printf("    por partida: %.1f vezes alguém por dentro do árbitro; %.1f trombadas fortes entre companheiros\n",
              static_cast<double>(through) / matches, static_cast<double>(mates) / matches);
  CHECK(through <= 4 * matches);  // (28 a match before)
  CHECK(mates <= 6 * matches);
}

TEST_CASE("ombro a ombro: correndo lado a lado pela bola um se apoia no outro, e o mais pesado leva o mais leve") {
  Duel d(5);
  REQUIRE(d.m.phase() == match::Phase::Play);
  match::Body& a = d.player(d.one).body;
  match::Body& b = d.player(d.two).body;
  constexpr float speed = 5.5f;
  auto place = [&](float gap) {
    a.act = b.act = Act::None;
    a.pos = {-10.0f, 10.0f};
    b.pos = {-10.0f, 10.0f + gap};  // on his right
    a.vel = b.vel = {speed, 0.0f};
    a.facing = b.facing = 0.0f;
    a.jostle = b.jostle = 0.0f;
    a.hitAge = b.hitAge = 1.0e3f;
  };
  // runs on side by side for `seconds`, the ball just ahead of them; the
  // sideways drift of the pair (the match gives it, the legs keep the rest)
  auto together = [&](float seconds) {
    float drift = 0.0f;
    for (int f = 0; f < static_cast<int>(seconds * 60.0f); ++f) {
      const Vector2 pa = a.pos, pb = b.pos;
      const float sa = a.vel.y, sb = b.vel.y;
      d.m.ball.pos = {a.pos.x + 1.6f, match::kBallRadius, 0.5f * (a.pos.y + b.pos.y)};
      d.m.ball.vel = {speed, 0.0f, 0.0f};
      d.m.owner = -1;
      d.m.step();
      drift += (a.vel.y - sa) + (b.vel.y - sb);
      a.pos = {pa.x + speed / 60.0f, pa.y};
      b.pos = {pb.x + speed / 60.0f, pb.y};
      a.vel = b.vel = {speed, 0.0f};
      a.facing = b.facing = 0.0f;
      a.act = b.act = Act::None;
    }
    return drift;
  };
  place(0.78f);
  a.mass = b.mass = 76.0f;
  a.firm = b.firm = 0.55f;
  together(0.5f);
  // how far apart the shoulders are, leaning (the figures' own, 1.43 m up,
  // 0.24 m from the middle to the outside of the arm)
  const float hs = 0.5f * (match::hold::bodyScale(a.height) + match::hold::bodyScale(b.height));
  const float apart = 0.78f - 2.0f * 0.24f * hs - 1.35f * hs * (std::sin(std::fabs(a.jostle)) + std::sin(std::fabs(b.jostle)));
  std::printf("    lado a lado a 0,78 m: inclinação %.1f° e %.1f°, ombros a %.0f cm\n", a.jostle * RAD2DEG, b.jostle * RAD2DEG, 100.0f * apart);
  CHECK(a.jostle < -0.03f);  // to his right, where the other is
  CHECK(b.jostle > 0.03f);   // to his left
  CHECK(std::fabs(a.jostle) < 0.17f);
  CHECK(std::fabs(b.jostle) < 0.17f);
  CHECK(apart > -0.03f);
  CHECK(apart < 0.1f);
  // apart again: straight again, quickly
  b.pos.y += 3.0f;
  together(0.35f);
  CHECK(std::fabs(a.jostle) < 0.02f);
  CHECK(std::fabs(b.jostle) < 0.02f);
  // the heavier and firmer one moves the other off his line
  auto pushed = [&](float massA, float massB) {
    place(0.78f);
    a.mass = massA;
    b.mass = massB;
    a.firm = b.firm = 0.55f;
    return together(0.5f);
  };
  const float even = pushed(76.0f, 76.0f), aHeavy = pushed(92.0f, 64.0f), bHeavy = pushed(64.0f, 92.0f);
  std::printf("    deriva dos dois para o lado: iguais %.2f m/s, o da esquerda mais pesado %+.2f, o da direita %+.2f\n", even, aHeavy, bHeavy);
  CHECK(aHeavy > even + 0.05f);
  CHECK(bHeavy < even - 0.05f);
}

TEST_CASE("fôlego: o pique esvazia, o trote e a parada devolvem, nunca acima do que a partida deixou nas pernas") {
  REQUIRE(contactDb().club("bra-flamengo") != nullptr);
  match::MatchPlayer p;
  p.sk = match::skillsFrom(contactDb().squad("bra-flamengo").front());
  p.sk.stamina = 0.7f;
  p.topSpeed = 8.5f;
  p.keeper = false;
  constexpr float dt = 1.0f / 60.0f;
  auto go = [&](match::MatchPlayer& q, float speed, float seconds, float share = 1.0f) {
    for (int k = 0; k < static_cast<int>(seconds / dt); ++k) {
      q.breathe(speed, dt, share);
      CHECK(q.energy <= q.reserve + 1e-5f);
      CHECK(q.energy > 0.0f);
    }
  };
  p.setFresh(1.0f);
  CHECK(p.energy == 1.0f);
  const float fast = p.maxSpeed();
  go(p, 8.5f, 5.0f);
  const float sprinted = p.energy;
  CHECK(p.maxSpeed() < fast);
  go(p, 2.0f, 8.0f);
  const float jogged = p.energy;
  go(p, 0.0f, 20.0f);
  const float rested = p.energy;
  std::printf("    5 s de pique: %.2f; 8 s andando: %.2f; 20 s parado: %.2f (as pernas em %.2f)\n", sprinted, jogged, rested, p.reserve);
  CHECK(sprinted < 0.85f);
  CHECK(sprinted > 0.4f);
  CHECK(jogged > sprinted + 0.05f);
  CHECK(rested > jogged);
  CHECK(std::fabs(rested - p.reserve) < 0.03f);
  // a whole match of runs and rests: what is left does not depend on how
  // many real minutes it lasts, only on how much he runs and can stand
  auto atTheEnd = [&](float halfMinutes, float stamina, bool keeper) {
    match::MatchPlayer q = p;
    q.keeper = keeper;
    q.sk.stamina = stamina;
    q.setFresh(1.0f);
    const float share = 5.0f / halfMinutes;
    for (int half = 0; half < 2; ++half) {
      if (half) {
        const float was = q.reserve;
        q.halfTime();
        CHECK(q.reserve > was);  // a rest in the dressing room
        CHECK(q.energy == q.reserve);
      }
      const int rounds = static_cast<int>(halfMinutes * 60.0f / 20.0f);
      for (int r = 0; r < rounds; ++r) {
        go(q, 7.5f, 2.0f, share);
        go(q, 4.0f, 8.0f, share);
        go(q, 1.5f, 10.0f, share);
      }
    }
    return q.reserve;
  };
  const float two = atTheEnd(2.0f, 0.7f, false), five = atTheEnd(5.0f, 0.7f, false), twenty = atTheEnd(20.0f, 0.7f, false);
  const float strong = atTheEnd(5.0f, 0.95f, false), weak = atTheEnd(5.0f, 0.4f, false), keeper = atTheEnd(5.0f, 0.7f, true);
  std::printf("    no fim da partida: tempos de 2, 5 e 20 min %.2f %.2f %.2f; resistência alta %.2f, baixa %.2f; goleiro %.2f\n", two, five,
              twenty, strong, weak, keeper);
  CHECK(std::fabs(two - five) < 0.03f);
  CHECK(std::fabs(twenty - five) < 0.03f);
  CHECK(five > 0.45f && five < 0.85f);
  CHECK(strong > five + 0.03f);
  CHECK(weak < five - 0.03f);
  CHECK(keeper > five + 0.1f);
}

TEST_CASE("fôlego: na bola parada quem está ofegante se apoia nos joelhos, e está de pé quando o jogo recomeça") {
  int rests = 0, bent = 0, late = 0, wrong = 0;
  float longest = 0.0f;
  for (uint64_t seed : {41ull, 42ull}) {
    match::Match m(contactMatch(seed, 5.0f));
    std::array<bool, 2 * match::kPlayersPerTeam> was{};
    float playing = 0.0f;
    for (int s = 0; s < 60 * 60 * 14 && m.phase() != match::Phase::FullTime; ++s) {
      if (m.phase() == match::Phase::HalfTime) m.continueAfterBreak();
      m.step();
      playing = m.phase() == match::Phase::Play ? playing + 1.0f / 60.0f : 0.0f;
      for (size_t i = 0; i < was.size(); ++i) {
        const match::MatchPlayer& p = m.players[i];
        if (p.resting && !was[i]) {
          ++rests;
          const bool knees = p.body.act == Act::React && match::gestureOf(p.body.actParam) == Gesture::Winded;
          if (knees) ++bent;
          // never the keeper, the one who takes it or the one with the ball
          // (nor anybody fresh; in the step it is decided he gets a little
          // of his breath back)
          if (p.keeper || static_cast<int>(i) == m.restart.taker || p.body.holdingBall || p.body.tired < match::MatchPlayer::kRestTired - 0.01f)
            ++wrong;
        }
        was[i] = p.resting;
        if (p.resting) longest = std::max(longest, p.body.actTime);
        if (p.resting && playing > 0.6f) ++late;  // still at it with the ball in play
      }
    }
  }
  std::printf("    %d descansos em 2 partidas (%d com as mãos nos joelhos), o mais longo de %.1f s; %d com a bola em jogo\n", rests, bent, longest, late);
  CHECK(rests > 10);
  CHECK(bent > 1);
  CHECK_EQ(wrong, 0);
  CHECK_EQ(late, 0);
  CHECK(longest < 5.0f);
}
