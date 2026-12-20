#include "players/Player.hpp"

#include <algorithm>

#include "players/RatingModel.hpp"

namespace rsf {

bool Player::playsAt(Pos p) const { return std::find(positions.begin(), positions.end(), p) != positions.end(); }

int Player::overall() const { return ratingModel().overall(attributes, mainPos()); }

int Player::overallAt(Pos p) const { return ratingModel().overall(attributes, p); }

std::optional<int> Player::age(const Date& on) const {
  if (!birthDate) return std::nullopt;
  return ageOn(*birthDate, on);
}

int Player::faceStat(size_t index) const { return ratingModel().faceStat(attributes, index, isGoalkeeper()); }

const char* footKey(Foot f) { return f == Foot::Left ? "left" : "right"; }

std::optional<Foot> footFromKey(std::string_view key) {
  if (key == "right") return Foot::Right;
  if (key == "left") return Foot::Left;
  return std::nullopt;
}

const char* footNamePt(Foot f) { return f == Foot::Left ? "Esquerdo" : "Direito"; }

Foot generatedFoot(const std::string& id) {
  // the same draw as the 3D model's (FigureStyle::rightFooted from the id)
  uint32_t h = 2166136261u;
  for (unsigned char c : id) h = (h ^ c) * 16777619u;
  h ^= h >> 16;
  h *= 0x7feb352dU;
  h ^= h >> 15;
  h *= 0x846ca68bU;
  h ^= h >> 16;
  return (h % 100) >= 22 ? Foot::Right : Foot::Left;
}

namespace {
const char* kKnownKeys[] = {"id", "name", "shortName", "fullName", "nationality", "birthDate", "heightCm",
                            "positions", "number", "attributes", "potential", "captainRank", "onLoanFrom",
                            "miniface", "source", "custom", "appearance", "preferredFoot", "penaltyStyle"};

bool isKnown(const std::string& k) {
  for (const char* x : kKnownKeys)
    if (k == x) return true;
  return false;
}
}  // namespace

bool playerFromJson(const Json& j, Player& p, std::string* err) {
  if (!j.is_object()) {
    if (err) *err = "jogador inválido";
    return false;
  }
  p = Player{};
  p.id = jstr(j, "id");
  p.name = jstr(j, "name");
  if (p.id.empty() || p.name.empty()) {
    if (err) *err = "jogador sem id ou nome";
    return false;
  }
  p.shortName = jstr(j, "shortName", p.name);
  p.fullName = jstr(j, "fullName", p.name);
  p.nationality = jstr(j, "nationality", "ZZZ");
  if (auto d = Date::parse(jstr(j, "birthDate"))) p.birthDate = d;
  p.heightCm = std::clamp(jint(j, "heightCm", 0), 0, 230);
  if (const Json* pos = jarr(j, "positions")) {
    for (const auto& v : *pos)
      if (v.is_string())
        if (auto ps = posFromCode(v.get<std::string>()); ps && !p.playsAt(*ps)) p.positions.push_back(*ps);
  }
  if (p.positions.empty()) p.positions.push_back(Pos::CM);
  p.number = std::clamp(jint(j, "number", 0), 0, 99);
  if (const Json* a = jobj(j, "attributes")) {
    for (auto it = a->begin(); it != a->end(); ++it)
      if (auto at = attrFromKey(it.key()); at && it->is_number()) p.attributes.set(*at, it->get<int>());
  }
  p.potential = std::clamp(jint(j, "potential", 0), 0, 99);
  p.captainRank = std::max(0, jint(j, "captainRank", 0));
  p.onLoanFrom = jstr(j, "onLoanFrom");
  p.miniface = jstr(j, "miniface");
  p.source = jstr(j, "source");
  p.custom = jbool(j, "custom", false);
  p.look = appearanceFromJson(j.contains("appearance") ? j["appearance"] : Json(), p.id);
  p.foot = footFromKey(jstr(j, "preferredFoot"));  // absent (older files, the data): generated
  p.penStyle = penaltyStyleFromKey(jstr(j, "penaltyStyle"));  // absent (older files, the data): generated
  for (auto it = j.begin(); it != j.end(); ++it)
    if (!isKnown(it.key())) p.extra[it.key()] = *it;
  return true;
}

Json playerToJson(const Player& p) {
  Json j = Json::object();
  j["id"] = p.id;
  j["name"] = p.name;
  j["shortName"] = p.shortName;
  j["fullName"] = p.fullName;
  j["nationality"] = p.nationality;
  j["birthDate"] = p.birthDate ? Json(p.birthDate->iso()) : Json(nullptr);
  j["heightCm"] = p.heightCm > 0 ? Json(p.heightCm) : Json(nullptr);
  Json pos = Json::array();
  for (Pos x : p.positions) pos.push_back(posCode(x));
  j["positions"] = pos;
  j["number"] = p.number;
  Json attrs = Json::object();
  for (int i = 0; i < kAttrCount; ++i) attrs[attrKey(attrAt(i))] = p.attributes.get(attrAt(i));
  j["attributes"] = attrs;
  j["potential"] = p.potential;
  j["captainRank"] = p.captainRank > 0 ? Json(p.captainRank) : Json(nullptr);
  j["onLoanFrom"] = nullableString(p.onLoanFrom);
  j["miniface"] = nullableString(p.miniface);
  j["source"] = p.source;
  if (p.custom) j["custom"] = true;
  if (p.look.custom) j["appearance"] = appearanceToJson(p.look);
  if (p.foot) j["preferredFoot"] = footKey(*p.foot);
  if (p.penStyle) j["penaltyStyle"] = penaltyStyleKey(*p.penStyle);
  for (auto it = p.extra.begin(); it != p.extra.end(); ++it)
    if (!j.contains(it.key())) j[it.key()] = *it;
  return j;
}

}  // namespace rsf
