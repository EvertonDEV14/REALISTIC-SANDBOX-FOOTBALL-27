#include "matchday/MatchHud.hpp"

#include <algorithm>
#include <cmath>

#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Icons.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "matchday/ViewOptions.hpp"
#include "players/RatingModel.hpp"
#include "teams/Formation.hpp"

namespace rsf::matchday {

using namespace rsf::match;

namespace {

Color alphaOf(Color c, float a) { return theme::withAlpha(c, std::clamp(a, 0.0f, 1.0f) * (c.a / 255.0f)); }

std::string posShort(Pos p) { return ratingModel().position(p).shortLabel; }

std::string clockText(const Match& m) {
  float total = (m.half() - 1) * 45.0f * 60.0f + m.clockSeconds();
  int secs = static_cast<int>(total);
  return str::fmt("%02d:%02d", secs / 60, secs % 60);
}

std::string minuteText(int minute, int added) {
  if (added > 0) return str::fmt("%d+%d'", minute, added);
  return str::fmt("%d'", minute);
}

float clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }

// The substitution arrow filling its box: pointing up (coming on) or down
// (going off), a head over a stem.
void drawSubArrow(Rectangle box, bool up, Color c) {
  float cx = box.x + box.width * 0.5f, headH = box.height * 0.56f, stemW = box.width * 0.38f;
  if (up) {
    draw::poly({{cx, box.y}, {box.x, box.y + headH}, {box.x + box.width, box.y + headH}}, c);
    draw::rect({cx - stemW * 0.5f, box.y + headH - 0.5f, stemW, box.height - headH + 0.5f}, c);
  } else {
    float bottom = box.y + box.height;
    draw::poly({{cx, bottom}, {box.x + box.width, bottom - headH}, {box.x, bottom - headH}}, c);
    draw::rect({cx - stemW * 0.5f, box.y, stemW, box.height - headH + 0.5f}, c);
  }
}

float easeOutCubic(float t) {
  float u = 1.0f - clamp01(t);
  return 1.0f - u * u * u;
}

}  // namespace

GoalCardInfo goalCardInfo(const Match& m, size_t goal) {
  GoalCardInfo c;
  if (goal >= m.stats.goals.size()) return c;
  const GoalRecord& g = m.stats.goals[goal];
  c.goal = static_cast<int>(goal);
  c.team = g.team & 1;
  c.scorer = g.scorer >= 0 && g.scorer < static_cast<int>(m.players.size()) ? g.scorer : -1;
  c.scorerTeam = c.scorer >= 0 ? m.teamOf(c.scorer) & 1 : (g.ownGoal ? 1 - c.team : c.team);
  c.ownGoal = g.ownGoal;
  c.penalty = g.penalty;
  c.scorerName = g.scorerName;
  c.minute = minuteText(g.minute, g.added);
  if (!g.ownGoal && c.scorer >= 0) {
    // the same player: same match index and name (a substitute takes over the index)
    for (size_t k = 0; k <= goal; ++k) {
      const GoalRecord& o = m.stats.goals[k];
      if (!o.ownGoal && o.scorer == g.scorer && o.scorerName == g.scorerName) ++c.goalsInMatch;
    }
  }
  if (g.ownGoal) {
    c.line = c.minute + " — GOL CONTRA";
  } else {
    c.line = c.minute + (g.penalty ? " (PÊNALTI)" : "");
    if (c.goalsInMatch > 0)
      c.line += str::fmt(" — %d %s NA PARTIDA", c.goalsInMatch, c.goalsInMatch == 1 ? "GOL" : "GOLS");
  }
  return c;
}

Color breathColor(float energy) { return energy > 0.72f ? theme::success : energy > 0.5f ? theme::warning : theme::danger; }

void drawBreathMark(Rectangle bar, const MatchPlayer& p, float alpha, bool fromRight) {
  const float back = std::clamp(p.reserve, 0.0f, 1.0f);
  if (back > 0.985f) return;  // (all of it still there)
  const float x = fromRight ? bar.x + bar.width * (1.0f - back) : bar.x + bar.width * back;
  const float w = std::max(2.0f, 0.24f * bar.height), over = 0.25f * bar.height;
  draw::rounded({x - 0.5f * w, bar.y - over, w, bar.height + 2.0f * over}, 0.5f * w, alphaOf(Color{255, 255, 255, 190}, alpha));
}

ContactText freeKickContactText(Vector2 c, bool rightFooted) {
  ContactText t;
  bool top = c.y > 0.3f, bottom = c.y < -0.3f, right = c.x > 0.3f, left = c.x < -0.3f;
  if (!top && !bottom && !right && !left) {
    t.where = "No meio da bola";
  } else if (!top && !bottom) {
    t.where = right ? "No lado direito" : "No lado esquerdo";
  } else {
    t.where = top ? "Em cima" : "Embaixo";
    if (right) t.where += " à direita";
    if (left) t.where += " à esquerda";
  }
  // what the ball does: struck on its right side it bends to the left, under
  // the middle it rises, over it it dips
  bool curls = std::fabs(c.x) > 0.15f, lifts = c.y < -0.15f, dips = c.y > 0.15f;
  if (!curls && !lifts && !dips) {
    t.effect = "Mais direta e mais forte";
  } else {
    t.effect = !curls ? "Sem curva" : (c.x > 0.0f ? "Curva para a esquerda" : "Curva para a direita");
    if (lifts) t.effect += " · sobe mais (trajetória alta)";
    if (dips) t.effect += " · cai rápido depois da barreira";
  }
  float inside = rightFooted ? c.x : -c.x;
  t.foot = std::string(rightFooted ? "Pé direito" : "Pé esquerdo") + " · " +
           (inside > 0.2f ? "parte interna" : inside < -0.2f ? "parte externa (trivela)" : "peito do pé");
  return t;
}

SubCardInfo subCardInfo(const Match& m, size_t sub) {
  SubCardInfo c;
  if (sub >= m.stats.subs.size()) return c;
  const SubRecord& r = m.stats.subs[sub];
  c.sub = static_cast<int>(sub);
  c.team = r.team & 1;
  c.halfTime = r.halfTime;
  c.minute = r.halfTime ? std::string("INTERVALO") : minuteText(r.minute, r.added);
  c.on = SubCardInfo::Side{r.inNumber, r.inName, posShort(r.inPos)};
  c.off = SubCardInfo::Side{r.outNumber, r.outName, posShort(r.outPos)};
  return c;
}

void MatchHud::init(const MatchBundle& b, const Database& db) {
  for (int t = 0; t < 2; ++t) {
    TeamInfo& ti = teams_[static_cast<size_t>(t)];
    const TeamSheet& sh = b.config.teams[static_cast<size_t>(t)];
    ti.name = b.names[static_cast<size_t>(t)];
    ti.shortName = b.shortNames[static_cast<size_t>(t)];
    ti.color = theme::fromRgb(b.colors[static_cast<size_t>(t)]);
    ti.text = theme::fromRgb(b.textColors[static_cast<size_t>(t)]);
    ti.club = db.club(b.clubIds[static_cast<size_t>(t)]);
    ti.kit = sh.kit;
    ti.keeperKit = sh.keeperKit;
    ti.starters = sh.starters;
    ti.slots = formationById(sh.formationId).slots;
    if (sh.shape.size() == ti.slots.size())
      for (size_t s = 1; s < ti.slots.size(); ++s) ti.slots[s] = sh.shape[s];
    match::Shape shape{};
    std::array<bool, 11> used{};
    for (size_t s = 0; s < shape.size(); ++s) {
      shape[s] = Vector2{ti.slots[s].x, ti.slots[s].y};
      used[s] = s > 0 && s < sh.starters.size();
    }
    ti.formation = match::formationName(shape, used);
  }
  competition_ = b.competition;
  matchStage_ = b.stage;
  leagueBadge_ = false;
  if (const League* lg = db.league(b.competitionId)) {
    leagueBadge_ = true;
    leagueShort_ = lg->shortName.empty() ? lg->name : lg->shortName;
    leagueImage_ = lg->logoImage;
    leaguePrimary_ = theme::fromRgb(lg->primary);
    leagueSecondary_ = theme::fromRgb(lg->secondary);
  }
  stadium_ = b.stadiumName;
  city_ = b.stadiumCity;
  star_ = b.starPlayer;
  messages_.clear();
  card_ = GoalCardInfo{};
  cardAge_ = kGoalCardLength;
  cardsShown_ = 0;
  subCards_.clear();
  subsShown_ = 0;
  addedFlash_ = 10.0f;
  lastAdded_ = 0;
  lastRestart_ = RestartKind::None;
}

void MatchHud::push(std::string title, std::string detail, Color accent, float duration) {
  if (!messages_.empty() && messages_.back().title == title && messages_.back().detail == detail) return;
  Message msg;
  msg.title = std::move(title);
  msg.detail = std::move(detail);
  msg.accent = accent;
  msg.duration = duration;
  messages_.push_back(std::move(msg));
  while (messages_.size() > 3) messages_.pop_front();
}

void MatchHud::clearMessages() {
  messages_.clear();
  cardAge_ = kGoalCardLength;  // a goal card still open is done; it is never shown again
}

const Player* MatchHud::playerInfo(const Match& m, int i) const {
  if (i < 0 || i >= static_cast<int>(m.players.size())) return nullptr;
  return &m.players[static_cast<size_t>(i)].info;
}

std::string MatchHud::playerName(const Match& m, int i) const {
  const Player* p = playerInfo(m, i);
  if (!p) return {};
  return p->shortName.empty() ? p->name : p->shortName;
}

void MatchHud::onEvent(const MatchEvent& e, const Match& m) {
  // Goals open the goal card under the scoreboard; the referee's decisions
  // (fouls, cards, offside, advantage, penalty) become discreet notes there.
  // Saves, woodwork, restarts, added time and the end of each half are plain
  // to see (or shown by the scoreboard), so they get no notice in the middle
  // of the screen. The match keeps every event in its records.
  switch (e.type) {
    case EventType::Goal:
      presentGoals(m);
      break;
    case EventType::Foul: {
      std::string who = playerName(m, e.player);
      push("FALTA", who.empty() ? std::string() : "de " + who, theme::warning);
      break;
    }
    case EventType::Card: {
      int kind = static_cast<int>(e.value);
      std::string who = playerName(m, e.player);
      if (kind == 1) push("CARTÃO AMARELO", who, Color{250, 210, 40, 255}, 3.0f);
      else if (kind == 3) push("SEGUNDO AMARELO — EXPULSO", who, theme::danger, 3.4f);
      else push("CARTÃO VERMELHO", who, theme::danger, 3.4f);
      break;
    }
    case EventType::Offside:
      push("IMPEDIMENTO", playerName(m, e.player), theme::info);
      break;
    case EventType::Advantage:
      push("VANTAGEM", e.team >= 0 ? teams_[static_cast<size_t>(e.team & 1)].name : std::string(), theme::success, 1.8f);
      break;
    case EventType::Substitution:
      // a card of its own: who comes on and who goes off, from the match records
      presentSubs(m);
      break;
    default:
      break;
  }
}

