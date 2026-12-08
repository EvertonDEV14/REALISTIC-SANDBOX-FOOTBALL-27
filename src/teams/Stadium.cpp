#include "teams/Stadium.hpp"

namespace rsf {

bool StadiumLayout::isDefault() const {
  StadiumLayout d;
  return size == d.size && distance == d.distance && roof == d.roof && corners == d.corners && lights == d.lights &&
         pitchPattern == d.pitchPattern && clubSeats == d.clubSeats && model.empty() && ambience.empty();
}

Json stadiumLayoutToJson(const StadiumLayout& l) {
  return Json{{"size", l.size},
              {"distance", l.distance},
              {"roof", l.roof},
              {"corners", l.corners},
              {"lights", l.lights},
              {"pitchPattern", l.pitchPattern},
              {"clubSeats", l.clubSeats},
              {"seatColor", l.seatColor.toHex()},
              {"model", nullableString(l.model)},
              {"modelScale", l.modelScale},
              {"modelYaw", l.modelYaw},
              {"modelOffsetY", l.modelOffsetY},
              {"modelOnly", l.modelOnly},
              {"ambience", nullableString(l.ambience)}};
}

StadiumLayout stadiumLayoutFromJson(const Json& j) {
  StadiumLayout l;
  if (!j.is_object()) return l;
  auto pick = [&](const char* key, std::string& field, std::initializer_list<const char*> allowed) {
    std::string v = jstr(j, key, field);
    for (const char* a : allowed)
      if (v == a) {
        field = v;
        return;
      }
  };
  pick("size", l.size, {"auto", "small", "medium", "large"});
  pick("distance", l.distance, {"auto", "close", "standard", "distant"});
  pick("roof", l.roof, {"auto", "open", "partial", "covered"});
  pick("corners", l.corners, {"auto", "open", "closed"});
  pick("lights", l.lights, {"auto", "masts", "roof"});
  pick("pitchPattern", l.pitchPattern, {"stripes", "checker", "circles", "diagonal", "plain"});
  l.clubSeats = jbool(j, "clubSeats", true);
  l.seatColor = Rgb::hex(jstr(j, "seatColor"), l.seatColor);
  l.model = jstr(j, "model");
  l.modelScale = static_cast<float>(jnum(j, "modelScale", 1.0));
  if (!(l.modelScale > 0.001f && l.modelScale < 1000.0f)) l.modelScale = 1.0f;
  l.modelYaw = static_cast<float>(jnum(j, "modelYaw", 0.0));
  l.modelOffsetY = static_cast<float>(jnum(j, "modelOffsetY", 0.0));
  l.modelOnly = jbool(j, "modelOnly", false);
  l.ambience = jstr(j, "ambience");
  return l;
}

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
  if (const Json* l = jobj(j, "layout")) s.layout = stadiumLayoutFromJson(*l);
  return true;
}

Json stadiumToJson(const Stadium& s) {
  Json j{{"schemaVersion", 1}, {"id", s.id},         {"name", s.name},       {"city", s.city},
         {"region", s.region}, {"country", s.country}, {"capacity", s.capacity}, {"surface", s.surface},
         {"image", nullableString(s.image)}, {"source", s.source}};
  if (s.custom) j["custom"] = true;
  if (!s.layout.isDefault()) j["layout"] = stadiumLayoutToJson(s.layout);
  return j;
}

const char* surfaceLabel(const std::string& s) {
  if (s == "hybrid") return "Grama híbrida";
  if (s == "artificial") return "Grama sintética";
  return "Grama natural";
}

}  // namespace rsf
