#include "match/Tactics.hpp"

#include <cmath>

namespace rsf::match {

namespace {

struct RoleInfo {
  const char* name;
  const char* description;
  // absolute values; a slot uses the difference from its position's natural role
  float attackDepth, defendDepth, width, runs, shoot, dribble, pass, through, cross, sweep;
};

const RoleInfo kRoles[kRoleCount] = {
    {"Goleiro", "Fica perto da linha do gol e protege a meta.", 0, 0, 1, 0, 0, 0, 0, 0, 0, 0},
    {"Goleiro líbero", "Joga mais adiantado atrás de uma defesa alta para cortar os lançamentos.", 0, 0, 1, 0, 0, 0, 0, 0, 0,
     1},
    {"Zagueiro", "Defende a área e marca os atacantes.", 0, 0, 1, 0, 0, 0, 0, 0, 0, 0},
    {"Zagueiro com saída", "Sai jogando com a bola e procura os passes para a frente.", 4, 1, 1, 0, 0, 0.15f, 0.05f, 0.12f, 0, 0},
    {"Zagueiro de cobertura", "Joga um pouco atrás da linha e cobre o espaço às costas dela.", -3, -3, 1, 0, 0, -0.1f, 0,
     -0.05f, 0, 0},
    {"Lateral", "Defende o seu lado e apoia o ataque com equilíbrio.", 0, 0, 1, 0, 0, 0, 0, 0, 0, 0},
    {"Lateral ofensivo", "Sobe pelo lado, passa do ponta e cruza na área.", 9, 2, 1.06f, 0.8f, 0, 0.08f, 0, 0, 0.15f, 0},
    {"Lateral defensivo", "Fica com a linha de defesa e quase não sobe.", -6, -2, 0.92f, 0, 0, -0.1f, 0.05f, 0, -0.05f, 0},
    {"Volante", "Protege a defesa, não entra na área e prefere o passe seguro.", -5, -3, 0.85f, 0, -0.2f, -0.12f, 0.1f, -0.1f,
     0, 0},
    {"Meio-campista central", "Defende e ataca; às vezes chega de trás na área.", 0, 0, 1, 0.35f, 0, 0, 0, 0, 0, 0},
    {"Meia ofensivo", "Joga entre as linhas, infiltra, finaliza e dá passes em profundidade.", 5, 2, 0.9f, 1.0f, 0.12f, 0.08f,
     0, 0.12f, 0, 0},
    {"Meia aberto", "Joga pelo lado, acompanha o lateral adversário e cruza.", 0, 0, 1, 1.0f, 0, 0, 0, 0, 0.1f, 0},
    {"Ponta", "Fica aberto e adiantado, parte para o drible e cruza.", 3, 2, 1.08f, 1.0f, 0, 0.12f, 0, 0, 0.15f, 0},
    {"Ponta por dentro", "Sai do lado para o meio para finalizar.", 3, 2, 0.7f, 1.2f, 0.18f, 0.1f, 0, 0, -0.15f, 0},
    {"Centroavante", "Referência do ataque: segura a bola e finaliza.", 0, 0, 1, 1.0f, 0, 0, 0, 0, 0, 0},
    {"Atacante de área", "Vive na área, no ombro do último zagueiro, e finaliza muito.", 3, 3, 0.85f, 1.3f, 0.25f, -0.1f,
     -0.08f, 0, 0, 0},
    {"Falso 9", "Recua para o meio-campo, arma o jogo e abre espaço para quem chega.", -9, -2, 1, 0.3f, -0.1f, 0.1f, 0.15f,
     0.1f, 0, 0},
};

using R = PlayerRole;
const PlayerRole kGk[] = {R::Keeper, R::SweeperKeeper};
const PlayerRole kCb[] = {R::CentreBack, R::BallPlayingDefender, R::CoveringDefender};
const PlayerRole kFb[] = {R::FullBack, R::AttackingFullBack, R::DefensiveFullBack};
const PlayerRole kDm[] = {R::DefensiveMidfielder, R::CentralMidfielder, R::AttackingMidfielder};
const PlayerRole kCm[] = {R::CentralMidfielder, R::AttackingMidfielder, R::DefensiveMidfielder};
const PlayerRole kAm[] = {R::AttackingMidfielder, R::CentralMidfielder, R::DefensiveMidfielder};
const PlayerRole kWm[] = {R::WideMidfielder, R::Winger, R::InsideForward};
const PlayerRole kWf[] = {R::Winger, R::InsideForward, R::WideMidfielder};
const PlayerRole kSt[] = {R::Striker, R::Poacher, R::FalseNine};

const RoleInfo& info(PlayerRole r) {
  int i = static_cast<int>(r);
  return kRoles[(i >= 0 && i < kRoleCount) ? i : 0];
}

// Forward runs before roles existed: forwards, attacking and wide midfielders.
float legacyRuns(Pos p) {
  return (p == Pos::ST || p == Pos::LW || p == Pos::RW || p == Pos::CAM || p == Pos::LM || p == Pos::RM) ? 1.0f : 0.0f;
}

}  // namespace

const char* roleName(PlayerRole r) { return info(r).name; }
const char* roleDescription(PlayerRole r) { return info(r).description; }

std::span<const PlayerRole> rolesFor(Pos p) {
  switch (p) {
    case Pos::GK: return kGk;
    case Pos::CB: return kCb;
    case Pos::RB:
    case Pos::LB:
    case Pos::RWB:
    case Pos::LWB: return kFb;
    case Pos::CDM: return kDm;
    case Pos::CM: return kCm;
    case Pos::CAM: return kAm;
    case Pos::RM:
    case Pos::LM: return kWm;
    case Pos::RW:
    case Pos::LW: return kWf;
    case Pos::ST: return kSt;
  }
  return kCm;
}

PlayerRole naturalRole(Pos p) { return rolesFor(p).front(); }

bool roleFits(Pos p, PlayerRole r) {
  for (PlayerRole x : rolesFor(p))
    if (x == r) return true;
  return false;
}

RoleTuning roleTuning(Pos slotPos, PlayerRole role) {
  RoleTuning t;
  PlayerRole nat = naturalRole(slotPos);
  if (!roleFits(slotPos, role) || role == nat) {
    t.runs = legacyRuns(slotPos);
    return t;
  }
  const RoleInfo& a = info(role);
  const RoleInfo& n = info(nat);
  t.attackDepth = a.attackDepth - n.attackDepth;
  t.defendDepth = a.defendDepth - n.defendDepth;
  t.width = a.width / n.width;
  t.runs = a.runs;
  t.shoot = a.shoot - n.shoot;
  t.dribble = a.dribble - n.dribble;
  t.pass = a.pass - n.pass;
  t.through = a.through - n.through;
  t.cross = a.cross - n.cross;
  t.sweep = a.sweep - n.sweep;
  return t;
}

Pos posForSpot(Vector2 s) {
  bool left = s.x < 0.5f;
  bool wide = s.x < 0.25f || s.x > 0.75f;
  bool veryWide = s.x < 0.14f || s.x > 0.86f;
  if (s.y < 0.31f) return wide ? (left ? Pos::LB : Pos::RB) : Pos::CB;
  if (s.y < 0.44f || (s.y < 0.50f && veryWide)) return wide ? (left ? Pos::LWB : Pos::RWB) : Pos::CDM;
  if (s.y < 0.58f) return wide ? (left ? Pos::LM : Pos::RM) : Pos::CM;
  if (s.y < 0.71f) return wide ? (left ? Pos::LM : Pos::RM) : Pos::CAM;
  return wide ? (left ? Pos::LW : Pos::RW) : Pos::ST;
}

Vector2 clampSpot(Vector2 s) { return Vector2{clampf(s.x, kShapeMinX, kShapeMaxX), clampf(s.y, kShapeMinY, kShapeMaxY)}; }

namespace {

bool roomAt(const Shape& shape, const std::array<bool, 11>& used, int slot, Vector2 p) {
  for (int k = 1; k < 11; ++k) {
    if (k == slot || !used[static_cast<size_t>(k)]) continue;
    Vector2 q = shape[static_cast<size_t>(k)];
    float dx = p.x - q.x, dy = p.y - q.y;
    if (dx * dx + dy * dy < kShapeMinGap * kShapeMinGap - 1e-6f) return false;
  }
  return true;
}

}  // namespace

bool resolveSpot(const Shape& shape, const std::array<bool, 11>& used, int slot, Vector2 want, Vector2* out) {
  Vector2 cur = (slot >= 0 && slot < 11) ? shape[static_cast<size_t>(slot)] : want;
  if (out) *out = cur;
  if (slot <= 0 || slot >= 11) return false;  // the goalkeeper stays in goal
  Vector2 w = clampSpot(want);
  if (roomAt(shape, used, slot, w)) {
    if (out) *out = w;
    return true;
  }
  // the nearest free spot on rings around the one asked for
  constexpr int kDirs = 32;
  for (int ring = 1; ring <= 40; ++ring) {
    float r = 0.0075f * static_cast<float>(ring);
    bool found = false;
    Vector2 best{0, 0};
    float bestD = 1e9f;
    for (int k = 0; k < kDirs; ++k) {
      float a = 2.0f * PI * static_cast<float>(k) / kDirs;
      Vector2 c = clampSpot(Vector2{w.x + std::cos(a) * r, w.y + std::sin(a) * r});
      if (!roomAt(shape, used, slot, c)) continue;
      float d = (c.x - w.x) * (c.x - w.x) + (c.y - w.y) * (c.y - w.y);
      if (d < bestD) {
        bestD = d;
        best = c;
        found = true;
      }
    }
    if (found) {
      if (out) *out = best;
      return true;
    }
  }
  return false;
}

}  // namespace rsf::match