void MatchHud::presentGoals(const Match& m) {
  // the match records are the source: every goal is presented once, the latest first
  int goal = static_cast<int>(m.stats.goals.size()) - 1;
  if (goal < cardsShown_) return;
  card_ = goalCardInfo(m, static_cast<size_t>(goal));
  const Player* p = playerInfo(m, card_.scorer);
  cardPlayer_ = p ? *p : Player{};
  cardKeeper_ = p && m.players[static_cast<size_t>(card_.scorer)].keeper;
  cardAge_ = 0.0f;
  cardsShown_ = goal + 1;
  messages_.clear();
}

void MatchHud::presentSubs(const Match& m) {
  // every change of the match records gets one card, in the order made
  const int made = static_cast<int>(m.stats.subs.size());
  for (; subsShown_ < made; ++subsShown_) {
    if (!subCards_.empty()) {
      // the card on screen makes way sooner, but always leaves with its animation
      SubCard& front = subCards_.front();
      front.length = std::min(front.length, std::max(kSubCardQuick, front.age + 0.5f));
    }
    SubCard c;
    c.info = subCardInfo(m, static_cast<size_t>(subsShown_));
    c.length = kSubCardLength;
    subCards_.push_back(std::move(c));
  }
}

void MatchHud::update(const Match& m, float dt) {
  presentGoals(m);  // also when the goal event was not seen (the records always are)
  presentSubs(m);
  time_ += dt;
  // A replay hides the scoreboard (draw): the goal card, the substitution
  // card, the referee's notes and the added time's highlight wait under it
  // and go on from where they were when the match is back on screen.
  if (m.presentation() == match::Presentation::Replay) dt = 0.0f;
  if (card_.goal >= 0 && cardAge_ < kGoalCardLength) cardAge_ = std::min(kGoalCardLength, cardAge_ + dt);
  addedFlash_ = std::min(addedFlash_ + dt, 10.0f);
  // The substitution card waits for the goal card (same place under the
  // scoreboard) and through the break, so the changes made in the dressing
  // room are seen as the second half starts.
  const bool breakTime = m.phase() == Phase::HalfTime || m.phase() == Phase::FullTime;
  if (!subCards_.empty() && !goalCardActive() && !breakTime) {
    SubCard& c = subCards_.front();
    c.age += dt;
    if (c.age >= c.length) {
      subCards_.pop_front();
      if (subCards_.size() > 1) subCards_.front().length = kSubCardQuick;
    }
  }
  // referee notes wait while a substitution card holds the place
  if (subCards_.empty() || goalCardActive())
    for (auto& msg : messages_) msg.age += dt;
  while (!messages_.empty() && messages_.front().age > messages_.front().duration) messages_.pop_front();
  // a penalty is announced when the referee gives it; the other restarts are plain to see
  RestartKind rk = m.phase() == Phase::Restart ? m.restart.kind : RestartKind::None;
  if (rk != lastRestart_ && rk == RestartKind::Penalty) {
    std::string who = m.restart.team == 0 || m.restart.team == 1 ? teams_[static_cast<size_t>(m.restart.team)].name : "";
    push("PÊNALTI", who, theme::tabRed, 3.0f);
  }
  lastRestart_ = rk;
  // added time: the scoreboard shows it, with a short highlight when it appears
  if (m.addedMinutes() > 0 && m.addedMinutes() != lastAdded_) addedFlash_ = 0.0f;
  lastAdded_ = m.addedMinutes();
}

// ---------------------------------------------------------------------------
// In-play HUD
// ---------------------------------------------------------------------------
void MatchHud::drawScoreboard(const Match& m, const HudPrefs& prefs, float s, float a) {
  float clockW = 112 * s, teamW = 108 * s, scoreW = 104 * s, gap = 6 * s;
  Rectangle box = hudScoreboardBox(prefs);
  float x = box.x, y = box.y, h = box.height;
  // clock (+ added time)
  Rectangle clock{x, y, clockW, h};
  draw::rounded(clock, 8 * s, alphaOf(Color{14, 17, 28, 235}, a));
  drawTextBox(clockText(m), clock, ts(Face::Display, 34 * s, alphaOf(theme::text, a)), HAlign::Center);
  if (m.addedMinutes() > 0) {
    // slides out from under the clock and glows for a moment when announced
    float in = easeOutCubic(addedFlash_ / 0.35f);
    Rectangle add{x + clockW - 34 * s, y + h + 4 * s - (1.0f - in) * 26 * s, 40 * s, 24 * s};
    canvas::pushClip({add.x - 2 * s, y + h, add.width + 4 * s, 30 * s});
    draw::rounded(add, 5 * s, alphaOf(theme::lime, a));
    if (addedFlash_ < 2.4f)
      draw::rounded(add, 5 * s, alphaOf(WHITE, a * 0.45f * (1.0f - addedFlash_ / 2.4f) * (0.5f + 0.5f * std::cos(addedFlash_ * 9.0f))));
    drawTextBox(str::fmt("+%d", m.addedMinutes()), add, ts(Face::Heading, 20 * s, alphaOf(theme::textOnLime, a)), HAlign::Center);
    canvas::popClip();
  }
  Rectangle half{x, y + h + 4 * s, 64 * s, 24 * s};
  draw::rounded(half, 5 * s, alphaOf(Color{14, 17, 28, 200}, a));
  const char* halfLabel = m.phase() == Phase::FullTime ? "FIM" : m.phase() == Phase::HalfTime ? "INT" : m.half() == 1 ? "1º T" : "2º T";
  drawTextBox(halfLabel, half, ts(Face::Heading, 19 * s, alphaOf(theme::textSoft, a)), HAlign::Center);
  float bx = x + clockW + gap;
  // competition tab above the score
  Rectangle tab{bx + teamW + scoreW * 0.5f - 100 * s, y - 24 * s, 200 * s, 24 * s};
  draw::rounded(tab, 5 * s, alphaOf(Color{24, 28, 42, 235}, a));
  drawTextBox(utf8::upper(competition_), tab, ts(Face::Heading, 18 * s, alphaOf(theme::text, a)), HAlign::Center, VAlign::Middle,
              12 * s);
  for (int t = 0; t < 2; ++t) {
    const TeamInfo& ti = teams_[static_cast<size_t>(t)];
    Rectangle r{t == 0 ? bx : bx + teamW + scoreW, y, teamW, h};
    draw::rect(r, alphaOf(ti.color, a));
    Rectangle stripe{t == 0 ? r.x : r.x + r.width - 5 * s, r.y, 5 * s, r.height};
    draw::rect(stripe, alphaOf(theme::fromRgb(ti.kit.secondary), a));
    drawTextBox(ti.shortName, r, ts(Face::Display, 32 * s, alphaOf(ti.text, a)), HAlign::Center, VAlign::Middle, 18 * s);
    // the club that scored lights up while GOL! is shown
    if (goalCardActive() && (card_.team & 1) == t && cardAge_ < 2.6f)
      draw::rect(r, alphaOf(WHITE, a * 0.32f * (1.0f - cardAge_ / 2.6f) * (0.55f + 0.45f * std::sin(cardAge_ * 11.0f))));
  }
  Rectangle score{bx + teamW, y, scoreW, h};
  draw::rect(score, alphaOf(Color{14, 17, 28, 240}, a));
  drawTextBox(str::fmt("%d - %d", m.teams[0].score, m.teams[1].score), score, ts(Face::Display, 34 * s, alphaOf(theme::text, a)),
              HAlign::Center);
  if (goalCardActive()) {  // underline in the scoring club's colour under the new score
    float k = easeOutCubic(cardAge_ / 0.4f) * clamp01((kGoalCardLength - cardAge_) / 0.45f);
    draw::rect({score.x + score.width * (1.0f - k) * 0.5f, score.y + score.height - 4 * s, score.width * k, 4 * s},
               alphaOf(teams_[static_cast<size_t>(card_.team & 1)].color, a));
  }
}

