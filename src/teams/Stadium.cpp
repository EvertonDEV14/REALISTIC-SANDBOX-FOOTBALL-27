#include "teams/Stadium.hpp"

namespace rsf {

bool stadiumFromJson(const Json& j, Stadium& s, std::string* err) {
  s = Stadium{};
  s.id = jstr(j, "id");
  s.name = jstr(j, "name");
  if (s.id.empty() || s.name.empty()) {
    if (err) *err = "estádio sem id ou nome";
    return false;
  }
  s.city = jstr(j, "city");
  s.region = jstr(j, "region");
  s.country = jstr(j, "country");
  s.capacity = jint(j, "capacity", 0);
  s.surface = jstr(j, "surface", "natural");
  s.image = jstr(j, "image");
  s.source = jstr(j, "source");
  s.custom = jbool(j, "custom", false);
  return true;
}

Json stadiumToJson(const Stadium& s) {
  Json j{{"schemaVersion", 1}, {"id", s.id},         {"name", s.name},       {"city", s.city},
         {"region", s.region}, {"country", s.country}, {"capacity", s.capacity}, {"surface", s.surface},
         {"image", nullableString(s.image)}, {"source", s.source}};
  if (s.custom) j["custom"] = true;
  return j;
}

const char* surfaceLabel(const std::string& s) {
  if (s == "hybrid") return "Grama híbrida";
  if (s == "artificial") return "Grama sintética";
  return "Grama natural";
}

}  // namespace rsf
