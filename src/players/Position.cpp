#include "players/Position.hpp"

namespace rsf {

namespace {
const char* kCodes[kPosCount] = {"GK", "CB", "RB", "LB", "RWB", "LWB", "CDM", "CM", "CAM", "RM", "LM", "RW", "LW", "ST"};
const Line kLines[kPosCount] = {Line::Goalkeeper, Line::Defense, Line::Defense, Line::Defense, Line::Defense,
                                Line::Defense, Line::Midfield, Line::Midfield, Line::Midfield, Line::Midfield,
                                Line::Midfield, Line::Attack, Line::Attack, Line::Attack};
}  // namespace

const char* posCode(Pos p) {
  int i = static_cast<int>(p);
  return (i >= 0 && i < kPosCount) ? kCodes[i] : "?";
}

std::optional<Pos> posFromCode(std::string_view code) {
  for (int i = 0; i < kPosCount; ++i)
    if (code == kCodes[i]) return static_cast<Pos>(i);
  return std::nullopt;
}

Line posLine(Pos p) {
  int i = static_cast<int>(p);
  return (i >= 0 && i < kPosCount) ? kLines[i] : Line::Midfield;
}

const char* lineKey(Line l) {
  switch (l) {
    case Line::Goalkeeper: return "goalkeeper";
    case Line::Defense: return "defense";
    case Line::Midfield: return "midfield";
    case Line::Attack: return "attack";
  }
  return "midfield";
}

std::optional<Line> lineFromKey(std::string_view k) {
  if (k == "goalkeeper") return Line::Goalkeeper;
  if (k == "defense") return Line::Defense;
  if (k == "midfield") return Line::Midfield;
  if (k == "attack") return Line::Attack;
  return std::nullopt;
}

const char* lineNamePt(Line l) {
  switch (l) {
    case Line::Goalkeeper: return "Goleiros";
    case Line::Defense: return "Defensores";
    case Line::Midfield: return "Meio-campistas";
    case Line::Attack: return "Atacantes";
  }
  return "";
}

const char* lineShortPt(Line l) {
  switch (l) {
    case Line::Goalkeeper: return "GOL";
    case Line::Defense: return "DEF";
    case Line::Midfield: return "MEI";
    case Line::Attack: return "ATA";
  }
  return "";
}

}  // namespace rsf