void MatchHud::drawPlayerPanel(const Match& m, int i, bool right, float power, const char* kickLabel, const HudPrefs& prefs,
                               float s, float a) {
  if (i < 0 || i >= static_cast<int>(m.players.size())) return;
  const MatchPlayer& mp = m.players[static_cast<size_t>(i)];
  const TeamInfo& ti = teams_[static_cast<size_t>(mp.team & 1)];
  float w = hudPlayerPanelWidth(prefs), h = 74 * s, crest = 74 * s;
  float y = canvas::kHeight - h - 30 * s;
  float x = right ? canvas::kWidth - 40 * s - w - crest - 6 * s : 40 * s;
  Rectangle crestBox{right ? x + w + 6 * s : x, y, crest, h};
  Rectangle panel{right ? x : x + crest + 6 * s, y, w, h};
  draw::rounded(crestBox, 6 * s, alphaOf(ti.color, a * 0.9f));
  if (ti.club) drawClubCrest(*ti.club, {crestBox.x + 6 * s, crestBox.y + 6 * s, crestBox.width - 12 * s, crestBox.height - 12 * s});
  draw::rounded(panel, 6 * s, alphaOf(Color{12, 15, 26, 232}, a));
  draw::rect({panel.x, panel.y, panel.width, 5 * s}, alphaOf(ti.color, a));
  // number, name, position and stamina; no miniface here during play (the
  // lineups, player lists and the goal card keep it)
  float tx = panel.x + 14 * s;
  float tw = panel.width - 28 * s;
  std::string num = mp.info.number > 0 ? std::to_string(mp.info.number) : "";
  TextStyle numSt = ts(Face::Display, 30 * s, alphaOf(theme::limeText, a));
  TextStyle nameSt = ts(Face::Display, 30 * s, alphaOf(theme::text, a));
  float nw = textWidth(num, numSt);
  std::string name = utf8::upper(mp.info.shortName.empty() ? mp.info.name : mp.info.shortName);
  if (right) {
    drawTextBox(name, {tx, panel.y + 9 * s, tw - nw - 10 * s, 36 * s}, nameSt, HAlign::Right, VAlign::Middle, 18 * s);
    drawTextBox(num, {tx + tw - nw, panel.y + 9 * s, nw, 36 * s}, numSt, HAlign::Right);
  } else {
    drawTextBox(num, {tx, panel.y + 9 * s, nw, 36 * s}, numSt, HAlign::Left);
    drawTextBox(name, {tx + nw + 10 * s, panel.y + 9 * s, tw - nw - 10 * s, 36 * s}, nameSt, HAlign::Left, VAlign::Middle, 18 * s);
  }
  // position + stamina
  std::string pos = posShort(mp.role);
  Rectangle posBox{right ? tx + tw - 52 * s : tx, panel.y + 46 * s, 52 * s, 20 * s};
  draw::rounded(posBox, 4 * s, alphaOf(Color{255, 255, 255, 30}, a));
  drawTextBox(pos, posBox, ts(Face::Heading, 17 * s, alphaOf(theme::textSoft, a)), HAlign::Center);
  Rectangle bar{right ? tx : tx + 60 * s, panel.y + 52 * s, tw - 64 * s, 9 * s};
  draw::rounded(bar, 4 * s, alphaOf(Color{255, 255, 255, 28}, a));
  float e = std::clamp(mp.energy, 0.0f, 1.0f);
  Rectangle fill{right ? bar.x + bar.width * (1.0f - e) : bar.x, bar.y, bar.width * e, bar.height};
  draw::rounded(fill, 4 * s, alphaOf(breathColor(e), a));
  drawBreathMark(bar, mp, a, right);
  // kick power bar (above the panel)
  if (power > 0.0f) {
    Rectangle pb{panel.x, panel.y - 30 * s, panel.width, 22 * s};
    draw::rounded(pb, 5 * s, alphaOf(Color{12, 15, 26, 220}, a));
    Rectangle inner{pb.x + 4 * s, pb.y + 4 * s, (pb.width - 8 * s) * std::clamp(power, 0.0f, 1.0f), pb.height - 8 * s};
    Color pc = theme::lerp(theme::lime, theme::tabRed, std::clamp((power - 0.55f) / 0.45f, 0.0f, 1.0f));
    draw::rounded(inner, 4 * s, alphaOf(pc, a));
    if (kickLabel && *kickLabel)
      drawTextBox(kickLabel, {pb.x, pb.y - 26 * s, pb.width, 24 * s}, ts(Face::Heading, 21 * s, alphaOf(theme::text, a)),
                  right ? HAlign::Right : HAlign::Left);
  }
}

void MatchHud::drawFreeKickPanel(const Match& m, const controls::HumanController& hc, const controls::ControlMap& map, float s,
                                 float a) {
  const match::RestartState& rs = m.restart;
  auto key = [&](controls::Cmd c) { return "[" + controls::bindingLabel(map.get(c, 0)) + "]"; };
  int team = std::max(0, m.config().humanTeam);
  float metres = dist(rs.spot, m.oppGoal(team));
  float w = 900 * s, h = 182 * s;
  Rectangle r{(canvas::kWidth - w) * 0.5f, canvas::kHeight - h - 24 * s, w, h};
  draw::rounded(r, 8 * s, alphaOf(Color{12, 15, 26, 226}, a));
  draw::rect({r.x, r.y, r.width, 5 * s}, alphaOf(theme::cyan, a));
  // title: distance, and whether it can be taken yet
  drawTextBox("FALTA  ·  " + std::to_string(static_cast<int>(std::lround(metres))) + " M DO GOL", {r.x + 22 * s, r.y + 12 * s, w * 0.6f, 34 * s},
              ts(Face::Display, 30 * s, alphaOf(theme::text, a)), HAlign::Left);
  bool ready = rs.ready && rs.stage == match::PrepStage::Set;
  bool running = rs.stage == match::PrepStage::RunUp;
  const char* status = running         ? "CORRIDA PARA A BOLA"
                       : rs.runQueued  ? "CHUTE PRONTO · AGUARDE A BARREIRA"
                       : ready         ? "PRONTO PARA BATER"
                                       : "AGUARDE A BARREIRA";
  Color sc = running || rs.runQueued ? theme::cyan : (ready ? theme::success : theme::warning);
  drawTextBox(status, {r.x + w * 0.5f, r.y + 14 * s, w * 0.5f - 22 * s, 30 * s}, ts(Face::Heading, 22 * s, alphaOf(sc, a)),
              HAlign::Right);
  // the point of contact chosen (the small square round the ball): where
  // on the ball, what the ball will do, the foot and the part of it
  bool rightFoot = rs.taker < 0 || m.players[static_cast<size_t>(rs.taker)].info.rightFooted();
  ContactText ct = freeKickContactText(hc.freeKickContact(), rightFoot);
  float cw = (w - 22 * s * 3) * 0.5f, cx = r.x + 22 * s, fx = cx + cw + 22 * s, cy = r.y + 54 * s;
  TextStyle cap = ts(Face::Heading, 18 * s, alphaOf(theme::textSoft, a));
  drawTextBox("PONTO DE CONTATO", {cx, cy, cw, 22 * s}, cap, HAlign::Left);
  drawTextBox(utf8::upper(ct.where), {cx, cy + 22 * s, cw, 30 * s}, ts(Face::Display, 26 * s, alphaOf(theme::lime, a)), HAlign::Left);
  drawTextBox(ct.effect, {cx, cy + 52 * s, cw, 22 * s}, ts(Face::Body, 18 * s, alphaOf(theme::text, a)), HAlign::Left,
              VAlign::Middle, 12 * s);
  drawTextBox("CHUTE", {fx, cy, cw, 22 * s}, cap, HAlign::Right);
  drawTextBox(utf8::upper(ct.foot), {fx, cy + 22 * s, cw, 30 * s}, ts(Face::Display, 26 * s, alphaOf(theme::text, a)), HAlign::Right,
              VAlign::Middle, 12 * s);
  drawTextBox("com efeito pelo ponto de contato e pela força", {fx, cy + 52 * s, cw, 22 * s},
              ts(Face::Body, 18 * s, alphaOf(theme::textMuted, a)), HAlign::Right, VAlign::Middle, 12 * s);
  // the keys, in two lines
  std::string aimKeys = "Mouse: mira no gol   ·   " + key(controls::Cmd::MoveUp) + " " + key(controls::Cmd::MoveLeft) + " " +
                        key(controls::Cmd::MoveDown) + " " + key(controls::Cmd::MoveRight) + " movem o ponto de contato na bola";
  std::string kickKeys = "Segure " + key(controls::Cmd::Shoot) + " para o chute   ·   " + key(controls::Cmd::FinesseMod) +
                         " colocado   ·   " + key(controls::Cmd::LowShotMod) + " rasteiro   ·   " + key(controls::Cmd::Pass) + " / " +
                         key(controls::Cmd::LoftedPass) + " passe";
  TextStyle kst = ts(Face::Body, 18 * s, alphaOf(theme::textSoft, a));
  drawTextBox(aimKeys, {r.x + 16 * s, r.y + h - 54 * s, w - 32 * s, 24 * s}, kst, HAlign::Center, VAlign::Middle, 12 * s);
  drawTextBox(kickKeys, {r.x + 16 * s, r.y + h - 30 * s, w - 32 * s, 24 * s}, kst, HAlign::Center, VAlign::Middle, 12 * s);
}

Rectangle MatchHud::contactFrame(Vector2 ball, float s) {
  float side = 184 * s;
  // round the ball, kept on the screen and clear of the free-kick panel
  float x = std::clamp(ball.x, side * 0.5f + 12 * s, canvas::kWidth - side * 0.5f - 12 * s);
  float y = std::clamp(ball.y, side * 0.5f + 40 * s, canvas::kHeight - 216 * s - side * 0.5f);
  return Rectangle{x - side * 0.5f, y - side * 0.5f, side, side};
}

Vector2 MatchHud::contactMarker(Rectangle f, Vector2 c) {
  float radius = f.width * kContactBall * 0.5f;
  float l = std::sqrt(c.x * c.x + c.y * c.y);
  if (l > 1.0f) c = Vector2{c.x / l, c.y / l};
  return Vector2{f.x + f.width * 0.5f + c.x * radius, f.y + f.height * 0.5f - c.y * radius};
}

void MatchHud::drawFreeKickContact(const Match& m, const controls::HumanController& hc, const Camera3D& cam, float s, float a) {
  Vector3 bp = m.ball.pos;
  Vector3 toBall = Vector3Subtract(bp, cam.position), fwd = Vector3Subtract(cam.target, cam.position);
  if (Vector3DotProduct(toBall, fwd) <= 0.0f) return;  // (behind the camera)
  Vector2 at = canvas::toVirtual(GetWorldToScreenEx(bp, cam, GetScreenWidth(), GetScreenHeight()));
  Rectangle f = contactFrame(at, s);
  Vector2 c{f.x + f.width * 0.5f, f.y + f.height * 0.5f};
  float radius = f.width * kContactBall * 0.5f;
  // the big square: a light veil (the ball shows through it), its edge and
  // brighter corners
  draw::rounded(f, 10 * s, alphaOf(Color{12, 15, 26, 70}, a));
  draw::roundedOutline(f, 10 * s, 2 * s, alphaOf(Color{255, 255, 255, 110}, a));
  float arm = 26 * s, th = 4 * s;
  Color corner = alphaOf(theme::cyan, a);
  for (int k = 0; k < 4; ++k) {
    float x0 = (k & 1) ? f.x + f.width - arm : f.x, y0 = (k & 2) ? f.y + f.height - th : f.y;
    draw::rect({x0, y0, arm, th}, corner);
    float x1 = (k & 1) ? f.x + f.width - th : f.x, y1 = (k & 2) ? f.y + f.height - arm : f.y;
    draw::rect({x1, y1, th, arm}, corner);
  }
  // the ball: its outline and its middle lines
  draw::circle(c, radius, alphaOf(Color{255, 255, 255, 30}, a));
  draw::ring(c, radius - 2 * s, radius, alphaOf(Color{255, 255, 255, 190}, a));
  draw::rect({c.x - radius, c.y - 0.75f * s, 2 * radius, 1.5f * s}, alphaOf(Color{255, 255, 255, 70}, a));
  draw::rect({c.x - 0.75f * s, c.y - radius, 1.5f * s, 2 * radius}, alphaOf(Color{255, 255, 255, 70}, a));
  // the small square: where the foot meets the ball
  Vector2 k = contactMarker(f, hc.freeKickContact());
  float q = 26 * s;
  Rectangle sq{k.x - q * 0.5f, k.y - q * 0.5f, q, q};
  draw::rect(sq, alphaOf(Color{theme::lime.r, theme::lime.g, theme::lime.b, 80}, a));
  draw::outline(sq, 3 * s, alphaOf(theme::lime, a));
  draw::circle(k, 3 * s, alphaOf(theme::lime, a));
  drawTextBox("PONTO DE CONTATO", {f.x - 40 * s, f.y - 30 * s, f.width + 80 * s, 26 * s},
              ts(Face::Heading, 19 * s, alphaOf(theme::text, a)), HAlign::Center);
}

