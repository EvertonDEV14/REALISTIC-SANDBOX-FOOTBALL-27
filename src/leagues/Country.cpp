#include "leagues/Country.hpp"

namespace rsf {

namespace {
bool shapeFromJson(const Json& j, FlagShape& s) {
  std::string t = jstr(j, "t");
  using T = FlagShape::Type;
  if (t == "stripes") s.type = T::Stripes;
  else if (t == "rect") s.type = T::Rect;
  else if (t == "circle") s.type = T::Circle;
  else if (t == "halfcircle") s.type = T::HalfCircle;
  else if (t == "star") s.type = T::Star;
  else if (t == "crescent") s.type = T::Crescent;
  else if (t == "diamond") s.type = T::Diamond;
  else if (t == "cross") s.type = T::Cross;
  else if (t == "saltire") s.type = T::Saltire;
  else if (t == "tri") s.type = T::Triangle;
  else return false;
  s.vertical = jstr(j, "dir") == "v";
  if (const Json* cols = jarr(j, "colors"))
    for (const auto& c : *cols)
      if (c.is_string()) s.colors.push_back(Rgb::hex(c.get<std::string>()));
  if (const Json* ws = jarr(j, "weights"))
    for (const auto& w : *ws)
      if (w.is_number()) s.weights.push_back(w.get<float>());
  s.color = Rgb::hex(jstr(j, "c"), s.color);
  std::string bg = jstr(j, "bg");
  if (!bg.empty()) {
    s.background = Rgb::hex(bg);
    s.hasBackground = true;
  }
  s.cx = static_cast<float>(jnum(j, "cx", 0.5));
  s.cy = static_cast<float>(jnum(j, "cy", 0.5));
  s.r = static_cast<float>(jnum(j, "r", 0.2));
  s.w = static_cast<float>(jnum(j, "w", 0.1));
  s.h = static_cast<float>(jnum(j, "h", 0.1));
  s.x = static_cast<float>(jnum(j, "x", 0.0));
  s.y = static_cast<float>(jnum(j, "y", 0.0));
  s.dx = static_cast<float>(jnum(j, "dx", 0.0));
  if (const Json* box = jarr(j, "box"); box && box->size() == 4) {
    s.hasBox = true;
    s.bx = (*box)[0].get<float>();
    s.by = (*box)[1].get<float>();
    s.bw = (*box)[2].get<float>();
    s.bh = (*box)[3].get<float>();
  }
  if (const Json* pts = jarr(j, "pts")) {
    for (const auto& p : *pts) {
      if (p.is_array() && p.size() == 2) {
        s.points.push_back(p[0].get<float>());
        s.points.push_back(p[1].get<float>());
      } else if (p.is_number()) {
        s.points.push_back(p.get<float>());
      }
    }
  }
  return true;
}
}  // namespace

bool countryFromJson(const Json& j, Country& c) {
  c = Country{};
  c.code = jstr(j, "code");
  c.name = jstr(j, "name");
  if (c.code.empty()) return false;
  if (c.name.empty()) c.name = c.code;
  if (const Json* f = jarr(j, "flag")) {
    for (const auto& sj : *f) {
      FlagShape s;
      if (shapeFromJson(sj, s)) c.flag.push_back(std::move(s));
    }
  }
  return true;
}

}  // namespace rsf
