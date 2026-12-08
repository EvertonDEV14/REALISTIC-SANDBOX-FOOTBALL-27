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

const char* restartTitle(RestartKind k) {
  switch (k) {
    case RestartKind::ThrowIn: return "LATERAL";
    case RestartKind::Corner: return "ESCANTEIO";
    case RestartKind::GoalKick: return "TIRO DE META";
    case RestartKind::FreeKick: return "TIRO LIVRE";
    case RestartKind::IndirectFreeKick: return "TIRO LIVRE INDIRETO";
    case RestartKind::Penalty: return "PÊNALTI!";
    case RestartKind::DropBall: return "BOLA AO CHÃO";
    default: return "";
  }
}

void slantBox(Rectangle r, Color c) { draw::slanted(r, r.height * 0.25f, c); }

}  // namespace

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
    ti.formation = sh.formationId;
  }
  competition_ = b.competition;
  stadium_ = b.stadiumName;
  city_ = b.stadiumCity;
  star_ = b.starPlayer;
  messages_.clear();
}

void MatchHud::push(std::string title, std::string detail, Color accent, float duration, bool big) {
  if (!messages_.empty() && messages_.back().title == title && messages_.back().detail == detail) return;
  Message msg;
  msg.title = std::move(title);
  msg.detail = std::move(detail);
  msg.accent = accent;
  msg.duration = duration;
  msg.big = big;
  if (big) messages_.clear();
  messages_.push_back(std::move(msg));
  while (messages_.size() > 3) messages_.pop_front();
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
  auto teamColor = [&](int t) { return t == 0 || t == 1 ? teams_[static_cast<size_t>(t)].color : theme::lime; };
  switch (e.type) {
    case EventType::Goal: {
      const GoalRecord* g = m.stats.goals.empty() ? nullptr : &m.stats.goals.back();
      std::string detail;
      if (g) {
        detail = (g->scorerName.empty() ? playerName(m, e.player) : g->scorerName) + "  " + minuteText(g->minute, g->added);
        if (g->ownGoal) detail += "  (gol contra)";
        else if (g->penalty) detail += "  (pênalti)";
        else if (!g->assistName.empty()) detail += "  ·  assistência: " + g->assistName;
      } else {
        detail = playerName(m, e.player);
      }
      push("GOL!", detail, teamColor(e.team), 4.5f, true);
      break;
    }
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
    case EventType::Save:
      if (e.value > 18.0f) push("DEFESA!", playerName(m, e.player), teamColor(e.team), 1.6f);
      break;
    case EventType::Post:
    case EventType::Crossbar:
      push(e.type == EventType::Post ? "NA TRAVE!" : "NO TRAVESSÃO!", std::string(), theme::warning, 1.8f);
      break;
    case EventType::HalfTime:
      push("FIM DO PRIMEIRO TEMPO", std::string(), theme::lime, 2.5f, true);
      break;
    case EventType::FullTime:
      push("FIM DE JOGO", std::string(), theme::lime, 2.5f, true);
      break;
    default:
      break;
  }
}

void MatchHud::update(const Match& m, float dt) {
  time_ += dt;
  for (auto& msg : messages_) msg.age += dt;
  while (!messages_.empty() && messages_.front().age > messages_.front().duration) messages_.pop_front();
  // restarts announced when the referee gives them
  RestartKind rk = m.phase() == Phase::Restart ? m.restart.kind : RestartKind::None;
  if (rk != lastRestart_ && rk != RestartKind::None && rk != RestartKind::Kickoff) {
    std::string who = m.restart.team == 0 || m.restart.team == 1 ? teams_[static_cast<size_t>(m.restart.team)].name : "";
    push(restartTitle(rk), who, rk == RestartKind::Penalty ? theme::tabRed : theme::lightBlue,
         rk == RestartKind::Penalty ? 3.0f : 2.2f);
  }
  lastRestart_ = rk;
  if (m.addedMinutes() > 0 && m.addedMinutes() != lastAdded_) {
    push("ACRÉSCIMOS", str::fmt("+%d minuto%s", m.addedMinutes(), m.addedMinutes() > 1 ? "s" : ""), theme::lime, 3.0f);
  }
  lastAdded_ = m.addedMinutes();
  if (m.phase() == Phase::Kickoff && lastPhase_ == Phase::HalfTime) push("SEGUNDO TEMPO", std::string(), theme::lime, 2.0f);
  lastPhase_ = m.phase();
}