void MatchHud::drawPenaltyBar(const Match& m, const controls::HumanController& hc, const controls::ControlMap& map, float s,
                              float a) {
  // a slim bar at the bottom (item 3.3: no side panel): the style, what is
  // happening, and the keys. The circle is on the grass round the ball and
  // the aim in the goal (or hidden, as chosen).
  const match::RestartState& rs = m.restart;
  auto key = [&](controls::Cmd c) { return "[" + controls::bindingLabel(map.get(c, 0)) + "]"; };
  Rectangle r = penaltyBarBox(s);
  float w = r.width, h = r.height;
  draw::rounded(r, 8 * s, alphaOf(Color{12, 15, 26, 214}, a));
  draw::rect({r.x, r.y, r.width, 4 * s}, alphaOf(theme::cyan, a));
  // the style (fixed once the kick is ordered) and its key
  bool running = rs.stage == match::PrepStage::RunUp;
  bool locked = running || rs.runQueued;
  match::PenaltyStyle chosen = locked ? rs.runOrder.penStyle : hc.penaltyStyle();
  TextStyle title = ts(Face::Display, 28 * s, alphaOf(theme::text, a));
  TextStyle styleSt = ts(Face::Display, 28 * s, alphaOf(theme::lime, a));
  float x = r.x + 22 * s, y = r.y + 10 * s;
  std::string head = "PÊNALTI  ·  ";
  float hw = textWidth(head, title);
  drawTextBox(head, {x, y, hw + 4 * s, 34 * s}, title, HAlign::Left);
  std::string label = match::penaltyStyleLabel(chosen);
  float lw = textWidth(label, styleSt);
  drawTextBox(label, {x + hw, y, lw + 4 * s, 34 * s}, styleSt, HAlign::Left);
  if (!locked)
    drawTextBox(key(controls::Cmd::PenaltyStyle) + " muda", {x + hw + lw + 14 * s, y + 4 * s, 160 * s, 28 * s},
                ts(Face::Body, 17 * s, alphaOf(theme::textMuted, a)), HAlign::Left);
  // what is happening: waiting for the keeper, ready, the run-up, the check
  // where the aim can still change
  const match::PenaltyRun& run = match::penaltyRun(rs.runOrder.penStyle);
  bool reAim = running && run.reAim && rs.stutter >= 0.0f && rs.stutter < run.holdTime + 0.15f;
  std::string status = reAim         ? std::string(match::penaltyStyleLabel(rs.runOrder.penStyle)) + " · MUDE A MIRA"
                       : running     ? "CORRIDA PARA A BOLA"
                       : rs.runQueued ? "CHUTE PRONTO"
                       : rs.ready    ? "PRONTO PARA BATER"
                                     : "AGUARDE O GOLEIRO NA LINHA";
  Color sc = reAim ? theme::lime : (running || rs.runQueued ? theme::cyan : (rs.ready ? theme::success : theme::warning));
  drawTextBox(status, {r.x + w * 0.5f, y + 2 * s, w * 0.5f - 22 * s, 30 * s}, ts(Face::Heading, 22 * s, alphaOf(sc, a)),
              HAlign::Right);
  // the keys: the aim with the mouse or the movement keys (no mouse needed),
  // the shot held for its power and released with the circle at its smallest
  std::string keys = "Mira: mouse ou " + key(controls::Cmd::MoveUp) + " " + key(controls::Cmd::MoveLeft) + " " +
                     key(controls::Cmd::MoveDown) + " " + key(controls::Cmd::MoveRight) + "   ·   Segure " +
                     key(controls::Cmd::Shoot) + " para a força e solte com o círculo menor";
  drawTextBox(keys, {r.x + 16 * s, r.y + h - 34 * s, w - 32 * s, 26 * s}, ts(Face::Body, 18 * s, alphaOf(theme::textSoft, a)),
              HAlign::Center, VAlign::Middle, 12 * s);
}

Rectangle MatchHud::penaltyBarBox(float s) {
  float w = 900 * s, h = 86 * s;
  return Rectangle{(canvas::kWidth - w) * 0.5f, canvas::kHeight - h - 24 * s, w, h};
}

void MatchHud::drawRadar(const Match& m, const HudPrefs& prefs, float s, float a) {
  float w = 330 * s, h = w * 68.0f / 105.0f;
  float x = (canvas::kWidth - w) * 0.5f, y = canvas::kHeight - h - 26 * s;
  // the corners keep clear of the player panels and the power bar label above them
  if (prefs.radarPos == 1) x = 40 * s, y = canvas::kHeight - h - 170 * s;
  else if (prefs.radarPos == 2) x = canvas::kWidth - w - 40 * s, y = canvas::kHeight - h - 170 * s;
  else if (prefs.radarPos == 3) x = canvas::kWidth - w - 40 * s, y = 40 * s;
  Rectangle r{x, y, w, h};
  draw::rounded(r, 6 * s, alphaOf(Color{20, 60, 34, 170}, a));
  draw::roundedOutline(r, 6 * s, 2 * s, alphaOf(Color{255, 255, 255, 120}, a));
  Color line = alphaOf(Color{255, 255, 255, 90}, a);
  draw::rect({x + w * 0.5f - 1 * s, y, 2 * s, h}, line);
  draw::ring({x + w * 0.5f, y + h * 0.5f}, w * 9.15f / 105.0f - 1 * s, w * 9.15f / 105.0f + 1 * s, line);
  float bw = w * 16.5f / 105.0f, bh = h * 40.32f / 68.0f;
  draw::outline({x, y + (h - bh) * 0.5f, bw, bh}, 2 * s, line);
  draw::outline({x + w - bw, y + (h - bh) * 0.5f, bw, bh}, 2 * s, line);
  auto map = [&](Vector2 g) { return Vector2{x + (g.x + 52.5f) / 105.0f * w, y + (g.y + 34.0f) / 68.0f * h}; };
  int controlled = m.config().humanTeam >= 0 ? m.controlled() : -1;
  for (size_t i = 0; i < m.players.size(); ++i) {
    const MatchPlayer& p = m.players[i];
    if (!p.active) continue;
    Vector2 q = map(p.body.pos);
    Color c = teams_[static_cast<size_t>(p.team & 1)].color;
    if (static_cast<int>(i) == controlled) {
      draw::circle(q, 8.5f * s, alphaOf(Color{70, 225, 255, 255}, a));
    }
    draw::circle(q, 6 * s, alphaOf(Color{10, 10, 14, 220}, a));
    draw::circle(q, 4.6f * s, alphaOf(c, a));
  }
  Vector2 b = map(m.ballGround());
  draw::circle(b, 4.4f * s, alphaOf(Color{10, 10, 14, 230}, a));
  draw::circle(b, 3.2f * s, alphaOf(WHITE, a));
}

void MatchHud::drawMessages(const HudPrefs& prefs, float s, float a) {
  // referee notes: a slim bar that slides out under the scoreboard
  if (messages_.empty() || goalCardActive() || !subCards_.empty()) return;
  const Message& msg = messages_.back();
  float in = easeOutCubic(msg.age / 0.22f), out = clamp01((msg.duration - msg.age) / 0.35f);
  float k = std::min(in, out) * a;
  if (k <= 0.01f) return;
  Rectangle area = hudEventArea(prefs);
  TextStyle titleSt = ts(Face::Display, 26 * s, alphaOf(theme::text, k));
  TextStyle detailSt = ts(Face::Heading, 22 * s, alphaOf(theme::textSoft, k));
  float h = 40 * s, tw = std::min(textWidth(msg.title, titleSt), area.width - 40 * s);
  float dw = msg.detail.empty() ? 0.0f : textWidth(msg.detail, detailSt) + 16 * s;
  float w = std::min(area.width, 20 * s + tw + dw + 16 * s);
  canvas::pushClip({area.x, area.y, area.width, h + 2 * s});
  Rectangle r{area.x, area.y - (1.0f - in) * h, w, h};
  draw::rect(r, alphaOf(Color{12, 15, 26, 232}, k));
  draw::rect({r.x, r.y, 6 * s, r.height}, alphaOf(msg.accent, k));
  drawTextBox(msg.title, {r.x + 20 * s, r.y, tw + 2 * s, h}, titleSt, HAlign::Left, VAlign::Middle, 16 * s);
  if (!msg.detail.empty())
    drawTextBox(msg.detail, {r.x + 20 * s + tw + 16 * s, r.y, std::max(0.0f, w - tw - 52 * s), h}, detailSt, HAlign::Left,
                VAlign::Middle, 14 * s);
  canvas::popClip();
}

