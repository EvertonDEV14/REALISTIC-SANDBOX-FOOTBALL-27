#include "leagues/League.hpp"

#include <algorithm>

namespace rsf {

bool League::isPromoted(const std::string& clubId) const {
  return std::find(promoted.begin(), promoted.end(), clubId) != promoted.end();
}

namespace {
std::vector<std::string> strings(const Json& j, const char* key) {
  std::vector<std::string> out;
  if (const Json* a = jarr(j, key))
    for (const auto& v : *a)
      if (v.is_string()) out.push_back(v.get<std::string>());
  return out;
}
}  // namespace

bool leagueFromJson(const Json& j, League& l, std::string* err) {
  l = League{};
  l.id = jstr(j, "id");
  l.name = jstr(j, "name");
  if (l.id.empty() || l.name.empty()) {
    if (err) *err = "liga sem id ou nome";
    return false;
  }
  l.shortName = jstr(j, "shortName", l.name);
  l.country = jstr(j, "country");
  l.season = jstr(j, "season");
  l.seasonStart = Date::parse(jstr(j, "seasonStart"));
  l.seasonEnd = Date::parse(jstr(j, "seasonEnd"));
  l.tier = jint(j, "tier", 1);
  l.format = jstr(j, "format");
  l.clubs = strings(j, "clubs");
  l.promoted = strings(j, "promoted");
  l.relegatedLastSeason = strings(j, "relegatedLastSeason");
  auto colors = strings(j, "colors");
  if (colors.size() >= 1) l.primary = Rgb::hex(colors[0], l.primary);
  if (colors.size() >= 2) l.secondary = Rgb::hex(colors[1], l.secondary);
  l.logoImage = jstr(j, "logoImage");
  l.source = jstr(j, "source");
  return true;
}

Json leagueToJson(const League& l) {
  return Json{{"schemaVersion", 1},
              {"id", l.id},
              {"name", l.name},
              {"shortName", l.shortName},
              {"country", l.country},
              {"season", l.season},
              {"seasonStart", l.seasonStart ? Json(l.seasonStart->iso()) : Json(nullptr)},
              {"seasonEnd", l.seasonEnd ? Json(l.seasonEnd->iso()) : Json(nullptr)},
              {"tier", l.tier},
              {"format", l.format},
              {"promoted", l.promoted},
              {"relegatedLastSeason", l.relegatedLastSeason},
              {"colors", Json::array({l.primary.toHex(), l.secondary.toHex()})},
              {"clubs", l.clubs},
              {"logoImage", nullableString(l.logoImage)},
              {"source", l.source}};
}

bool universeFromJson(const Json& j, Universe& u, std::string* err) {
  u = Universe{};
  u.id = jstr(j, "id");
  u.name = jstr(j, "name");
  if (u.id.empty()) {
    if (err) *err = "universo sem id";
    return false;
  }
  u.description = jstr(j, "description");
  u.seasonLabel = jstr(j, "seasonLabel");
  if (auto d = Date::parse(jstr(j, "referenceDate"))) u.referenceDate = *d;
  u.leagues = strings(j, "leagues");
  u.sources = jstr(j, "sources");
  return true;
}

}  // namespace rsf
