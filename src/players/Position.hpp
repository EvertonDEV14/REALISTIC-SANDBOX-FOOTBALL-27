#pragma once
#include <cstdint>
#include <optional>
#include <string_view>

namespace rsf {

enum class Pos : uint8_t { GK, CB, RB, LB, RWB, LWB, CDM, CM, CAM, RM, LM, RW, LW, ST };
inline constexpr int kPosCount = 14;

enum class Line : uint8_t { Goalkeeper, Defense, Midfield, Attack };

const char* posCode(Pos p);  // "GK", "CB", ...
std::optional<Pos> posFromCode(std::string_view code);
Line posLine(Pos p);
inline Pos posAt(int i) { return static_cast<Pos>(i); }

const char* lineKey(Line l);  // "goalkeeper", ...
std::optional<Line> lineFromKey(std::string_view key);
const char* lineNamePt(Line l);   // "Goleiros"
const char* lineShortPt(Line l);  // "GOL", "DEF", "MEI", "ATA"

}  // namespace rsf