void MatchHud::drawGoalCard(const HudPrefs& prefs, float s, float a) {
  if (!goalCardActive()) return;
  const TeamInfo& ti = teams_[static_cast<size_t>(card_.team & 1)];
  const TeamInfo& own = teams_[static_cast<size_t>(card_.scorerTeam & 1)];
  Rectangle area = hudEventArea(prefs);
  float t = cardAge_;
  bool scorer = card_.scorer >= 0;
  float headH = 46 * s, bodyH = scorer ? 76 * s : 0.0f;
  // 1) GOL! and the club slide out from under the scoreboard; 2) the scorer's
  // panel opens below; 3) both slide back up under the scoreboard and fade
  float enter = easeOutCubic(t / 0.35f);
  float open = scorer ? easeOutCubic((t - 1.6f) / 0.4f) : 0.0f;
  float leave = easeOutCubic((kGoalCardLength - t) / 0.45f);
  float k = a * std::min(enter, leave);
  if (k <= 0.01f) return;
  float shown = headH + bodyH * open;
  float y = area.y - (1.0f - enter) * headH - (1.0f - leave) * shown;
  canvas::pushClip({area.x, area.y, area.width, area.height});
  Rectangle head{area.x, y, area.width, headH};
  draw::rect(head, alphaOf(ti.color, k));
  draw::rect({head.x, head.y + headH - 4 * s, head.width, 4 * s}, alphaOf(theme::fromRgb(ti.kit.secondary), k));
  if (t > 0.2f && t < 1.1f) {  // a light sweeps across once
    float u = (t - 0.2f) / 0.9f, sx = head.x - 70 * s + (head.width + 140 * s) * u;
    Color hi = alphaOf(Color{255, 255, 255, 105}, k), lo = alphaOf(Color{255, 255, 255, 0}, k);
    canvas::pushClip(head);
    draw::gradientH({sx - 70 * s, head.y, 70 * s, headH}, lo, hi);
    draw::gradientH({sx, head.y, 70 * s, headH}, hi, lo);
    canvas::popClip();
  }
  TextStyle golSt = ts(Face::Display, 40 * s, alphaOf(ti.text, k));
  float gw = textWidth("GOL!", golSt);
  drawTextBox("GOL!", {head.x + 16 * s, head.y, gw + 4 * s, headH}, golSt, HAlign::Left);
  drawTextBox(utf8::upper(ti.name), {head.x + 34 * s + gw, head.y, head.width - gw - 50 * s, headH},
              ts(Face::Display, 30 * s, alphaOf(ti.text, k)), HAlign::Left, VAlign::Middle, 16 * s);
  if (scorer && open > 0.0f) {
    Rectangle body{area.x, head.y + headH, area.width, bodyH};
    canvas::pushClip({body.x, body.y, body.width, bodyH * open});
    draw::rect(body, alphaOf(Color{12, 15, 26, 238}, k));
    float kb = k * clamp01((t - 1.75f) / 0.3f);  // the text fades in as the panel opens
    Rectangle crest{body.x + 12 * s, body.y + 10 * s, 56 * s, 56 * s};
    if (own.club) drawClubCrest(*own.club, crest);
    Rectangle face{crest.x + crest.width + 10 * s, body.y + 8 * s, 60 * s, 60 * s};
    drawPlayerAvatar(cardPlayer_, cardKeeper_ ? &own.keeperKit : &own.kit, face, true);
    float tx = face.x + face.width + 14 * s, tw = body.x + body.width - tx - 12 * s;
    std::string name = card_.scorerName.empty() ? (cardPlayer_.shortName.empty() ? cardPlayer_.name : cardPlayer_.shortName)
                                                : card_.scorerName;
    drawTextBox(utf8::upper(name), {tx, body.y + 8 * s, tw, 36 * s}, ts(Face::Display, 32 * s, alphaOf(theme::text, kb)), HAlign::Left,
                VAlign::Middle, 18 * s);
    drawTextBox(card_.line, {tx, body.y + 44 * s, tw, 26 * s}, ts(Face::Heading, 22 * s, alphaOf(theme::limeText, kb)), HAlign::Left,
                VAlign::Middle, 14 * s);
    canvas::popClip();
  }
  canvas::popClip();
}

void MatchHud::drawSubCard(const HudPrefs& prefs, float s, float a) {
  if (subCards_.empty() || goalCardActive()) return;
  const SubCard& c = subCards_.front();
  const SubCardInfo& info = c.info;
  const TeamInfo& ti = teams_[static_cast<size_t>(info.team & 1)];
  Rectangle area = hudEventArea(prefs);
  const float t = c.age, headH = 34 * s, rowH = 38 * s, bodyH = 2 * rowH;
  // 1) the club's strip slides out from under the scoreboard; 2) the rows
  // open: the player coming on (green, the arrow rising into place) and just
  // after him the one going off (red, the arrow dropping); 3) the card slides
  // back up under the scoreboard
  float enter = easeOutCubic(t / 0.3f);
  float open = easeOutCubic((t - 0.12f) / 0.32f);
  float leave = easeOutCubic((c.length - t) / 0.4f);
  float k = a * std::min(enter, leave);
  if (k <= 0.01f) return;
  float shown = headH + bodyH * open;
  float y = area.y - (1.0f - enter) * headH - (1.0f - leave) * shown;
  canvas::pushClip({area.x, area.y, area.width, area.height});
  Rectangle head{area.x, y, area.width, headH};
  draw::rect(head, alphaOf(ti.color, k));
  draw::rect({head.x, head.y + headH - 3 * s, head.width, 3 * s}, alphaOf(theme::fromRgb(ti.kit.secondary), k));
  float hx = head.x + 12 * s;
  if (ti.club) {
    drawClubCrest(*ti.club, {hx, head.y + 4 * s, 24 * s, 24 * s});
    hx += 32 * s;
  }
  TextStyle minuteSt = ts(Face::Heading, 22 * s, alphaOf(ti.text, k));
  float mw = textWidth(info.minute, minuteSt);
  drawTextBox("SUBSTITUIÇÃO", {hx, head.y, std::max(0.0f, head.x + head.width - hx - mw - 26 * s), headH - 3 * s},
              ts(Face::Display, 25 * s, alphaOf(ti.text, k)), HAlign::Left, VAlign::Middle, 14 * s);
  drawTextBox(info.minute, {head.x + head.width - mw - 12 * s, head.y, mw + 2 * s, headH - 3 * s}, minuteSt, HAlign::Right);
  if (open > 0.0f) {
    Rectangle body{area.x, head.y + headH, area.width, bodyH};
    canvas::pushClip({body.x, body.y, body.width, bodyH * open});
    auto row = [&](const SubCardInfo::Side& p, int index, bool on) {
      Rectangle r{body.x, body.y + static_cast<float>(index) * rowH, body.width, rowH};
      float in = easeOutCubic((t - (on ? 0.22f : 0.38f)) / 0.34f);
      float kr = k * in;
      Color accent = on ? theme::success : theme::danger;
      draw::rect(r, alphaOf(on ? Color{12, 15, 26, 240} : Color{20, 23, 35, 240}, k));
      draw::rect({r.x, r.y, 6 * s, r.height}, alphaOf(accent, k));
      float dx = -(1.0f - in) * 26 * s;
      float rise = (1.0f - in) * 10 * s * (on ? 1.0f : -1.0f);
      Rectangle arrow{r.x + 18 * s + dx, r.y + (rowH - 22 * s) * 0.5f + rise, 20 * s, 22 * s};
      drawSubArrow(arrow, on, alphaOf(accent, kr));
      float x = r.x + 50 * s + dx;
      if (p.number > 0) {
        Rectangle num{x, r.y + 5 * s, 42 * s, rowH - 10 * s};
        draw::rounded(num, 4 * s, alphaOf(Color{accent.r, accent.g, accent.b, 70}, kr));
        drawTextBox(std::to_string(p.number), num, ts(Face::Display, 24 * s, alphaOf(theme::text, kr)), HAlign::Center);
        x += num.width + 12 * s;
      }
      TextStyle posSt = ts(Face::Heading, 20 * s, alphaOf(theme::textSoft, kr));
      float pw = p.pos.empty() ? 0.0f : textWidth(p.pos, posSt);
      drawTextBox(utf8::upper(p.name), {x, r.y, std::max(0.0f, r.x + r.width - x - pw - 26 * s), rowH},
                  ts(Face::Display, 26 * s, alphaOf(on ? theme::text : theme::textSoft, kr)), HAlign::Left, VAlign::Middle,
                  16 * s);
      if (pw > 0.0f) drawTextBox(p.pos, {r.x + r.width - pw - 12 * s, r.y, pw + 2 * s, rowH}, posSt, HAlign::Right);
    };
    row(info.on, 0, true);    // coming on: on top
    row(info.off, 1, false);  // going off: below
    canvas::popClip();
  }
  canvas::popClip();
}

void MatchHud::drawMarker(const Match& m, const Camera3D& cam, int i, float a) {
  if (i < 0 || i >= static_cast<int>(m.players.size())) return;
  const MatchPlayer& p = m.players[static_cast<size_t>(i)];
  Vector3 head{p.body.pos.x, 2.3f * std::clamp(p.body.height / 1.8f, 0.9f, 1.1f), p.body.pos.y};
  Vector2 sp = GetWorldToScreenEx(head, cam, GetScreenWidth(), GetScreenHeight());
  // behind the camera
  Vector3 toP = Vector3Subtract(head, cam.position), fwd = Vector3Subtract(cam.target, cam.position);
  if (Vector3DotProduct(toP, fwd) <= 0.0f) return;
  Vector2 v = canvas::toVirtual(sp);
  Color c = alphaOf(Color{70, 225, 255, 255}, a);
  draw::poly({{v.x - 13, v.y - 20}, {v.x, v.y - 4}, {v.x + 13, v.y - 20}}, c);
  std::string label = (p.info.number > 0 ? std::to_string(p.info.number) + ". " : std::string()) + playerName(m, i);
  TextStyle st = ts(Face::Heading, 22, alphaOf(theme::text, a));
  float w = textWidth(label, st) + 18;
  Rectangle box{v.x - w * 0.5f, v.y - 50, w, 26};
  draw::rounded(box, 5, alphaOf(Color{12, 15, 26, 190}, a));
  drawTextBox(label, box, st, HAlign::Center);
}