// ---------------------------------------------------------------------------
// In-play HUD
// ---------------------------------------------------------------------------
void MatchHud::drawScoreboard(const Match& m, const HudPrefs& prefs, float s, float a) {
  float clockW = 112 * s, teamW = 108 * s, scoreW = 104 * s, h = 46 * s, gap = 6 * s;
  float total = clockW + gap + teamW * 2 + scoreW;
  float x = 40 * s, y = 34 * s;
  if (prefs.scorePos == 1) x = (canvas::kWidth - total) * 0.5f;
  else if (prefs.scorePos == 2) x = canvas::kWidth - total - 40 * s;
  // clock (+ added time)
  Rectangle clock{x, y, clockW, h};
  draw::rounded(clock, 8 * s, alphaOf(Color{14, 17, 28, 235}, a));
  drawTextBox(clockText(m), clock, ts(Face::Display, 34 * s, alphaOf(theme::text, a)), HAlign::Center);
  if (m.addedMinutes() > 0) {
    Rectangle add{x + clockW - 34 * s, y + h + 4 * s, 40 * s, 24 * s};
    draw::rounded(add, 5 * s, alphaOf(theme::lime, a));
    drawTextBox(str::fmt("+%d", m.addedMinutes()), add, ts(Face::Heading, 20 * s, alphaOf(theme::textOnLime, a)), HAlign::Center);
  }
  Rectangle half{x, y + h + 4 * s, 64 * s, 24 * s};
  draw::rounded(half, 5 * s, alphaOf(Color{14, 17, 28, 200}, a));
  drawTextBox(m.half() == 1 ? "1º T" : "2º T", half, ts(Face::Heading, 19 * s, alphaOf(theme::textSoft, a)), HAlign::Center);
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
  }
  Rectangle score{bx + teamW, y, scoreW, h};
  draw::rect(score, alphaOf(Color{14, 17, 28, 240}, a));
  drawTextBox(str::fmt("%d - %d", m.teams[0].score, m.teams[1].score), score, ts(Face::Display, 34 * s, alphaOf(theme::text, a)),
              HAlign::Center);
}

