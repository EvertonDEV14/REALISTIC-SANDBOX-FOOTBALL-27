#include "players/RatingModel.hpp"

#include <algorithm>

namespace rsf {

namespace {
struct DefaultAttr {
  const char* key;
  const char* label;
  const char* group;
};
struct DefaultWeight {
  const char* key;
  int w100;
};
struct DefaultFace {
  const char* key;
  const char* label;
  const char* shortLabel;
  std::vector<DefaultWeight> weights;
};
struct DefaultPosition {
  const char* code;
  const char* shortLabel;
  const char* name;
  const char* line;
  std::vector<DefaultWeight> weights;
};
struct DefaultBand {
  int min, max;
  const char* label;
};

#include "players/RatingDefaults.inc"

std::vector<WeightedAttr> toWeights(const std::vector<DefaultWeight>& in) {
  std::vector<WeightedAttr> out;
  for (const auto& w : in)
    if (auto a = attrFromKey(w.key)) out.push_back({*a, w.w100});
  return out;
}

bool parseWeights(const Json& j, std::vector<WeightedAttr>& out, std::string* err, const std::string& owner) {
  out.clear();
  if (!j.is_object()) {
    if (err) *err = owner + ": pesos ausentes";
    return false;
  }
  int total = 0;
  for (auto it = j.begin(); it != j.end(); ++it) {
    auto a = attrFromKey(it.key());
    if (!a || !it->is_number()) {
      if (err) *err = owner + ": atributo desconhecido '" + it.key() + "'";
      return false;
    }
    int w = static_cast<int>(it->get<double>() * 100.0 + (it->get<double>() >= 0 ? 0.5 : -0.5));
    total += w;
    out.push_back({*a, w});
  }
  if (total != 100) {
    if (err) *err = owner + ": soma dos pesos diferente de 1,00";
    return false;
  }
  // Canonical order so comparisons don't depend on JSON key order.
  std::sort(out.begin(), out.end(), [](const WeightedAttr& x, const WeightedAttr& y) { return x.attr < y.attr; });
  return true;
}

void sortWeights(std::vector<WeightedAttr>& w) {
  std::sort(w.begin(), w.end(), [](const WeightedAttr& x, const WeightedAttr& y) { return x.attr < y.attr; });
}

RatingModel* gModel = nullptr;
}  // namespace

RatingModel::RatingModel() {
  for (const auto& a : kDefaultAttrs)
    if (auto at = attrFromKey(a.key)) attrs_.push_back({*at, a.key, a.label, a.group});
  for (const auto& f : kDefaultFace) {
    faces_.push_back({f.key, f.label, f.shortLabel, toWeights(f.weights)});
    sortWeights(faces_.back().weights);
  }
  for (const auto& f : kDefaultGkFace) {
    gkFaces_.push_back({f.key, f.label, f.shortLabel, toWeights(f.weights)});
    sortWeights(gkFaces_.back().weights);
  }
  positions_.resize(kPosCount);
  for (const auto& p : kDefaultPositions) {
    auto pos = posFromCode(p.code);
    if (!pos) continue;
    PositionDef d;
    d.pos = *pos;
    d.code = p.code;
    d.shortLabel = p.shortLabel;
    d.name = p.name;
    d.line = lineFromKey(p.line).value_or(Line::Midfield);
    d.weights = toWeights(p.weights);
    sortWeights(d.weights);
    positions_[static_cast<size_t>(*pos)] = std::move(d);
  }
  for (const auto& b : kDefaultBands) bands_.push_back({b.min, b.max, b.label});
}

bool RatingModel::loadJson(const Json& j, std::string* err) {
  RatingModel m;
  const Json* attrs = jarr(j, "attributes");
  const Json* faces = jarr(j, "faceStats");
  const Json* gk = jarr(j, "goalkeeperFaceStats");
  const Json* positions = jarr(j, "positions");
  const Json* bands = jarr(j, "bands");
  if (!attrs || !faces || !gk || !positions || !bands) {
    if (err) *err = "rating_model.json incompleto";
    return false;
  }
  if (attrs->size() != static_cast<size_t>(kAttrCount)) {
    if (err) *err = "rating_model.json: número de atributos inválido";
    return false;
  }
  for (const auto& a : *attrs) {
    auto at = attrFromKey(jstr(a, "key"));
    if (!at) {
      if (err) *err = "rating_model.json: atributo desconhecido";
      return false;
    }
    auto& d = m.attrs_[static_cast<size_t>(*at)];
    d.label = jstr(a, "label", d.label);
    d.group = jstr(a, "group", d.group);
  }
  auto loadFaces = [&](const Json& arr, std::vector<FaceStatDef>& out) {
    if (arr.size() != 6) {
      if (err) *err = "rating_model.json: são necessárias 6 estatísticas principais";
      return false;
    }
    out.clear();
    for (const auto& f : arr) {
      FaceStatDef d{jstr(f, "key"), jstr(f, "label"), jstr(f, "short"), {}};
      const Json* w = jobj(f, "weights");
      if (!w || !parseWeights(*w, d.weights, err, d.key)) return false;
      out.push_back(std::move(d));
    }
    return true;
  };
  if (!loadFaces(*faces, m.faces_) || !loadFaces(*gk, m.gkFaces_)) return false;
  for (const auto& p : *positions) {
    auto pos = posFromCode(jstr(p, "code"));
    if (!pos) {
      if (err) *err = "rating_model.json: posição desconhecida '" + jstr(p, "code") + "'";
      return false;
    }
    PositionDef& d = m.positions_[static_cast<size_t>(*pos)];
    d.shortLabel = jstr(p, "short", d.shortLabel);
    d.name = jstr(p, "name", d.name);
    d.line = lineFromKey(jstr(p, "line")).value_or(d.line);
    const Json* w = jobj(p, "weights");
    if (!w || !parseWeights(*w, d.weights, err, d.code)) return false;
  }
  m.bands_.clear();
  for (const auto& b : *bands) m.bands_.push_back({jint(b, "min", 1), jint(b, "max", 99), jstr(b, "label")});
  *this = std::move(m);
  return true;
}

int RatingModel::weighted(const Attributes& a, const std::vector<WeightedAttr>& w) {
  long total = 0;
  for (const auto& x : w) total += static_cast<long>(x.w100) * a.get(x.attr);
  long v = (total + 50) / 100;
  return static_cast<int>(std::clamp(v, 1L, 99L));
}

int RatingModel::overall(const Attributes& a, Pos p) const { return weighted(a, position(p).weights); }

int RatingModel::faceStat(const Attributes& a, size_t index, bool goalkeeper) const {
  const auto& f = faces(goalkeeper);
  return index < f.size() ? weighted(a, f[index].weights) : 0;
}

std::string RatingModel::bandLabel(int ovr) const {
  for (const auto& b : bands_)
    if (ovr >= b.min && ovr <= b.max) return b.label;
  return {};
}

bool RatingModel::sameAs(const RatingModel& o, std::string* diff) const {
  auto fail = [&](const std::string& what) {
    if (diff) *diff = what;
    return false;
  };
  for (size_t i = 0; i < attrs_.size(); ++i)
    if (attrs_[i].label != o.attrs_[i].label || attrs_[i].group != o.attrs_[i].group)
      return fail("atributo " + attrs_[i].key);
  auto sameFaces = [&](const std::vector<FaceStatDef>& x, const std::vector<FaceStatDef>& y) {
    if (x.size() != y.size()) return false;
    for (size_t i = 0; i < x.size(); ++i)
      if (x[i].key != y[i].key || x[i].label != y[i].label || x[i].shortLabel != y[i].shortLabel ||
          x[i].weights != y[i].weights)
        return false;
    return true;
  };
  if (!sameFaces(faces_, o.faces_)) return fail("estatísticas principais");
  if (!sameFaces(gkFaces_, o.gkFaces_)) return fail("estatísticas de goleiro");
  for (size_t i = 0; i < positions_.size(); ++i) {
    const auto& a = positions_[i];
    const auto& b = o.positions_[i];
    if (a.shortLabel != b.shortLabel || a.name != b.name || a.line != b.line || a.weights != b.weights)
      return fail("posição " + a.code);
  }
  if (bands_.size() != o.bands_.size()) return fail("faixas");
  for (size_t i = 0; i < bands_.size(); ++i)
    if (bands_[i].min != o.bands_[i].min || bands_[i].max != o.bands_[i].max || bands_[i].label != o.bands_[i].label)
      return fail("faixa " + bands_[i].label);
  return true;
}

const RatingModel& ratingModel() {
  static RatingModel defaults;
  return gModel ? *gModel : defaults;
}

void setRatingModel(const RatingModel& model) {
  static RatingModel storage;
  storage = model;
  gModel = &storage;
}

}  // namespace rsf