void MatchHud::draw(const Match& m, const controls::HumanController& hc, const controls::ControlMap& map, const Camera3D& cam,
                    const HudPrefs& prefs, bool penaltyView, HudMode mode) {
  // a replay: the frame shows the past, nothing of the match HUD over it
  // (the scoreboard comes back with the match, under the transition)
  if (mode == HudMode::Replay) return;
  float s = prefs.scale, a = prefs.opacity;
  int controlled = m.config().humanTeam >= 0 ? m.controlled() : -1;
  if (mode == HudMode::Scene) {
    // a scene of the presentation: the scoreboard and the cards only
    if (prefs.scoreboard) drawScoreboard(m, prefs, s, a);
    if (prefs.messages) {
      drawGoalCard(prefs, s, a);
      drawSubCard(prefs, s, a);
      drawMessages(prefs, s, a);
    }
    return;
  }
  if (prefs.playerName && controlled >= 0 && !penaltyView) drawMarker(m, cam, controlled, a);
  if (prefs.scoreboard) drawScoreboard(m, prefs, s, a);
  // kick label from the command being charged and the modifiers held
  const char* label = "";
  float power = prefs.powerBar ? hc.power() : 0.0f;
  if (hc.charging()) {
    switch (hc.chargingCmd()) {
      case controls::Cmd::Shoot:
        label = controls::down(map, controls::Cmd::ChipMod)       ? "Cavadinha"
                : controls::down(map, controls::Cmd::FinesseMod)  ? "Chute colocado"
                : controls::down(map, controls::Cmd::LowShotMod)  ? "Chute rasteiro"
                : power > 0.8f                                    ? "Chute forte"
                                                                  : "Chute";
        break;
      case controls::Cmd::Pass: label = power > 0.6f ? "Passe longo" : "Passe"; break;
      case controls::Cmd::ThroughPass: label = "Passe em profundidade"; break;
      case controls::Cmd::LoftedPass: label = "Lançamento / cruzamento"; break;
      default: break;
    }
  }
  if (prefs.playerPanel && controlled >= 0) drawPlayerPanel(m, controlled, false, power, label, prefs, s, a);
  if (prefs.opponentPanel) {
    // opponent with the ball, otherwise the opponent closest to it
    int human = std::max(0, m.config().humanTeam);
    int opp = 1 - human, best = -1;
    if (m.owner >= 0 && m.teamOf(m.owner) == opp) best = m.owner;
    else {
      float bd = 1e9f;
      for (int k = m.first(opp); k < m.first(opp) + kPlayersPerTeam; ++k) {
        if (!m.players[static_cast<size_t>(k)].active) continue;
        float d = dist2(m.players[static_cast<size_t>(k)].body.pos, m.ballGround());
        if (d < bd) {
          bd = d;
          best = k;
        }
      }
    }
    if (m.config().humanTeam < 0) {  // CPU x CPU: show the ball carrier of each side
      best = m.owner >= 0 ? m.owner : best;
    }
    if (best >= 0) drawPlayerPanel(m, best, true, 0.0f, "", prefs, s, a);
  }
  const bool fkAim = hc.freeKickAiming();
  if (prefs.radar && !penaltyView && !fkAim) drawRadar(m, prefs, s, a);
  if (fkAim) {
    // (the point of contact is chosen until the kick is ordered)
    const match::RestartState& fr = m.restart;
    if (fr.stage != match::PrepStage::RunUp && !fr.runQueued) drawFreeKickContact(m, hc, cam, s, a);
    drawFreeKickPanel(m, hc, map, s, a);
  }
  if (prefs.messages) {
    drawGoalCard(prefs, s, a);
    drawSubCard(prefs, s, a);
    drawMessages(prefs, s, a);
  }
  if (penaltyView && hc.penaltyTaking()) {
    drawPenaltyBar(m, hc, map, s, a);
  } else if (penaltyView && m.phase() == Phase::Restart && m.restart.kind == RestartKind::Penalty && m.config().humanTeam >= 0) {
    bool shooting = m.restart.team == m.config().humanTeam;
    auto key = [&](controls::Cmd c) { return controls::bindingLabel(map.get(c, 0)); };
    std::string hint =
        shooting ? "Mire com o mouse dentro do gol e segure [" + key(controls::Cmd::Shoot) + "] para dar força ao chute"
                 : "Escolha o salto do goleiro: [" + key(controls::Cmd::MoveLeft) + "] / [" + key(controls::Cmd::MoveRight) + "] canto, [" +
                       key(controls::Cmd::MoveUp) + "] alto, [" + key(controls::Cmd::MoveDown) + "] rasteiro";
    // the check of the run-up (the stutter, the pause): a side held as the
    // taker stops sends the keeper early
    const match::PenaltyRun& run = match::penaltyRun(m.restart.runOrder.penStyle);
    bool stutter = m.restart.stage == match::PrepStage::RunUp && run.holdTo > 0.0f && run.keeperEarly > 0.0f &&
                   m.restart.stutter >= 0.0f;
    if (!shooting && stutter)
      hint = std::string(match::penaltyStyleLabel(m.restart.runOrder.penStyle)) +
             "! Segurar um lado agora faz o goleiro cair antes";
    Rectangle r{(canvas::kWidth - 1100) * 0.5f, canvas::kHeight - 210, 1100, 46};
    draw::rounded(r, 8, alphaOf(Color{12, 15, 26, 210}, a));
    drawTextBox(hint, r, ts(Face::Heading, 26, alphaOf(stutter && !shooting ? theme::lime : theme::text, a)), HAlign::Center,
                VAlign::Middle, 18);
  }
  // Any other restart of the player's team waits for the player: say how to take it.
  const match::RestartState& rs = m.restart;
  if (!penaltyView && !fkAim && controlled >= 0 && (m.phase() == Phase::Restart || m.phase() == Phase::Kickoff) &&
      rs.team == m.config().humanTeam && rs.ready && rs.taker == controlled && rs.kind != RestartKind::Penalty &&
      rs.timer - rs.readyTime > 1.2f) {
    auto key = [&](controls::Cmd c) { return "[" + controls::bindingLabel(map.get(c, 0)) + "]"; };
    std::string pass = key(controls::Cmd::Pass), lofted = key(controls::Cmd::LoftedPass), shoot = key(controls::Cmd::Shoot);
    std::string hint;
    switch (rs.kind) {
      case RestartKind::Kickoff: hint = "Saída de bola: mire com o mouse e passe com " + pass; break;
      case RestartKind::ThrowIn: hint = "Lateral: mire no companheiro e cobre com " + pass + " (longo: " + lofted + ")"; break;
      case RestartKind::Corner: hint = "Escanteio: mire na área e cruze com " + lofted + " ou passe curto com " + pass; break;
      case RestartKind::GoalKick: hint = "Tiro de meta: passe com " + pass + " ou lance longo com " + lofted; break;
      case RestartKind::IndirectFreeKick: hint = "Tiro livre indireto: passe com " + pass + " ou lance com " + lofted; break;
      case RestartKind::FreeKick: hint = "Tiro livre: passe com " + pass + ", lance com " + lofted + " ou chute com " + shoot; break;
      default: hint = "Reinício: passe com " + pass; break;
    }
    float k = std::clamp((rs.timer - rs.readyTime - 1.2f) / 0.3f, 0.0f, 1.0f) * a;
    Rectangle r{(canvas::kWidth - 1000 * s) * 0.5f, canvas::kHeight - 300 * s, 1000 * s, 46 * s};  // above the radar
    draw::rounded(r, 8 * s, alphaOf(Color{12, 15, 26, 210}, k));
    drawTextBox(hint, r, ts(Face::Heading, 26 * s, alphaOf(theme::text, k)), HAlign::Center, VAlign::Middle, 18 * s);
  }
}

// ---------------------------------------------------------------------------
// Presentation
// ---------------------------------------------------------------------------
void MatchHud::drawLineupCard(int team, float t) {
  const TeamInfo& ti = teams_[static_cast<size_t>(team & 1)];
  float k = std::clamp(t / 0.35f, 0.0f, 1.0f);
  float w = 560, h = 790;
  float x = team == 0 ? 60 - (1.0f - k) * 80 : canvas::kWidth - 60 - w + (1.0f - k) * 80;
  Rectangle r{x, 130, w, h};
  draw::shadow(r, 12, 18, Color{0, 0, 0, 120});
  draw::rounded(r, 12, alphaOf(Color{12, 15, 26, 236}, k));
  draw::rect({r.x, r.y, r.width, 8}, alphaOf(ti.color, k));
  if (ti.club) drawClubCrest(*ti.club, {r.x + 24, r.y + 28, 92, 92});
  drawTextBox(utf8::upper(ti.name), {r.x + 130, r.y + 30, r.width - 150, 52}, ts(Face::Display, 46, alphaOf(theme::text, k)),
              HAlign::Left, VAlign::Middle, 26);
  drawTextBox("ESCALAÇÃO  ·  " + ti.formation, {r.x + 130, r.y + 84, r.width - 150, 32},
              ts(Face::Heading, 26, alphaOf(theme::limeText, k)), HAlign::Left);
  // formation diagram (small pitch)
  Rectangle pitch{r.x + 24, r.y + 140, r.width - 48, 250};
  draw::rounded(pitch, 8, alphaOf(Color{24, 84, 44, 220}, k));
  draw::roundedOutline(pitch, 8, 2, alphaOf(Color{255, 255, 255, 90}, k));
  for (size_t i = 0; i < ti.starters.size() && i < ti.slots.size(); ++i) {
    const FormationSlot& sl = ti.slots[i];
    // slot coordinates: x 0 (left) .. 1 (right), y 0 (own goal) .. 1 (opponent goal); drawn attacking to the right
    Vector2 c{pitch.x + 22 + sl.y * (pitch.width - 44), pitch.y + 22 + sl.x * (pitch.height - 44)};
    draw::circle(c, 15, alphaOf(theme::fromRgb(i == 0 ? ti.keeperKit.primary : ti.kit.primary), k));
    draw::ring(c, 14, 16, alphaOf(WHITE, k * 0.8f));
    drawTextBox(std::to_string(ti.starters[i].number), {c.x - 16, c.y - 12, 32, 24},
                ts(Face::Heading, 18, alphaOf(theme::contrastText(i == 0 ? ti.keeperKit.primary : ti.kit.primary), k)), HAlign::Center);
  }
  // list
  float y = r.y + 404;
  for (size_t i = 0; i < ti.starters.size(); ++i) {
    const Player& p = ti.starters[i];
    float row = 33;
    float appear = std::clamp((t - 0.15f - i * 0.04f) / 0.25f, 0.0f, 1.0f) * k;
    if (static_cast<int>(i) == star_[static_cast<size_t>(team & 1)])
      draw::rounded({r.x + 16, y - 2, r.width - 32, row}, 4, alphaOf(Color{225, 242, 92, 40}, appear));
    drawTextBox(std::to_string(p.number), {r.x + 24, y, 44, row - 2}, ts(Face::Display, 24, alphaOf(theme::limeText, appear)),
                HAlign::Right);
    drawTextBox(p.shortName.empty() ? p.name : p.shortName, {r.x + 82, y, r.width - 190, row - 2},
                ts(Face::Heading, 24, alphaOf(theme::text, appear)), HAlign::Left, VAlign::Middle, 16);
    drawTextBox(posShort(p.mainPos()), {r.x + r.width - 96, y, 72, row - 2}, ts(Face::Heading, 20, alphaOf(theme::textSoft, appear)),
                HAlign::Right);
    y += row;
  }
  // player to watch
  int si = star_[static_cast<size_t>(team & 1)];
  if (si >= 0 && si < static_cast<int>(ti.starters.size())) {
    const Player& p = ti.starters[static_cast<size_t>(si)];
    Rectangle sb{r.x + w + 20 - (team == 0 ? 0 : w + 40 + 380), r.y + 40, 380, 150};
    if (team == 1) sb.x = r.x - 400;
    draw::rounded(sb, 10, alphaOf(Color{12, 15, 26, 236}, k));
    draw::rect({sb.x, sb.y + sb.height - 40, sb.width, 40}, alphaOf(Color{0, 0, 0, 90}, k));
    drawPlayerAvatar(p, si == 0 ? &ti.keeperKit : &ti.kit, {sb.x + 12, sb.y + 12, 98, 98}, true);
    drawTextBox(utf8::upper(p.shortName.empty() ? p.name : p.shortName), {sb.x + 124, sb.y + 18, sb.width - 136, 40},
                ts(Face::Display, 34, alphaOf(theme::text, k)), HAlign::Left, VAlign::Middle, 20);
    drawTextBox(str::fmt("%s  ·  %d", posShort(p.mainPos()).c_str(), p.overall()), {sb.x + 124, sb.y + 62, sb.width - 136, 30},
                ts(Face::Heading, 24, alphaOf(theme::textSoft, k)), HAlign::Left);
    drawTextBox("JOGADOR EM DESTAQUE", {sb.x, sb.y + sb.height - 40, sb.width, 40}, ts(Face::Heading, 24, alphaOf(theme::limeText, k)),
                HAlign::Center);
  }
}

