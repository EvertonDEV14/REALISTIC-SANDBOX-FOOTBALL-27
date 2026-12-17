#include "ui/GameViews.hpp"

#include <algorithm>
#include <cmath>

#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "players/RatingModel.hpp"
#include "ui/Widgets.hpp"

namespace rsf::views {

void countryBar(const Database& db, const std::string& code, Rectangle r, bool active) {
  draw::rect(r, active ? Color{40, 48, 70, 240} : Color{28, 33, 48, 236});
  draw::outline(r, 1.0f, Color{255, 255, 255, 22});
  const Country* c = db.country(code);
  std::string name = c ? c->name : (code.empty() ? std::string("Sem país") : code);
  drawTextBox(utf8::upper(name), {r.x + 28, r.y, r.width - 170, r.height}, ts(Face::Heading, 28, theme::text), HAlign::Left);
  float fh = std::min(r.height - 24, 44.0f);
  drawFlag(c, {r.x + r.width - 28 - fh * 1.5f, r.y + (r.height - fh) / 2, fh * 1.5f, fh});
}

void leagueBar(const League* league, std::string_view fallback, Rectangle r, bool arrows, bool active) {
  draw::rect(r, active ? Color{40, 48, 70, 240} : Color{28, 33, 48, 236});
  draw::outline(r, 1.0f, Color{255, 255, 255, 22});
  std::string title = league ? league->name : std::string(fallback);
  float pad = arrows ? 52.0f : 24.0f;
  drawTextBox(utf8::upper(title), {r.x + pad, r.y + 10, r.width - 2 * pad, 32}, ts(Face::Heading, 26, theme::text), HAlign::Center,
              VAlign::Middle, 16);
  if (league) {
    float bs = std::min(56.0f, r.height - 58);
    Rectangle badge{r.x + r.width / 2 - 120, r.y + 50, 240, bs};
    draw::rounded(badge, 6, Color{14, 18, 30, 255});
    draw::roundedOutline(badge, 6, 1.0f, Color{255, 255, 255, 40});
    drawLeagueBadge(league->shortName, theme::fromRgb(league->primary), theme::fromRgb(league->secondary), league->logoImage,
                    {badge.x + 8, badge.y + 4, bs - 8, bs - 8});
    drawTextBox(league->shortName.empty() ? league->name : league->shortName, {badge.x + bs + 6, badge.y, badge.width - bs - 12, bs},
                ts(Face::Heading, 24, theme::text), HAlign::Left, VAlign::Middle, 14);
  }
  if (arrows) {
    Color a = active ? theme::lime : theme::textSoft;
    drawIcon(Icon::ChevronLeft, {r.x + 12, r.y + 12, 28, 28}, a);
    drawIcon(Icon::ChevronRight, {r.x + r.width - 40, r.y + 12, 28, 28}, a);
  }
}

void selectionCard(Rectangle r, bool focused) {
  if (focused) {
    draw::shadow(r, 8, 22, Color{225, 242, 92, 60});
    draw::rounded(r, 8, theme::lime);
  } else {
    draw::shadow(r, 8, 16, Color{0, 0, 0, 150});
    draw::rounded(r, 8, Color{26, 31, 46, 240});
    draw::gradientV({r.x + 1, r.y + 1, r.width - 2, std::min(200.0f, r.height * 0.4f)}, Color{255, 255, 255, 14},
                    Color{255, 255, 255, 0});
    draw::roundedOutline(r, 8, 1.0f, Color{255, 255, 255, 26});
  }
}

void leagueCard(const Database& db, const League& l, Rectangle r, bool focused) {
  selectionCard(r, focused);
  Color text = focused ? theme::textOnLime : theme::text;
  Color soft = focused ? Color{40, 48, 20, 255} : theme::textSoft;
  float bs = std::min(190.0f, r.height * 0.3f);
  Rectangle badge{r.x + (r.width - bs) / 2, r.y + 40, bs, bs};
  draw::circle({badge.x + bs / 2, badge.y + bs / 2}, bs * 0.56f, focused ? Color{255, 255, 255, 120} : Color{255, 255, 255, 14});
  drawLeagueBadge(l.shortName, theme::fromRgb(l.primary), theme::fromRgb(l.secondary), l.logoImage, badge);
  float y = badge.y + bs + 30;
  drawTextBox(utf8::upper(l.shortName.empty() ? l.name : l.shortName), {r.x + 20, y, r.width - 40, 54},
              ts(Face::Display, 50, text), HAlign::Center, VAlign::Middle, 30);
  y += 56;
  std::string sub = l.name != l.shortName ? l.name : str::fmt("%dª divisão", l.tier);
  drawTextBox(sub, {r.x + 20, y, r.width - 40, 30}, ts(Face::BodyMedium, 22, soft), HAlign::Center, VAlign::Middle, 16);
  y += 44;
  const Country* c = db.country(l.country);
  float fw = 54, fh = 36;
  std::string cn = c ? c->name : l.country;
  float tw = textWidth(cn, ts(Face::Heading, 26, text));
  float fx = r.x + (r.width - fw - 12 - tw) / 2;
  drawFlag(c, {fx, y, fw, fh});
  drawTextBox(cn, {fx + fw + 12, y, tw + 4, fh}, ts(Face::Heading, 26, text), HAlign::Left);
  y += 56;
  draw::rect({r.x + 40, y, r.width - 80, 1}, focused ? Color{10, 15, 31, 60} : Color{255, 255, 255, 30});
  y += 16;
  auto line = [&](const std::string& k, const std::string& v) {
    drawTextBox(utf8::upper(k), {r.x + 34, y, r.width * 0.45f, 30}, ts(Face::Label, 21, soft), HAlign::Left);
    drawTextBox(v, {r.x + r.width * 0.4f, y, r.width * 0.6f - 34, 30}, ts(Face::BodySemi, 22, text), HAlign::Right,
                VAlign::Middle, 15);
    y += 36;
  };
  line("Temporada", l.season);
  line("Clubes", std::to_string(l.clubs.size()));
  if (l.seasonStart && l.seasonEnd) line("Período", l.seasonStart->br() + " a " + l.seasonEnd->br());
  if (!l.promoted.empty() && y + 60 < r.y + r.height) {
    std::vector<std::string> names;
    for (const auto& id : l.promoted)
      if (const Club* cl = db.club(id)) names.push_back(cl->name);
    drawTextBox("PROMOVIDOS", {r.x + 34, y, r.width - 68, 26}, ts(Face::Label, 21, soft), HAlign::Left);
    y += 28;
    drawWrapped(str::join(names, ", "), {r.x + 34, y, r.width - 68, std::min(56.0f, r.y + r.height - y - 8)},
                ts(Face::Body, 21, text), 1.25f);
  }
}

void ratingTriplet(const TeamRatings& t, Rectangle r, Color text, Color caption, bool withOverall) {
  int n = withOverall ? 4 : 3;
  const char* caps[4] = {"ATA", "MEI", "DEF", "GER"};
  int vals[4] = {t.att, t.mid, t.def, t.ovr};
  float w = r.width / n;
  for (int i = 0; i < n; ++i) {
    Rectangle c{r.x + i * w, r.y, w, r.height};
    drawTextBox(caps[i], {c.x, c.y, c.width, c.height * 0.34f}, ts(Face::Heading, c.height * 0.27f, caption), HAlign::Center);
    drawTextBox(vals[i] > 0 ? std::to_string(vals[i]) : std::string("—"), {c.x, c.y + c.height * 0.3f, c.width, c.height * 0.7f},
                ts(Face::Display, c.height * 0.62f, text), HAlign::Center);
  }
}

void clubCard(const Club& club, const TeamRatings& t, Rectangle r, bool active, bool arrows) {
  Color bg = active ? theme::lime : Color{30, 35, 50, 240};
  Color text = active ? theme::textOnLime : theme::text;
  Color soft = active ? Color{40, 48, 20, 255} : theme::textSoft;
  draw::rect(r, bg);
  if (!active) draw::outline(r, 1.0f, Color{255, 255, 255, 24});
  drawTextBox(utf8::upper(club.name), {r.x + 30, r.y + 14, r.width - 60, 52}, ts(Face::Display, 46, text), HAlign::Center,
              VAlign::Middle, 26);
  float cs = std::min(r.width * 0.5f, r.height * 0.5f);
  Rectangle crest{r.x + (r.width - cs) / 2, r.y + 78, cs, cs};
  drawClubCrest(club, crest);
  if (arrows) {
    Color a = active ? theme::textOnLime : theme::textSoft;
    float ay = crest.y + cs / 2 - 22;
    drawIcon(Icon::ChevronLeft, {r.x + 34, ay, 44, 44}, a);
    drawIcon(Icon::ChevronRight, {r.x + r.width - 78, ay, 44, 44}, a);
  }
  float sy = crest.y + cs + 18;
  float starSize = 34;
  float sw = 5 * starSize + 4 * 4;
  widgets::stars({r.x + (r.width - sw) / 2, sy, sw, starSize}, t.stars, active ? Color{20, 26, 40, 255} : Color{246, 196, 60, 255},
                 active ? Color{20, 26, 40, 60} : Color{255, 255, 255, 40});
  ratingTriplet(t, {r.x + r.width * 0.15f, sy + starSize + 14, r.width * 0.7f, 82}, text, soft);
}

void pitch(Rectangle r) {
  draw::rounded(r, 8, Color{36, 44, 60, 255});
  // Mowing stripes
  int stripes = 8;
  for (int i = 0; i < stripes; i += 2) {
    float h = r.height / stripes;
    draw::rect({r.x, r.y + i * h, r.width, h}, Color{255, 255, 255, 7});
  }
  Color line{255, 255, 255, 60};
  float m = 18;
  Rectangle f{r.x + m, r.y + m, r.width - 2 * m, r.height - 2 * m};
  draw::outline(f, 2.0f, line);
  draw::rect({f.x, f.y + f.height / 2 - 1, f.width, 2}, line);
  float cr = f.height * 0.11f;
  draw::ring({f.x + f.width / 2, f.y + f.height / 2}, cr - 1, cr + 1, line);
  // Penalty areas (top = attack, bottom = own goal)
  float pw = f.width * 0.52f, ph = f.height * 0.15f;
  float gw = f.width * 0.24f, gh = f.height * 0.06f;
  draw::outline({f.x + (f.width - pw) / 2, f.y, pw, ph}, 2.0f, line);
  draw::outline({f.x + (f.width - gw) / 2, f.y, gw, gh}, 2.0f, line);
  draw::outline({f.x + (f.width - pw) / 2, f.y + f.height - ph, pw, ph}, 2.0f, line);
  draw::outline({f.x + (f.width - gw) / 2, f.y + f.height - gh, gw, gh}, 2.0f, line);
  draw::ring({f.x + f.width / 2, f.y + f.height - ph}, cr * 0.55f - 1, cr * 0.55f + 1, line, 180, 360);
  draw::ring({f.x + f.width / 2, f.y + ph}, cr * 0.55f - 1, cr * 0.55f + 1, line, 0, 180);
}

Vector2 slotPosition(const FormationSlot& s, Rectangle p) {
  float m = 18;
  float x = p.x + m + 40 + s.x * (p.width - 2 * m - 80);
  float y = p.y + p.height - m - 40 - s.y * (p.height - 2 * m - 96);
  return {x, y};
}

Vector2 slotFromPosition(Vector2 q, Rectangle p) {
  float m = 18;
  float x = (q.x - (p.x + m + 40)) / std::max(1.0f, p.width - 2 * m - 80);
  float y = ((p.y + p.height - m - 40) - q.y) / std::max(1.0f, p.height - 2 * m - 96);
  return {x, y};
}

void pitchToken(const Player& p, const Kit& kit, Vector2 c, float size, int rating, bool outOfPosition, bool focused, bool picked) {
  Rectangle shirt{c.x - size / 2, c.y - size / 2, size, size};
  if (picked) {
    draw::circle({c.x, c.y}, size * 0.78f, theme::withAlpha(theme::cyan, 0.35f));
    draw::ring({c.x, c.y}, size * 0.74f, size * 0.8f, theme::cyan);
  }
  if (focused) {
    draw::circle({c.x, c.y}, size * 0.72f, theme::withAlpha(theme::lime, 0.22f));
    draw::ring({c.x, c.y}, size * 0.68f, size * 0.74f, theme::lime);
  }
  drawShirt(kit, shirt, p.number, true);
  // Name plate
  std::string nm = compactName(p, 152, 21, Face::Heading);
  TextStyle st = ts(Face::Heading, 21, focused ? theme::textOnLime : theme::text);
  float w = std::min(170.0f, textWidth(nm, st) + 18);
  Rectangle plate{c.x - w / 2, c.y + size / 2 + 4, w, 26};
  draw::rounded(plate, 4, focused ? theme::lime : Color{12, 16, 28, 220});
  drawTextBox(nm, draw::shrink(plate, 8, 0), st, HAlign::Center, VAlign::Middle, 15);
  // Rating badge
  Rectangle rb{c.x + size * 0.38f, c.y - size * 0.62f, 38, 24};
  Color rc = outOfPosition ? theme::warning : theme::ratingColor(rating);
  draw::rounded(rb, 4, rc);
  drawTextBox(std::to_string(rating), rb, ts(Face::Display, 21, theme::textOnLime), HAlign::Center);
}

void benchCard(const Player& p, const Kit* kit, Rectangle r, int rating, bool focused, bool picked) {
  Color bg = focused ? theme::lime : (picked ? Color{24, 70, 86, 255} : Color{30, 36, 52, 240});
  Color text = focused ? theme::textOnLime : theme::text;
  Color soft = focused ? Color{40, 48, 20, 255} : theme::textSoft;
  draw::rounded(r, 6, bg);
  if (picked) draw::roundedOutline(r, 6, 2.0f, theme::cyan);
  float as = r.height - 16;
  drawPlayerAvatar(p, kit, {r.x + 8, r.y + 8, as, as});
  float x = r.x + as + 18;
  drawTextBox(posCode(p.mainPos()), {x, r.y + 8, 60, 24}, ts(Face::Heading, 20, focused ? theme::textOnLime : theme::cyan), HAlign::Left);
  float nw = r.x + r.width - x - 56;
  drawTextBox(compactName(p, nw, 20, Face::BodySemi), {x, r.y + r.height * 0.45f, nw, r.height * 0.45f}, ts(Face::BodySemi, 20, text),
              HAlign::Left, VAlign::Middle, 15);
  drawTextBox(std::to_string(rating), {r.x + r.width - 56, r.y + 6, 48, r.height - 12}, ts(Face::Display, 34, focused ? text : theme::ratingColor(rating)),
              HAlign::Right);
  (void)soft;
}

void radar(Vector2 c, float radius, const int values[6], const std::string labels[6], Color fill) {
  auto pt = [&](int i, float k) {
    float a = -90.0f + i * 60.0f;
    float rad = a * 3.14159265f / 180.0f;
    return Vector2{c.x + std::cos(rad) * radius * k, c.y + std::sin(rad) * radius * k};
  };
  for (int ring = 1; ring <= 3; ++ring) {
    draw::Poly hex;
    for (int i = 0; i < 6; ++i) hex.push_back(pt(i, ring / 3.0f));
    draw::polyOutline(hex, 1.0f, Color{255, 255, 255, static_cast<unsigned char>(ring == 3 ? 70 : 30)});
  }
  draw::Poly shape;
  for (int i = 0; i < 6; ++i) shape.push_back(pt(i, std::clamp(values[i], 1, 99) / 99.0f));
  // Fan from the center (shape may be concave).
  Color f = theme::withAlpha(fill, 0.35f);
  for (int i = 0; i < 6; ++i) draw::poly({c, shape[static_cast<size_t>(i)], shape[static_cast<size_t>((i + 1) % 6)]}, f);
  draw::polyOutline(shape, 2.0f, fill);
  for (int i = 0; i < 6; ++i) {
    Vector2 l = pt(i, 1.32f);
    drawTextBox(labels[i], {l.x - 60, l.y - 24, 120, 24}, ts(Face::Heading, 19, theme::textSoft), HAlign::Center);
    drawTextBox(std::to_string(values[i]), {l.x - 60, l.y - 2, 120, 26}, ts(Face::Display, 24, theme::ratingColor(values[i])), HAlign::Center);
  }
}

std::string ageLabel(const Player& p, const Date& today) {
  auto a = p.age(today);
  return a ? str::fmt("%d anos", *a) : std::string("Idade não verificada");
}

std::string compactName(const Player& p, float maxWidth, float fontSize, Face face) {
  TextStyle st = ts(face, fontSize, WHITE);
  std::string n = p.shortName.empty() ? p.name : p.shortName;
  if (textWidth(n, st) <= maxWidth) return n;
  size_t sp = n.rfind(' ');
  if (sp != std::string::npos && sp > 0) {
    size_t i = 0;
    utf8::next(n, i);
    std::string alt = n.substr(0, i) + ". " + n.substr(sp + 1);
    if (textWidth(alt, st) <= maxWidth) return alt;
    n = alt;
  }
  return ellipsize(n, maxWidth, st);
}

std::string positionsLabel(const Player& p) {
  std::string s;
  for (size_t i = 0; i < p.positions.size(); ++i) {
    if (i) s += "/";
    s += posCode(p.positions[i]);
  }
  return s.empty() ? std::string(posCode(p.mainPos())) : s;
}

void playerDetail(const Database& db, const Player& p, const Kit* kit, Rectangle r, const Date& today, std::string_view clubName) {
  widgets::panel(r);
  float x = r.x + 28, y = r.y + 24;
  float as = 132;
  drawPlayerAvatar(p, kit, {x, y, as, as});
  float tx = x + as + 22;
  int ovr = p.overall();
  drawTextBox(positionsLabel(p), {tx, y + 4, 300, 30}, ts(Face::Heading, 26, theme::cyan), HAlign::Left);
  drawTextBox(p.name, {tx, y + 36, r.x + r.width - tx - 150, 46}, ts(Face::Display, 42, theme::lime), HAlign::Left, VAlign::Middle, 26);
  const Country* nat = db.country(p.nationality);
  drawFlag(nat, {tx, y + 92, 42, 28});
  std::string natName = nat ? nat->name : p.nationality;
  drawTextBox(natName + "  •  " + ageLabel(p, today), {tx + 54, y + 90, r.x + r.width - tx - 200, 32},
              ts(Face::BodyMedium, 22, theme::textSoft), HAlign::Left, VAlign::Middle, 16);
  widgets::ratingBox({r.x + r.width - 150, y + 6, 120, 110}, ovr, "GER");
  y += as + 20;
  drawTextBox(utf8::upper(ratingModel().bandLabel(ovr)), {x, y, r.width - 56, 28}, ts(Face::Heading, 22, theme::ratingColor(ovr)),
              HAlign::Left);
  y += 36;

  // Radar + facts side by side
  const auto& faces = ratingModel().faces(p.isGoalkeeper());
  int vals[6];
  std::string labels[6];
  for (int i = 0; i < 6; ++i) {
    vals[i] = p.faceStat(static_cast<size_t>(i));
    labels[i] = i < static_cast<int>(faces.size()) ? faces[static_cast<size_t>(i)].shortLabel : std::string("?");
  }
  float rr = std::clamp((r.height - (y - r.y) - 132 - 40 - 90) / 2.4f, 60.0f, 110.0f);
  radar({x + 40 + rr * 1.25f, y + 40 + rr * 1.2f}, rr, vals, labels, theme::lime);
  float fx = x + rr * 2.5f + 110, fw = r.x + r.width - 28 - fx;
  struct Fact {
    const char* label;
    std::string value;
  };
  std::vector<Fact> facts = {
      {"Clube", std::string(clubName)},
      {"Número", p.number > 0 ? std::to_string(p.number) : std::string("—")},
      {"Nascimento", p.birthDate ? p.birthDate->br() : std::string("Não verificado")},
      {"Altura", p.heightCm > 0 ? str::fmt("%d cm", p.heightCm) : std::string("Não verificada")},
      {"Posições", positionsLabel(p)},
  };
  if (!p.onLoanFrom.empty()) facts.push_back({"Emprestado por", p.onLoanFrom});
  float fy = y + 6;
  for (const auto& f : facts) {
    drawTextBox(utf8::upper(f.label), {fx, fy, fw, 22}, ts(Face::Label, 19, theme::textMuted), HAlign::Left);
    drawTextBox(f.value, {fx, fy + 22, fw, 28}, ts(Face::BodySemi, 22, theme::text), HAlign::Left, VAlign::Middle, 15);
    fy += 56;
  }
  y = std::max(y + rr * 2.4f + 90, fy) + 4;
  // Six stat bars
  float bw = (r.width - 56 - 24) / 2;
  for (int i = 0; i < 6 && y + 36 < r.y + r.height - 10; ++i) {
    int col = i % 2, row = i / 2;
    std::string label = i < static_cast<int>(faces.size()) ? faces[static_cast<size_t>(i)].label : std::string();
    widgets::statBar({x + col * (bw + 24), y + row * 44, bw, 40}, label, vals[i]);
  }
}

}  // namespace rsf::views