void MatchHud::drawPlayerPanel(const Match& m, int i, bool right, float power, const char* kickLabel, const HudPrefs& prefs,
                               float s, float a) {
  (void)prefs;
  if (i < 0 || i >= static_cast<int>(m.players.size())) return;
  const MatchPlayer& mp = m.players[static_cast<size_t>(i)];
  const TeamInfo& ti = teams_[static_cast<size_t>(mp.team & 1)];
  float w = 400 * s, h = 74 * s, crest = 74 * s;
  float y = canvas::kHeight - h - 30 * s;
  float x = right ? canvas::kWidth - 40 * s - w - crest - 6 * s : 40 * s;
  Rectangle crestBox{right ? x + w + 6 * s : x, y, crest, h};
  Rectangle panel{right ? x : x + crest + 6 * s, y, w, h};
  draw::rounded(crestBox, 6 * s, alphaOf(ti.color, a * 0.9f));
  if (ti.club) drawClubCrest(*ti.club, {crestBox.x + 6 * s, crestBox.y + 6 * s, crestBox.width - 12 * s, crestBox.height - 12 * s});
  draw::rounded(panel, 6 * s, alphaOf(Color{12, 15, 26, 232}, a));
  draw::rect({panel.x, panel.y, panel.width, 5 * s}, alphaOf(ti.color, a));
  // miniface
  Rectangle face{right ? panel.x + panel.width - 66 * s : panel.x + 6 * s, panel.y + 9 * s, 60 * s, 60 * s};
  drawPlayerAvatar(mp.info, mp.keeper ? &ti.keeperKit : &ti.kit, face, true);
  float tx = right ? panel.x + 12 * s : face.x + face.width + 12 * s;
  float tw = panel.width - face.width - 30 * s;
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
  Color ec = e > 0.6f ? theme::success : e > 0.35f ? theme::warning : theme::danger;
  Rectangle fill{right ? bar.x + bar.width * (1.0f - e) : bar.x, bar.y, bar.width * e, bar.height};
  draw::rounded(fill, 4 * s, alphaOf(ec, a));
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

void MatchHud::drawMessages(float s, float a) {
  if (messages_.empty()) return;
  const Message& msg = messages_.back();
  float fadeIn = std::clamp(msg.age / 0.18f, 0.0f, 1.0f), fadeOut = std::clamp((msg.duration - msg.age) / 0.35f, 0.0f, 1.0f);
  float k = std::min(fadeIn, fadeOut) * a;
  if (k <= 0.01f) return;
  if (msg.big) {
    float w = 760 * s, h = 132 * s;
    Rectangle r{(canvas::kWidth - w) * 0.5f, 170 * s - (1.0f - fadeIn) * 30 * s, w, h};
    slantBox({r.x - 8 * s, r.y + 8 * s, r.width, r.height}, alphaOf(Color{0, 0, 0, 120}, k));
    slantBox(r, alphaOf(Color{12, 15, 26, 238}, k));
    draw::rect({r.x + 20 * s, r.y + r.height - 8 * s, r.width - 40 * s, 6 * s}, alphaOf(msg.accent, k));
    drawTextBox(msg.title, {r.x, r.y + 6 * s, r.width, 74 * s}, ts(Face::Display, 72 * s, alphaOf(msg.accent, k)), HAlign::Center);
    drawTextBox(msg.detail, {r.x + 20 * s, r.y + 80 * s, r.width - 40 * s, 36 * s}, ts(Face::Heading, 30 * s, alphaOf(theme::text, k)),
                HAlign::Center, VAlign::Middle, 18 * s);
    return;
  }
  float w = 520 * s, h = msg.detail.empty() ? 54 * s : 82 * s;
  Rectangle r{(canvas::kWidth - w) * 0.5f, 128 * s - (1.0f - fadeIn) * 20 * s, w, h};
  draw::rounded(r, 8 * s, alphaOf(Color{12, 15, 26, 228}, k));
  draw::rect({r.x, r.y, 8 * s, r.height}, alphaOf(msg.accent, k));
  drawTextBox(msg.title, {r.x + 22 * s, r.y + 6 * s, r.width - 36 * s, 42 * s}, ts(Face::Display, 38 * s, alphaOf(theme::text, k)),
              HAlign::Center);
  if (!msg.detail.empty())
    drawTextBox(msg.detail, {r.x + 22 * s, r.y + 46 * s, r.width - 36 * s, 28 * s}, ts(Face::Heading, 24 * s, alphaOf(theme::textSoft, k)),
                HAlign::Center, VAlign::Middle, 16 * s);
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
                    const HudPrefs& prefs, bool penaltyView) {
  float s = prefs.scale, a = prefs.opacity;
  int controlled = m.config().humanTeam >= 0 ? m.controlled() : -1;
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
  if (prefs.radar && !penaltyView) drawRadar(m, prefs, s, a);
  if (prefs.messages) drawMessages(s, a);
  if (penaltyView && m.phase() == Phase::Restart && m.restart.kind == RestartKind::Penalty && m.config().humanTeam >= 0) {
    bool shooting = m.restart.team == m.config().humanTeam;
    auto key = [&](controls::Cmd c) { return controls::bindingLabel(map.get(c, 0)); };
    std::string hint =
        shooting ? "Mire com o mouse dentro do gol e segure [" + key(controls::Cmd::Shoot) + "] para dar força ao chute"
                 : "Escolha o salto do goleiro: [" + key(controls::Cmd::MoveLeft) + "] / [" + key(controls::Cmd::MoveRight) + "] canto, [" +
                       key(controls::Cmd::MoveUp) + "] alto, [" + key(controls::Cmd::MoveDown) + "] rasteiro";
    Rectangle r{(canvas::kWidth - 1100) * 0.5f, canvas::kHeight - 210, 1100, 46};
    draw::rounded(r, 8, alphaOf(Color{12, 15, 26, 210}, a));
    drawTextBox(hint, r, ts(Face::Heading, 26, alphaOf(theme::text, a)), HAlign::Center, VAlign::Middle, 18);
  }
  // Any other restart of the player's team waits for the player: say how to take it.
  const match::RestartState& rs = m.restart;
  if (!penaltyView && controlled >= 0 && (m.phase() == Phase::Restart || m.phase() == Phase::Kickoff) &&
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
  const Formation& f = formationById(ti.formation);
  for (size_t i = 0; i < ti.starters.size() && i < f.slots.size(); ++i) {
    const FormationSlot& sl = f.slots[i];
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
      Rectangle r{60, canvas::kHeight - 180, 720, 96};
      draw::rounded(r, 10, alphaOf(Color{12, 15, 26, 220}, fade));
      draw::rect({r.x, r.y, 8, r.height}, alphaOf(theme::lime, fade));
      drawTextBox(utf8::upper(stadium_), {r.x + 28, r.y + 8, r.width - 40, 44}, ts(Face::Display, 38, alphaOf(theme::text, fade)),
                  HAlign::Left, VAlign::Middle, 22);
      drawTextBox("As equipes entram em campo", {r.x + 28, r.y + 52, r.width - 40, 34}, ts(Face::Heading, 26, alphaOf(theme::textSoft, fade)),
                  HAlign::Left);
      break;
    }
    case IntroStage::LineupHome: drawLineupCard(0, t); break;
    case IntroStage::LineupAway: drawLineupCard(1, t); break;
    default: break;
  }
}

void MatchHud::drawSkipHint(const char* text) {
  TextStyle st = ts(Face::Heading, 24, theme::textSoft);
  float w = textWidth(text, st) + 36;
  Rectangle r{canvas::kWidth - w - 40, 40, w, 42};
  draw::rounded(r, 8, Color{12, 15, 26, 200});
  drawTextBox(text, r, st, HAlign::Center);
}

Rectangle MatchHud::drawSummary(const Match& m, bool fullTime) {
  // the panel grows with the scorers list (up to four lines per team)
  int lines[2] = {0, 0};
  for (const GoalRecord& g : m.stats.goals) lines[g.team & 1] = std::min(4, lines[g.team & 1] + 1);
  int scorerLines = std::max(lines[0], lines[1]);
  float statsOffset = 286.0f + (scorerLines > 0 ? 26.0f * scorerLines + 16.0f : 0.0f);
  float height = statsOffset + 10 * 40.0f + 12.0f;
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
                      {"Cartões", a.yellow + a.red, b.yellow + b.red, false}};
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