void MatchHud::drawIntro(const MatchIntro& intro) {
  float t = intro.stageTime(), len = std::max(0.1f, intro.stageLength());
  if (const float veil = intro.veil(); veil > 0.004f)
    draw::rect(canvas::visibleArea(), Color{0, 0, 0, static_cast<unsigned char>(std::clamp(veil, 0.0f, 1.0f) * 255.0f)});
  if (const float scene = intro.trophySceneAmount(); scene > 0.004f) {
    // the scene of the trophy: the bars and the darker edges of the cinematics
    CineView v;
    v.letterbox = scene;
    v.vignette = 0.45f * scene;
    drawCinematicBars(v);
  }
  float fade = std::min(std::clamp(t / 0.4f, 0.0f, 1.0f), std::clamp((len - t) / 0.4f, 0.0f, 1.0f));
  switch (intro.stage()) {
    case IntroStage::Stadium: {
      Rectangle band{0, canvas::kHeight - 330, canvas::kWidth, 330};
      draw::gradientV(band, alphaOf(Color{5, 8, 23, 0}, fade), alphaOf(Color{5, 8, 23, 235}, fade));
      Rectangle below = canvas::visibleArea();
      if (below.y + below.height > canvas::kHeight)
        draw::rect({below.x, static_cast<float>(canvas::kHeight), below.width, below.y + below.height - canvas::kHeight},
                   alphaOf(Color{5, 8, 23, 235}, fade));
      Rectangle tab{(canvas::kWidth - 360) * 0.5f, canvas::kHeight - 268, 360, 38};
      draw::rounded(tab, 6, alphaOf(theme::lime, fade));
      drawTextBox(utf8::upper(competition_), tab, ts(Face::Heading, 26, alphaOf(theme::textOnLime, fade)), HAlign::Center,
                  VAlign::Middle, 16);
      float cx = canvas::kWidth * 0.5f;
      for (int k = 0; k < 2; ++k) {
        const TeamInfo& ti = teams_[static_cast<size_t>(k)];
        float dir = k == 0 ? -1.0f : 1.0f;
        if (ti.club) drawClubCrest(*ti.club, {cx + dir * 520 - 46, canvas::kHeight - 214, 92, 92});
        drawTextBox(utf8::upper(ti.name), {k == 0 ? cx - 460 : cx + 60, canvas::kHeight - 210, 400, 84},
                    ts(Face::Display, 64, alphaOf(theme::text, fade)), k == 0 ? HAlign::Right : HAlign::Left, VAlign::Middle, 30);
      }
      drawTextBox("x", {cx - 40, canvas::kHeight - 210, 80, 84}, ts(Face::Display, 56, alphaOf(theme::limeText, fade)), HAlign::Center);
      std::string where = stadium_ + (city_.empty() ? std::string() : "  ·  " + city_);
      drawTextBox(where, {0, canvas::kHeight - 116, canvas::kWidth, 36}, ts(Face::Heading, 28, alphaOf(theme::textSoft, fade)),
                  HAlign::Center);
      break;
    }
    case IntroStage::WalkOut: {
      // the match that decides a final: the stadium, then the competition in
      // the scene of its trophy, then the two finalists
      std::string title = utf8::upper(stadium_), sub = "As equipes entram em campo";
      float lift = 0.0f, width = 720.0f;
      if (intro.trophyOnShow()) {
        const float in = intro.trophySceneAt(), out = in + MatchIntro::kTrophyScene;
        const std::string which = matchStage_.empty() ? std::string("Final") : matchStage_;
        float from = 0.45f, to = in;
        if (t >= out) {
          from = out + 0.5f, to = len;
          title = utf8::upper(teams_[0].name + "  x  " + teams_[1].name);
          sub = competition_.empty() ? which : competition_ + "  ·  " + which;
        } else if (t >= in) {
          from = in + 0.3f, to = out;
          title = utf8::upper(competition_.empty() ? which : competition_);
          sub = (competition_.empty() ? std::string() : which + "  ·  ") + "O troféu em disputa";
          width = 540.0f;  // (beside the pedestal)
        }
        fade = std::min(std::clamp((t - from) / 0.4f, 0.0f, 1.0f), std::clamp((to - t) / 0.3f, 0.0f, 1.0f));
        lift = 28.0f * intro.trophySceneAmount();  // (above the bar)
      }
      Rectangle r{60, canvas::kHeight - 180 - lift, width, 96};
      draw::rounded(r, 10, alphaOf(Color{12, 15, 26, 220}, fade));
      draw::rect({r.x, r.y, 8, r.height}, alphaOf(theme::lime, fade));
      drawTextBox(title, {r.x + 28, r.y + 8, r.width - 40, 44}, ts(Face::Display, 38, alphaOf(theme::text, fade)), HAlign::Left,
                  VAlign::Middle, 22);
      drawTextBox(sub, {r.x + 28, r.y + 52, r.width - 40, 34}, ts(Face::Heading, 26, alphaOf(theme::textSoft, fade)), HAlign::Left);
      break;
    }
    case IntroStage::LineupHome: drawLineupCard(0, t); break;
    case IntroStage::LineupAway: drawLineupCard(1, t); break;
    default: break;
  }
}

void MatchHud::drawCeremony(const TitleCeremony& c) {
  const float fl = c.flash();
  if (fl > 0.01f) draw::rect(canvas::visibleArea(), Color{255, 255, 255, static_cast<unsigned char>(std::clamp(fl, 0.0f, 1.0f) * 255.0f)});
  const CeremonyCaption cap = c.caption();
  if (!cap.on) return;
  const float fade = cap.fade;
  const TeamInfo& champ = teams_[static_cast<size_t>(std::clamp(c.champion(), 0, 1))];
  const bool crest = champ.club && c.step() == CeremonyStep::Joy;
  const float h = cap.note.empty() ? 118.0f : 152.0f;
  Rectangle r{60, canvas::kHeight - 84 - h, crest ? 980.0f : 860.0f, h};
  draw::rounded(r, 10, alphaOf(Color{12, 15, 26, 228}, fade));
  draw::rect({r.x, r.y, 8, r.height}, alphaOf(theme::lime, fade));
  float x = r.x + 28;
  if (crest) {
    drawClubCrest(*champ.club, {x, r.y + 14, 90, 90});
    x += 108;
  }
  const float w = r.x + r.width - 20 - x;
  drawTextBox(cap.title, {x, r.y + 10, w, 52}, ts(Face::Display, 46, alphaOf(theme::text, fade)), HAlign::Left, VAlign::Middle, 24);
  drawTextBox(cap.subtitle, {x, r.y + 64, w, 36}, ts(Face::Heading, 28, alphaOf(theme::textSoft, fade)), HAlign::Left,
              VAlign::Middle, 18);
  if (!cap.note.empty())
    drawTextBox(cap.note, {x, r.y + 102, w, 34}, ts(Face::Body, 22, alphaOf(theme::limeText, fade)), HAlign::Left, VAlign::Middle, 15);
}

void MatchHud::drawSkipHint(const char* text, bool bottom) {
  TextStyle st = ts(Face::Heading, 24, theme::textSoft);
  float w = textWidth(text, st) + 36;
  Rectangle r{canvas::kWidth - w - 40, bottom ? canvas::kHeight - 40.0f - 42.0f - 118.0f : 40.0f, w, 42};
  draw::rounded(r, 8, Color{12, 15, 26, 200});
  drawTextBox(text, r, st, HAlign::Center);
}

void MatchHud::drawCinematicBars(const CineView& v) {
  const Rectangle area = canvas::visibleArea();
  // darkened edges (the dramatic shots)
  if (v.vignette > 0.01f) {
    auto alpha = [&](float k) { return static_cast<unsigned char>(std::clamp(k * v.vignette, 0.0f, 1.0f) * 255.0f); };
    const float side = area.width * 0.22f, top = area.height * 0.24f;
    draw::gradientH({area.x, area.y, side, area.height}, Color{0, 0, 0, alpha(0.85f)}, Color{0, 0, 0, 0});
    draw::gradientH({area.x + area.width - side, area.y, side, area.height}, Color{0, 0, 0, 0}, Color{0, 0, 0, alpha(0.85f)});
    draw::gradientV({area.x, area.y, area.width, top}, Color{0, 0, 0, alpha(0.6f)}, Color{0, 0, 0, 0});
    draw::gradientV({area.x, area.y + area.height - top, area.width, top}, Color{0, 0, 0, 0}, Color{0, 0, 0, alpha(0.6f)});
  }
  // the black bars of the cinematic shots
  if (v.letterbox > 0.01f) {
    const float h = area.height * kLetterboxBar * std::clamp(v.letterbox, 0.0f, 1.0f);
    draw::rect({area.x, area.y, area.width, h}, BLACK);
    draw::rect({area.x, area.y + area.height - h, area.width, h}, BLACK);
  }
}

