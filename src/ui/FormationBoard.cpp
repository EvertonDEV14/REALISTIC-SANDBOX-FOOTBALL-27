#include "ui/FormationBoard.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "players/RatingModel.hpp"
#include "ui/GameViews.hpp"

namespace rsf::board {

using namespace rsf::match;

namespace {
std::string shortPos(Pos p) { return ratingModel().position(p).shortLabel; }
}  // namespace

Vector2 point(Vector2 spot, Rectangle board) { return views::slotPosition(FormationSlot{Pos::CM, spot.x, spot.y}, board); }

std::string linesText(const ShapeLines& l) {
  std::string text;
  for (int k = 0; k < kShapeLineCount; ++k) {
    int n = l.count[static_cast<size_t>(k)];
    if (n == 0) continue;
    if (!text.empty()) text += "  ·  ";
    text += std::string(shapeLineName(static_cast<ShapeLine>(k))) + " " + std::to_string(n);
  }
  return text;
}

std::string exposedWarning(const ShapeLines& l) {
  int def = l.count[static_cast<size_t>(ShapeLine::Defence)];
  int front = l.count[static_cast<size_t>(ShapeLine::Attacking)] + l.count[static_cast<size_t>(ShapeLine::Attack)];
  if (def == 0) return "ninguém na defesa";
  if (def == 1) return "um só defensor";
  if (front == 0) return "ninguém no ataque";
  return {};
}

void header(Rectangle board, const std::string& title, Color titleColor, const ShapeLines& l) {
  draw::rounded({board.x + 12, board.y + 12, board.width - 24, 72}, 6, Color{8, 12, 24, 175});  // (over the penalty area)
  drawTextBox(title, {board.x + 26, board.y + 20, board.width - 52, 32}, ts(Face::Heading, 26, titleColor), HAlign::Left, VAlign::Middle,
              18);
  Rectangle sub{board.x + 26, board.y + 54, board.width - 52, 24};
  drawTextBox(linesText(l), sub, ts(Face::BodySemi, 19, theme::textSoft), HAlign::Left, VAlign::Middle, 14);
  std::string warn = exposedWarning(l);
  if (!warn.empty()) drawTextBox(utf8::upper(warn), sub, ts(Face::Heading, 19, theme::warning), HAlign::Right, VAlign::Middle, 14);
}

void zones(Rectangle board, const ZoneLight& light) {
  const PositionZones& z = positionZones();
  auto cellRect = [&](int c0, int r0, int c1, int r1) {  // cells c0..c1, r0..r1 (inclusive)
    Vector2 a = point(Vector2{z.xs[static_cast<size_t>(c0)], z.ys[static_cast<size_t>(r0)]}, board);
    Vector2 b = point(Vector2{z.xs[static_cast<size_t>(c1 + 1)], z.ys[static_cast<size_t>(r1 + 1)]}, board);
    return Rectangle{a.x, b.y, b.x - a.x, a.y - b.y};  // (the board's y runs down, the shape's up)
  };
  const Color edge = theme::withAlpha(WHITE, 0.20f);
  const Color lit = light.warn ? theme::warning : theme::cyan;
  for (int r = 0; r < z.rows(); ++r)
    for (int c = 0; c < z.cols(); ++c) {
      Rectangle cell = cellRect(c, r, c, r);
      Pos p = z.at(c, r);
      if (light.zone && p == light.pos) draw::rect(cell, theme::withAlpha(lit, 0.18f));
      // the borders between positions
      if (c + 1 < z.cols() && z.at(c + 1, r) != p) draw::rect({cell.x + cell.width - 1, cell.y, 2, cell.height}, edge);
      if (r + 1 < z.rows() && z.at(c, r + 1) != p) draw::rect({cell.x, cell.y - 1, cell.width, 2}, edge);
    }
  draw::outline(cellRect(0, 0, z.cols() - 1, z.rows() - 1), 2.0f, edge);
  // each position named once, in the middle of its biggest block of cells
  struct Block {
    int c0, c1, r0, r1;
    Pos pos;
  };
  std::vector<Block> blocks;
  for (int r = 0; r < z.rows(); ++r) {
    for (int c = 0; c < z.cols();) {
      int e = c;
      while (e + 1 < z.cols() && z.at(e + 1, r) == z.at(c, r)) ++e;
      bool merged = false;
      for (Block& b : blocks)
        if (b.r1 == r - 1 && b.c0 == c && b.c1 == e && b.pos == z.at(c, r)) b.r1 = r, merged = true;
      if (!merged) blocks.push_back({c, e, r, r, z.at(c, r)});
      c = e + 1;
    }
  }
  std::vector<Pos> named;
  for (const Block& first : blocks) {
    Pos p = first.pos;
    if (std::find(named.begin(), named.end(), p) != named.end()) continue;
    named.push_back(p);
    float bestArea = -1.0f;
    Rectangle best{};
    for (const Block& b : blocks) {
      if (b.pos != p) continue;
      Rectangle br = cellRect(b.c0, b.r0, b.c1, b.r1);
      if (br.width * br.height > bestArea) bestArea = br.width * br.height, best = br;
    }
    bool on = light.zone && p == light.pos;
    drawTextBox(shortPos(p), best, ts(Face::Heading, on ? 26 : 20, theme::withAlpha(on ? lit : WHITE, on ? 0.95f : 0.34f)), HAlign::Center,
                VAlign::Middle);
  }
  // the team's goal: an outfield player dropped there goes in goal
  Vector2 ka = point(Vector2{0.5f - kKeeperZoneHalfWidth, kKeeperZoneTop}, board);
  Vector2 kb = point(Vector2{0.5f + kKeeperZoneHalfWidth, kKeeperZoneTop}, board);
  float goalLine = board.y + board.height - 18.0f;  // (views::pitch draws the lines 18 px in)
  Rectangle box{ka.x, ka.y, kb.x - ka.x, goalLine - ka.y};
  draw::rect(box, theme::withAlpha(light.goal ? theme::cyan : WHITE, light.goal ? 0.22f : 0.06f));
  draw::outline(box, 2.0f, theme::withAlpha(light.goal ? theme::cyan : WHITE, light.goal ? 0.9f : 0.32f));
  drawTextBox(shortPos(Pos::GK), {box.x, box.y + 2, box.width * 0.30f, box.height - 4},
              ts(Face::Heading, light.goal ? 22 : 18, theme::withAlpha(light.goal ? theme::cyan : WHITE, light.goal ? 0.95f : 0.4f)),
              HAlign::Center);
}

void lines(const ShapeLines& l, const std::array<Vector2, 11>& at, const std::array<bool, 11>& show, Color col) {
  for (int k = 0; k < kShapeLineCount; ++k) {
    std::vector<Vector2> pts;
    for (int s = 1; s < 11; ++s)
      if (show[static_cast<size_t>(s)] && l.line[static_cast<size_t>(s)] == k) pts.push_back(at[static_cast<size_t>(s)]);
    if (pts.size() < 2) continue;
    std::sort(pts.begin(), pts.end(), [](Vector2 a, Vector2 b) { return a.x < b.x; });
    for (size_t j = 0; j + 1 < pts.size(); ++j) draw::glowLine(pts[j], pts[j + 1], 2.0f, col, 0.6f);
  }
}

void dragLabel(Vector2 shirt, float shirtSize, const std::string& text, Color col) {
  Rectangle lb{shirt.x - 80, shirt.y - shirtSize - 34, 160, 30};
  float w = std::min(160.0f, 22.0f + 13.0f * static_cast<float>(utf8::length(text)));
  draw::rounded(draw::center(lb, w, 30), 6, Color{8, 12, 24, 220});
  drawTextBox(text, lb, ts(Face::Heading, 24, col), HAlign::Center);
}

DropPlan planDrop(const BoardSlots& b, int press, Vector2 pointer, Rectangle board) {
  DropPlan d;
  d.want = views::slotFromPosition(pointer, board);
  d.ghost = pointer;
  d.shape = b.shape;
  d.formation = formationName(b.shape, b.used);
  if (press < 0 || press >= 11) return d;
  if (press == 0) {
    // the goalkeeper dropped on a team-mate: the two swap places
    float best = kPickRadius * 1.3f;
    for (size_t s = 1; s < 11; ++s) {
      if (!b.swappable[s]) continue;
      float dd = std::hypot(pointer.x - b.at[s].x, pointer.y - b.at[s].y);
      if (dd < best) {
        best = dd;
        d.target = static_cast<int>(s);
      }
    }
    d.kind = d.target >= 0 ? DropKind::KeeperSwap : DropKind::KeeperNowhere;
    d.pos = d.target >= 0 ? b.pos[static_cast<size_t>(d.target)] : Pos::GK;
    return d;
  }
  const auto ps = static_cast<size_t>(press);
  if (inKeeperZone(d.want)) {
    // in the team's own goal: he goes in goal
    d.kind = DropKind::ToGoal;
    d.pos = Pos::GK;
    d.target = press;
    return d;
  }
  if (!resolveSpot(b.shape, b.used, press, d.want, &d.spot)) {
    d.kind = DropKind::NoRoom;
    d.pos = b.pos[ps];
    return d;
  }
  // the position the spot makes him (the one of his slot while he stays in its zone)
  d.kind = DropKind::Move;
  Pos was = posForSpot(b.shape[ps]), then = posForSpot(d.spot);
  d.pos = then != was ? then : b.pos[ps];
  d.ghost = point(d.spot, board);
  d.shape[ps] = d.spot;
  d.formation = formationName(d.shape, b.used);
  return d;
}

}  // namespace rsf::board
