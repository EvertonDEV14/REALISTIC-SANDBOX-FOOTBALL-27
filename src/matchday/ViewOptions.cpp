#include "matchday/ViewOptions.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "core/Strings.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "render/MatchCamera.hpp"
#include "ui/Widgets.hpp"

namespace rsf::matchday {

namespace {

std::string pct(float v) { return str::fmt("%d%%", static_cast<int>(v * 100.0f + 0.5f)); }

const char* const kScorePos[] = {"Superior esquerdo", "Superior central", "Superior direito"};
const char* const kRadarPos[] = {"Inferior central", "Inferior esquerdo", "Inferior direito", "Superior direito"};

Color fade(Color c, float a) {
  c.a = static_cast<unsigned char>(std::clamp(c.a * a, 0.0f, 255.0f));
  return c;
}

bool overlaps(const Rectangle& a, const Rectangle& b) {
  return a.width > 0 && b.width > 0 && a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
}

// Liang-Barsky clipping of a segment to a rectangle (false when outside).
bool clipSegment(Vector2& a, Vector2& b, const Rectangle& r) {
  float t0 = 0.0f, t1 = 1.0f, dx = b.x - a.x, dy = b.y - a.y;
  const float p[4] = {-dx, dx, -dy, dy};
  const float q[4] = {a.x - r.x, r.x + r.width - a.x, a.y - r.y, r.y + r.height - a.y};
  for (int i = 0; i < 4; ++i) {
    if (p[i] == 0.0f) {
      if (q[i] < 0.0f) return false;
      continue;
    }
    float t = q[i] / p[i];
    if (p[i] < 0.0f) t0 = std::max(t0, t);
    else t1 = std::min(t1, t);
    if (t0 > t1) return false;
  }
  Vector2 a0 = a;
  a = {a0.x + t0 * dx, a0.y + t0 * dy};
  b = {a0.x + t1 * dx, a0.y + t1 * dy};
  return true;
}

void clippedLine(Vector2 a, Vector2 b, float thick, Color c, const Rectangle& clip) {
  if (clipSegment(a, b, clip)) DrawLineEx(a, b, thick, c);
}

uint32_t hash(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352dU;
  x ^= x >> 15;
  x *= 0x846ca68bU;
  x ^= x >> 16;
  return x;
}
float unit(uint32_t seed) { return static_cast<float>(hash(seed) & 0xFFFF) / 65535.0f; }

}  // namespace

bool viewOptions(Settings& s, Rectangle area, const DescribeFn& describe) {
  bool changed = false;
  float colW = (area.width - 40.0f) / 2.0f;
  auto tell = [&](WidgetId id, const char* title, const char* help) {
    if (describe) describe(id, title, help);
  };
  float y = area.y;
  auto left = [&] {
    Rectangle r{area.x, y, colW, 66};
    y += 78;
    return r;
  };
  WidgetId id = wid("vo.style");
  if (int d = widgets::selector(id, left(), "Câmera", render::cameraStyleLabel(s.cameraStyle))) {
    s.cameraStyle = (s.cameraStyle + d + render::kCameraStyleCount) % render::kCameraStyleCount;
    changed = true;
  }
  tell(id, "Câmera",
       "Transmissão: lateral e elevada, como na TV. Alta: mais distante, mostra mais do campo para planejar as jogadas. "
       "Próxima: perto da bola, com mais detalhes dos jogadores. A câmera não altera a física nem a jogabilidade.");
  id = wid("vo.height");
  changed |= widgets::slider(id, left(), "Altura", s.cameraHeight, 0.0f, 1.0f, 0.05f, pct(s.cameraHeight));
  tell(id, "Altura da câmera", "Altura da câmera em relação ao gramado. Mais alta mostra melhor os espaços; mais baixa fica perto do olhar da arquibancada.");
  id = wid("vo.zoom");
  changed |= widgets::slider(id, left(), "Enquadramento", s.cameraZoom, 0.0f, 1.0f, 0.05f, pct(s.cameraZoom));
  tell(id, "Enquadramento",
       "Distância da câmera até a jogada: valores maiores aproximam a imagem. Durante a partida, a tecla do comando "
       "Aproximar/afastar câmera alterna para uma visão 30% mais próxima.");
  id = wid("vo.speed");
  changed |= widgets::slider(id, left(), "Velocidade da câmera", s.cameraSpeed, 0.0f, 1.0f, 0.05f, pct(s.cameraSpeed));
  tell(id, "Velocidade da câmera",
       "Rapidez com que a câmera acompanha a bola e o jogador controlado. Valores baixos deixam o movimento mais suave; altos reagem mais rápido.");
  id = wid("vo.scale");
  changed |= widgets::slider(id, left(), "Tamanho do HUD", s.hud.scale, 0.75f, 1.3f, 0.05f, pct(s.hud.scale));
  tell(id, "Tamanho do HUD", "Tamanho de todos os elementos do HUD, de 75% a 130%.");
  id = wid("vo.opacity");
  changed |= widgets::slider(id, left(), "Opacidade do HUD", s.hud.opacity, 0.3f, 1.0f, 0.05f, pct(s.hud.opacity));
  tell(id, "Opacidade do HUD", "Transparência dos painéis. Valores menores deixam ver mais do campo por trás do HUD.");
  id = wid("vo.scorepos");
  if (int d = widgets::selector(id, left(), "Placar", kScorePos[std::clamp(s.hud.scorePos, 0, 2)])) {
    s.hud.scorePos = (s.hud.scorePos + d + 3) % 3;
    changed = true;
  }
  tell(id, "Posição do placar", "Canto da tela onde ficam o placar, o relógio, os acréscimos e o nome da competição.");
  id = wid("vo.penaim");
  changed |= widgets::toggle(id, left(), "Mira do pênalti", s.hud.penaltyAim);
  tell(id, "Mira do pênalti",
       "Mostra a marca da mira dentro do gol nas cobranças de pênalti do jogador. Desligada, a mira continua respondendo "
       "ao mouse e às teclas de movimento, mas sem a marca na tela: a cobrança fica mais difícil.");

  y = area.y;
  auto right = [&] {
    Rectangle r{area.x + colW + 40.0f, y, colW, 58};
    y += 66;
    return r;
  };
  struct Toggle {
    const char* key;
    const char* label;
    bool* value;
    const char* help;
  };
  const Toggle first[] = {
      {"vo.t1", "Placar e relógio", &s.hud.scoreboard, "Mostra o placar, o relógio, o tempo de jogo, os acréscimos e a competição."},
      {"vo.t2", "Radar", &s.hud.radar,
       "Minimapa com a posição dos jogadores e da bola. Durante a partida, a tecla do comando Mostrar/ocultar radar também o liga e desliga."},
  };
  for (const Toggle& t : first) {
    id = wid(t.key);
    changed |= widgets::toggle(id, right(), t.label, *t.value);
    tell(id, t.label, t.help);
  }
  id = wid("vo.radarpos");
  if (int d = widgets::selector(id, right(), "Posição do radar", kRadarPos[std::clamp(s.hud.radarPos, 0, 3)])) {
    s.hud.radarPos = (s.hud.radarPos + d + 4) % 4;
    changed = true;
  }
  tell(id, "Posição do radar", "Canto da tela onde o radar aparece. A prévia mostra se ele cobre outro elemento do HUD.");
  const Toggle rest[] = {
      {"vo.t3", "Painel do jogador", &s.hud.playerPanel, "Jogador controlado: escudo, número, nome, posição e energia."},
      {"vo.t4", "Painel do adversário", &s.hud.opponentPanel,
       "Adversário com a bola ou o mais próximo dela: escudo, número, nome, posição e energia."},
      {"vo.t5", "Barra de força", &s.hud.powerBar,
       "Força do chute ou do passe enquanto o botão está pressionado, com o tipo de toque (colocado, rasteiro, cavadinha...)."},
      {"vo.t6", "Indicador de passe", &s.hud.passIndicator, "Destaca o companheiro que vai receber o passe e mostra a direção da mira."},
      {"vo.t7", "Nome sobre o jogador", &s.hud.playerName, "Seta, número e nome acima do jogador controlado."},
      {"vo.t8", "Gols, substituições e avisos", &s.hud.messages,
       "Abaixo do placar: apresentação dos gols (clube, miniface, nome, minuto e gols na partida), substituições (quem "
       "entra, com seta verde, e quem sai, com seta vermelha: número, nome e posição) e avisos discretos de faltas, "
       "cartões, impedimentos, vantagem e pênaltis."},
  };
  for (const Toggle& t : rest) {
    id = wid(t.key);
    changed |= widgets::toggle(id, right(), t.label, *t.value);
    tell(id, t.label, t.help);
  }
  if (changed) s.clamp();
  return changed;
}

Rectangle hudScoreboardBox(const HudPrefs& hud) {
  const float W = canvas::kWidth, s = hud.scale;
  float total = (112 + 6 + 108 * 2 + 104) * s;  // clock, gap, two team names and the score
  float x = 40 * s;
  if (hud.scorePos == 1) x = (W - total) * 0.5f;
  else if (hud.scorePos == 2) x = W - total - 40 * s;
  return {x, 34 * s, total, 46 * s};
}

Rectangle hudEventArea(const HudPrefs& hud) {
  Rectangle sb = hudScoreboardBox(hud);
  const float s = hud.scale;
  // below the half / added time boxes under the clock
  return {sb.x, sb.y + sb.height + 36 * s, sb.width, 122 * s};
}

float hudPlayerPanelWidth(const HudPrefs& hud) { return 340 * hud.scale; }

HudLayout hudLayout(const HudPrefs& hud) {
  HudLayout l;
  const float W = canvas::kWidth, H = canvas::kHeight, s = hud.scale;
  l.scoreboard = hud.scoreboard;
  if (l.scoreboard) {
    Rectangle sb = hudScoreboardBox(hud);
    // competition tab above, half and added time below the clock
    l.score = {sb.x, sb.y - 24 * s, sb.width, (24 + 46 + 28) * s};
  }
  l.radar = hud.radar;
  if (l.radar) {
    float w = 330 * s, h = w * 68.0f / 105.0f;
    float x = (W - w) * 0.5f, y = H - h - 26 * s;
    if (hud.radarPos == 1) x = 40 * s, y = H - h - 170 * s;
    else if (hud.radarPos == 2) x = W - w - 40 * s, y = H - h - 170 * s;
    else if (hud.radarPos == 3) x = W - w - 40 * s, y = 40 * s;
    l.radarBox = {x, y, w, h};
  }
  float w = hudPlayerPanelWidth(hud), h = 74 * s, crest = 74 * s, py = H - h - 30 * s;
  l.playerPanel = hud.playerPanel;
  if (l.playerPanel) {
    l.playerCrest = {40 * s, py, crest, h};
    l.player = {40 * s + crest + 6 * s, py, w, h};
    l.powerBar = hud.powerBar;
    // bar and the kick label above it
    if (l.powerBar) l.power = {l.player.x, l.player.y - 56 * s, l.player.width, 48 * s};
  }
  l.opponentPanel = hud.opponentPanel;
  if (l.opponentPanel) {
    float x = W - 40 * s - w - crest - 6 * s;
    l.opponent = {x, py, w, h};
    l.opponentCrest = {x + w + 6 * s, py, crest, h};
  }
  // goal card and referee notes open under the scoreboard, never in the middle of the screen
  l.messages = hud.messages;
  if (l.messages) l.message = hudEventArea(hud);
  return l;
}

std::string hudOverlaps(const HudLayout& l) {
  struct Item {
    const char* name;
    bool on;
    Rectangle a, b;
  };
  const Item items[] = {
      {"placar", l.scoreboard, l.score, {}},
      {"radar", l.radar, l.radarBox, {}},
      {"painel do jogador", l.playerPanel, l.player, l.playerCrest},
      {"barra de força", l.powerBar, l.power, {}},
      {"painel do adversário", l.opponentPanel, l.opponent, l.opponentCrest},
      {"mensagens", l.messages, l.message, {}},
  };
  std::string out;
  for (size_t i = 0; i < std::size(items); ++i)
    for (size_t j = i + 1; j < std::size(items); ++j) {
      const Item &p = items[i], &q = items[j];
      if (!p.on || !q.on) continue;
      if (i == 2 && j == 3) continue;  // the bar belongs to the player panel
      bool hit = overlaps(p.a, q.a) || overlaps(p.a, q.b) || overlaps(p.b, q.a) || overlaps(p.b, q.b);
      if (!hit) continue;
      if (!out.empty()) out += "; ";
      out += std::string(p.name) + " e " + q.name;
    }
  return out;
}

void drawHudPreview(const HudPrefs& hud, Rectangle r) {
  const float kx = r.width / canvas::kWidth, ky = r.height / canvas::kHeight;
  auto map = [&](Rectangle c) { return Rectangle{r.x + c.x * kx, r.y + c.y * ky, c.width * kx, c.height * ky}; };
  const float a = hud.opacity;
  // stands and crowd
  float y0 = r.y + r.height * 0.30f, y1 = r.y + r.height;
  draw::gradientV({r.x, r.y, r.width, y0 - r.y}, Color{16, 20, 32, 255}, Color{34, 40, 58, 255});
  const Color crowd[] = {{196, 40, 48, 255}, {230, 230, 235, 255}, {40, 80, 170, 255}, {240, 200, 60, 255}};
  for (uint32_t i = 0; i < 320; ++i) {
    float u = unit(i * 3 + 1), v = unit(i * 3 + 2);
    Vector2 p{r.x + 4 + u * (r.width - 8), r.y + r.height * (0.05f + 0.22f * v)};
    draw::circle(p, std::max(1.0f, r.width * 0.0025f), fade(crowd[hash(i) % 4], 0.55f + 0.3f * v));
  }
  // pitch in broadcast perspective
  float farL = r.x + r.width * 0.15f, farR = r.x + r.width * 0.85f;
  float nearL = r.x - r.width * 0.25f, nearR = r.x + r.width * 1.25f;
  draw::rect({r.x, y0, r.width, y1 - y0}, Color{44, 118, 56, 255});
  draw::Poly clip = draw::rectPoly(r);
  for (int i = 0; i < 12; i += 2) {
    float t0 = i / 12.0f, t1 = (i + 1) / 12.0f;
    draw::Poly strip{{farL + (farR - farL) * t0, y0},
                     {nearL + (nearR - nearL) * t0, y1},
                     {nearL + (nearR - nearL) * t1, y1},
                     {farL + (farR - farL) * t1, y0}};
    draw::polyClipped(strip, clip, Color{52, 130, 64, 255});
  }
  Color line{235, 240, 235, 200};
  float lt = std::max(1.0f, r.width * 0.002f);
  clippedLine({farL, y0}, {farR, y0}, lt, line, r);
  clippedLine({farL, y0}, {nearL, y1}, lt, line, r);
  clippedLine({farR, y0}, {nearR, y1}, lt, line, r);
  float mid = r.x + r.width * 0.5f;
  clippedLine({mid, y0}, {mid, y1}, lt, line, r);
  DrawEllipseLines(static_cast<int>(mid), static_cast<int>(y0 + (y1 - y0) * 0.42f), r.width * 0.085f, (y1 - y0) * 0.16f, line);

  // a few players; the controlled one in the centre
  struct Dot {
    float u, v;
    int team;
  };
  const Dot dots[] = {{0.42f, 0.55f, 0}, {0.30f, 0.40f, 0}, {0.58f, 0.36f, 0}, {0.36f, 0.72f, 0}, {0.62f, 0.62f, 1},
                      {0.70f, 0.42f, 1}, {0.50f, 0.30f, 1}, {0.24f, 0.60f, 1}};
  Vector2 controlled{}, receiver{};
  for (size_t i = 0; i < std::size(dots); ++i) {
    const Dot& d = dots[i];
    float py = y0 + (y1 - y0) * d.v;
    float span = 0.35f + 0.65f * d.v;  // perspective: closer players are larger
    Vector2 p{r.x + r.width * d.u, py};
    float rad = std::max(2.0f, r.width * 0.008f * span);
    draw::circle({p.x, p.y + rad * 0.2f}, rad * 1.1f, Color{0, 0, 0, 60});
    draw::rounded({p.x - rad * 0.6f, p.y - rad * 2.6f, rad * 1.2f, rad * 2.6f}, rad * 0.4f, d.team == 0 ? Color{200, 40, 50, 255} : Color{235, 235, 240, 255});
    if (i == 0) controlled = p;
    if (i == 2) receiver = p;
  }
  if (hud.passIndicator) {
    draw::ring(receiver, r.width * 0.010f, r.width * 0.0135f, fade(Color{70, 225, 255, 255}, 0.9f));
    clippedLine(controlled, receiver, lt * 1.4f, fade(Color{70, 225, 255, 255}, 0.55f), r);
  }
  if (hud.playerName) {
    float s = hud.scale;
    Vector2 head{controlled.x, controlled.y - r.width * 0.008f * 2.9f};
    Color c = fade(Color{70, 225, 255, 255}, a);
    draw::poly({{head.x - 13 * kx * s, head.y - 20 * ky}, {head.x, head.y - 4 * ky}, {head.x + 13 * kx * s, head.y - 20 * ky}}, c);
    Rectangle box{head.x - 70 * kx, head.y - 50 * ky, 140 * kx, 26 * ky};
    draw::rounded(box, 3, fade(Color{12, 15, 26, 190}, a));
    drawTextBox("9. ATACANTE", box, ts(Face::Heading, std::max(8.0f, 22 * ky), fade(theme::text, a)), HAlign::Center);
  }

  // HUD elements, laid out exactly like the match HUD
  HudLayout l = hudLayout(hud);
  const float s = hud.scale;
  const Color dark{14, 17, 28, 235}, home{196, 40, 48, 255}, away{230, 230, 235, 255};
  if (l.scoreboard) {
    Rectangle sc = map(l.score);
    float clockW = 112 * s * kx, gap = 6 * s * kx, teamW = 108 * s * kx, scoreW = 104 * s * kx;
    float top = sc.y + 24 * s * ky, h = 46 * s * ky;
    Rectangle clock{sc.x, top, clockW, h};
    draw::rounded(clock, 3, fade(dark, a));
    drawTextBox("38:12", clock, ts(Face::Display, std::max(8.0f, 34 * s * ky), fade(theme::text, a)), HAlign::Center);
    float bx = sc.x + clockW + gap;
    draw::rounded({bx, top, teamW, h}, 3, fade(home, a));
    draw::rounded({bx + teamW, top, scoreW, h}, 0, fade(dark, a));
    drawTextBox("1 - 0", {bx + teamW, top, scoreW, h}, ts(Face::Display, std::max(8.0f, 32 * s * ky), fade(theme::text, a)), HAlign::Center);
    draw::rounded({bx + teamW + scoreW, top, teamW, h}, 3, fade(away, a));
    draw::rounded({bx + teamW + scoreW * 0.5f - 100 * s * kx, sc.y, 200 * s * kx, 24 * s * ky}, 2, fade(Color{24, 28, 42, 235}, a));
    draw::rounded({sc.x, top + h + 4 * s * ky, 64 * s * kx, 24 * s * ky}, 2, fade(Color{14, 17, 28, 200}, a));
  }
  if (l.radar) {
    Rectangle rr = map(l.radarBox);
    draw::rounded(rr, 3, fade(Color{20, 60, 34, 170}, a));
    draw::roundedOutline(rr, 3, 1, fade(Color{255, 255, 255, 120}, a));
    draw::rect({rr.x + rr.width * 0.5f - 0.5f, rr.y, 1, rr.height}, fade(Color{255, 255, 255, 90}, a));
    for (size_t i = 0; i < std::size(dots); ++i) {
      const Dot& d = dots[i];
      Vector2 p{rr.x + rr.width * (0.15f + 0.7f * d.u), rr.y + rr.height * (0.1f + 0.8f * (1.0f - d.v))};
      draw::circle(p, std::max(1.5f, rr.width * 0.025f), fade(d.team == 0 ? home : away, a));
    }
  }
  auto panel = [&](Rectangle crestBox, Rectangle body, Color team, bool controlledOne) {
    Rectangle c = map(crestBox), b = map(body);
    draw::rounded(c, 3, fade(team, a * 0.9f));
    draw::rounded(b, 3, fade(Color{14, 17, 28, 228}, a));
    // number and name, position and stamina (no miniface in the bottom panels)
    float pad = b.height * 0.2f;
    draw::rect({b.x + pad, b.y + b.height * 0.22f, b.width * 0.55f, std::max(2.0f, b.height * 0.16f)}, fade(theme::text, a));
    draw::rect({b.x + pad, b.y + b.height * 0.62f, b.height * 0.5f, std::max(2.0f, b.height * 0.2f)}, fade(theme::textSoft, a));
    draw::rect({b.x + pad + b.height * 0.62f, b.y + b.height * 0.68f, (b.width - pad * 2 - b.height * 0.62f) * (controlledOne ? 0.72f : 0.55f),
                std::max(1.5f, b.height * 0.08f)},
               fade(theme::lime, a));
  };
  if (l.playerPanel) {
    panel(l.playerCrest, l.player, home, true);
    if (l.powerBar) {
      Rectangle pb = map({l.power.x, l.power.y + 26 * s, l.power.width, 22 * s});
      draw::rounded(pb, 2, fade(Color{12, 15, 26, 220}, a));
      draw::rounded({pb.x + 1, pb.y + 1, (pb.width - 2) * 0.65f, pb.height - 2}, 2, fade(theme::lime, a));
      drawTextBox("CHUTE FORTE", {pb.x, pb.y - 26 * s * ky, pb.width, 24 * s * ky},
                  ts(Face::Heading, std::max(7.0f, 21 * s * ky), fade(theme::text, a)), HAlign::Left);
    }
  }
  if (l.opponentPanel) panel(l.opponentCrest, l.opponent, away, false);
  if (l.messages) {
    // goal card under the scoreboard: GOL! and the club, then the scorer
    Rectangle mr = map(l.message);
    float head = mr.height * 0.38f;
    draw::rect({mr.x, mr.y, mr.width, head}, fade(home, a));
    drawTextBox("GOL!  CLUBE", {mr.x + 6 * s * kx, mr.y, mr.width, head}, ts(Face::Display, std::max(7.0f, 34 * s * ky), fade(theme::text, a)),
                HAlign::Left);
    Rectangle body{mr.x, mr.y + head, mr.width, mr.height - head};
    draw::rect(body, fade(Color{12, 15, 26, 236}, a));
    Rectangle face{body.x + body.height * 0.95f, body.y + body.height * 0.1f, body.height * 0.8f, body.height * 0.8f};
    draw::rounded({body.x + body.height * 0.12f, face.y, body.height * 0.7f, face.height}, 2, fade(home, a));  // crest
    draw::rounded(face, 2, fade(Color{60, 66, 86, 255}, a));
    float tx = face.x + face.width + body.height * 0.2f;
    draw::rect({tx, body.y + body.height * 0.26f, mr.width * 0.36f, std::max(2.0f, body.height * 0.16f)}, fade(theme::text, a));
    draw::rect({tx, body.y + body.height * 0.6f, mr.width * 0.28f, std::max(2.0f, body.height * 0.12f)}, fade(theme::textSoft, a));
  }
  draw::roundedOutline(r, 6, 2, theme::panelBorder);
}

}  // namespace rsf::matchday