void MatchHud::drawCinematic(const CineView& v, const std::string& skipKey, const std::string& controlKey) {
  const Rectangle area = canvas::visibleArea();
  // the replay's tag: what camera, slow motion, how far it has gone
  if (v.replay && v.wipe < 0.98f) {
    const char* angle = cineShotLabel(v.shot);
    TextStyle big = ts(Face::Display, 40, WHITE), small = ts(Face::BodyMedium, 22, theme::textSoft);
    float w = std::max(260.0f, textWidth(angle, small) + 60.0f);
    Rectangle r{area.x + area.width - w - 40.0f, area.y + 40.0f, w, 96.0f};
    draw::shadow(r, 10, 16, Color{0, 0, 0, 120});
    draw::slanted(r, 14.0f, Color{10, 13, 24, 225});
    draw::slanted({r.x, r.y, 12.0f, r.height}, 4.0f, theme::lime);
    drawTextBox("REPLAY", {r.x + 26, r.y + 6, r.width - 40, 48}, big, HAlign::Left);
    drawTextBox(angle, {r.x + 28, r.y + 52, r.width - 40, 28}, small, HAlign::Left);
    if (v.replaySpeed < 0.9f) {
      TextStyle chip = ts(Face::Heading, 18, theme::textOnLime);
      const char* slow = "CÂMERA LENTA";
      float cw = textWidth(slow, chip) + 22.0f;
      Rectangle c{r.x + r.width - cw - 18.0f, r.y + 14.0f, cw, 28.0f};
      draw::rounded(c, 6, theme::lime);
      drawTextBox(slow, c, chip, HAlign::Center);
    }
    Rectangle bar{r.x + 26, r.y + r.height - 10, r.width - 52, 4};
    draw::rect(bar, Color{255, 255, 255, 50});
    draw::rect({bar.x, bar.y, bar.width * std::clamp(v.replayProgress, 0.0f, 1.0f), bar.height}, theme::lime);
  }
  // the transition: two bands in the competition's colours sweep over the
  // screen, the competition's logo in the middle while it is covered
  if (v.wipe > 0.001f) {
    const float f = std::clamp(v.wipe, 0.0f, 1.0f);
    const float k = f * f * (3.0f - 2.0f * f);
    const Color main = leagueBadge_ ? leaguePrimary_ : Color{12, 18, 34, 255};
    const Color edge = leagueBadge_ ? leagueSecondary_ : theme::lime;
    const float slant = area.height * 0.35f;
    const float span = area.width + slant * 2.0f;
    const float x1 = area.x - slant + span * k;  // the leading edge of the band
    draw::Poly band{{area.x - slant, area.y}, {x1 + slant, area.y}, {x1, area.y + area.height}, {area.x - slant, area.y + area.height}};
    draw::poly(band, main);
    const float lead = 26.0f * (1.0f - k) + 6.0f;
    draw::Poly stripe{{x1 + slant, area.y}, {x1 + slant + lead, area.y}, {x1 + lead, area.y + area.height}, {x1, area.y + area.height}};
    if (k < 0.999f) draw::poly(stripe, edge);
    if (k > 0.72f) {
      const float t = std::clamp((k - 0.72f) / 0.28f, 0.0f, 1.0f);
      const float size = 220.0f * (0.85f + 0.15f * t);
      Rectangle box = draw::center(area, size, size);
      if (leagueBadge_) {
        drawLeagueBadge(leagueShort_, leaguePrimary_, leagueSecondary_, leagueImage_, box);
      } else {
        // an original mark for friendlies: no third-party logo
        Vector2 c{box.x + box.width * 0.5f, box.y + box.height * 0.5f};
        draw::circle(c, size * 0.5f, edge);
        draw::circle(c, size * 0.44f, main);
        drawTextBox("RSF", {box.x, c.y - size * 0.26f, box.width, size * 0.32f}, ts(Face::Display, size * 0.3f, WHITE), HAlign::Center);
        drawTextBox("27", {box.x, c.y + size * 0.02f, box.width, size * 0.26f}, ts(Face::Display, size * 0.24f, edge), HAlign::Center);
      }
      drawTextBox(utf8::upper(competition_), {area.x, box.y + box.height + 18.0f, area.width, 40.0f}, ts(Face::Heading, 30, WHITE),
                  HAlign::Center);
    }
  }
  // the skip key, once the scene can be skipped
  if (v.skippable && v.scene != SceneKind::None && !skipKey.empty() && v.wipe < 0.5f && v.camera)
    drawSkipHint(("[" + skipKey + "] " + v.skipLabel).c_str(), true);
  // what the player does in the scene (his goal: run the scorer where he
  // wants, then the key celebrates), in the middle at the bottom
  if (v.control && !controlKey.empty() && v.wipe < 0.5f) {
    const std::string keyText = "[" + controlKey + "]";
    const std::string label = utf8::upper(v.controlLabel);
    TextStyle kst = ts(Face::Heading, 26, theme::textOnLime), lst = ts(Face::Heading, 26, WHITE);
    const float kw = textWidth(keyText, kst) + 28.0f, lw = textWidth(label, lst) + 36.0f;
    const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(GetTime()) * 2.0f * PI * 0.8f);
    Rectangle r{(canvas::kWidth - kw - lw) * 0.5f, canvas::kHeight - 40.0f - 52.0f - 150.0f, kw + lw, 52.0f};
    draw::shadow(r, 10, 14, Color{0, 0, 0, 110});
    draw::rounded(r, 10, Color{10, 13, 24, 220});
    Rectangle k{r.x + 6.0f, r.y + 6.0f, kw - 6.0f, r.height - 12.0f};
    draw::rounded(k, 8, ColorLerp(theme::lime, WHITE, 0.25f * pulse));
    drawTextBox(keyText, k, kst, HAlign::Center);
    drawTextBox(label, {r.x + kw, r.y, lw, r.height}, lst, HAlign::Center);
  }
}

Rectangle MatchHud::drawSummary(const Match& m, bool fullTime) {
  // the panel grows with the scorers list (up to four lines per team)
  int lines[2] = {0, 0};
  for (const GoalRecord& g : m.stats.goals) lines[g.team & 1] = std::min(4, lines[g.team & 1] + 1);
  int scorerLines = std::max(lines[0], lines[1]);
  float statsOffset = 286.0f + (scorerLines > 0 ? 26.0f * scorerLines + 16.0f : 0.0f);
  float height = statsOffset + 11 * 40.0f + 12.0f;
  float top = std::max(40.0f, (canvas::kHeight - (height + 24.0f + 70.0f)) * 0.5f);
  Rectangle r{(canvas::kWidth - 1060) * 0.5f, top, 1060, height};
  draw::gradientV(canvas::visibleArea(), Color{5, 8, 23, 120}, Color{5, 8, 23, 200});
  draw::shadow(r, 14, 22, Color{0, 0, 0, 140});
  draw::rounded(r, 14, Color{12, 15, 26, 242});
  draw::rect({r.x, r.y, r.width, 8}, theme::lime);
  drawTextBox(fullTime ? "FIM DE JOGO" : "INTERVALO", {r.x, r.y + 24, r.width, 48}, ts(Face::Display, 44, theme::limeText),
              HAlign::Center);
  drawTextBox(utf8::upper(competition_), {r.x, r.y + 70, r.width, 30}, ts(Face::Heading, 24, theme::textSoft), HAlign::Center);
  float cx = r.x + r.width * 0.5f;
  for (int t = 0; t < 2; ++t) {
    const TeamInfo& ti = teams_[static_cast<size_t>(t)];
    float dir = t == 0 ? -1.0f : 1.0f;
    if (ti.club) drawClubCrest(*ti.club, {cx + dir * 330 - 50, r.y + 112, 100, 100});
    drawTextBox(utf8::upper(ti.name), {t == 0 ? r.x + 30 : cx + 130, r.y + 222, 360, 40}, ts(Face::Display, 32, theme::text),
                t == 0 ? HAlign::Right : HAlign::Left, VAlign::Middle, 20);
  }
  drawTextBox(str::fmt("%d  -  %d", m.teams[0].score, m.teams[1].score), {cx - 160, r.y + 120, 320, 96},
              ts(Face::Display, 92, theme::text), HAlign::Center);
  // scorers
  if (m.stats.goals.empty())
    drawTextBox("Sem gols", {cx - 160, r.y + 222, 320, 40}, ts(Face::Heading, 26, theme::textMuted), HAlign::Center);
  float gy[2] = {r.y + 276, r.y + 276};
  for (const GoalRecord& g : m.stats.goals) {
    int t = g.team & 1;
    if (gy[t] > r.y + 276 + 26 * 3 + 1) continue;
    std::string line = g.scorerName + "  " + minuteText(g.minute, g.added) + (g.ownGoal ? " (GC)" : g.penalty ? " (P)" : "");
    drawTextBox(line, {t == 0 ? r.x + 30 : cx + 130, gy[t], 360, 26}, ts(Face::Heading, 22, theme::textSoft),
                t == 0 ? HAlign::Right : HAlign::Left);
    gy[t] += 26;
  }
  // stats
  const TeamStats& a = m.stats.team[0];
  const TeamStats& b = m.stats.team[1];
  struct Row {
    const char* label;
    int va, vb;
    bool percent;
  };
  int passA = a.passes > 0 ? (100 * a.passesCompleted) / a.passes : 0;
  int passB = b.passes > 0 ? (100 * b.passesCompleted) / b.passes : 0;
  const Row rows[] = {{"Posse de bola", m.stats.possessionPercent(0), m.stats.possessionPercent(1), true},
                      {"Finalizações", a.shots, b.shots, false},
                      {"No alvo", a.shotsOnTarget, b.shotsOnTarget, false},
                      {"Passes certos", passA, passB, true},
                      {"Desarmes", a.tacklesWon, b.tacklesWon, false},
                      {"Faltas", a.fouls, b.fouls, false},
                      {"Escanteios", a.corners, b.corners, false},
                      {"Impedimentos", a.offsides, b.offsides, false},
                      {"Defesas", a.saves, b.saves, false},
                      {"Cartões", a.yellow + a.red, b.yellow + b.red, false},
                      {"Substituições", a.substitutions, b.substitutions, false}};
  float y = r.y + statsOffset;
  for (const Row& row : rows) {
    drawTextBox(row.label, {cx - 160, y, 320, 30}, ts(Face::Heading, 24, theme::textSoft), HAlign::Center);
    std::string va = row.percent ? str::fmt("%d%%", row.va) : std::to_string(row.va);
    std::string vb = row.percent ? str::fmt("%d%%", row.vb) : std::to_string(row.vb);
    drawTextBox(va, {cx - 420, y, 120, 30}, ts(Face::Display, 28, theme::limeText), HAlign::Right);
    drawTextBox(vb, {cx + 300, y, 120, 30}, ts(Face::Display, 28, theme::lightBlue), HAlign::Left);
    float tot = static_cast<float>(std::max(1, row.va + row.vb));
    Rectangle bar{cx - 290, y + 32, 580, 6};
    draw::rounded(bar, 3, Color{255, 255, 255, 26});
    float split = bar.width * row.va / tot;
    if (row.va + row.vb > 0) {
      draw::rounded({bar.x, bar.y, std::max(0.0f, split - 2), bar.height}, 3, theme::lime);
      draw::rounded({bar.x + split + 2, bar.y, std::max(0.0f, bar.width - split - 2), bar.height}, 3, theme::lightBlue);
    }
    y += 40;
  }
  return r;
}

}  // namespace rsf::matchday
