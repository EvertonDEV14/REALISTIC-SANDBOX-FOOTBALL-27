#pragma once
#include <string>
#include <vector>

#include "core/Json.hpp"
#include "players/Attributes.hpp"
#include "players/Position.hpp"

namespace rsf {

struct WeightedAttr {
  Attr attr;
  int w100;  // weight in hundredths
  bool operator==(const WeightedAttr&) const = default;
};

struct AttrDef {
  Attr attr;
  std::string key, label, group;
};

struct FaceStatDef {
  std::string key, label, shortLabel;
  std::vector<WeightedAttr> weights;
};

struct PositionDef {
  Pos pos = Pos::CM;
  std::string code, shortLabel, name;
  Line line = Line::Midfield;
  std::vector<WeightedAttr> weights;
};

struct BandDef {
  int min = 1, max = 99;
  std::string label;
};

// Converts the 28 detailed attributes into the overall (per position) and the
// six headline stats. Exact integer arithmetic shared with the data pipeline:
// value = (sum(w100 * attr) + 50) / 100, clamped to 1..99.
class RatingModel {
 public:
  RatingModel();  // compiled defaults (src/players/RatingDefaults.inc)

  // Replaces the definitions with those in data/rules/rating_model.json.
  // Returns false (and keeps the current definitions) if the file is invalid.
  bool loadJson(const Json& j, std::string* err);

  static int weighted(const Attributes& a, const std::vector<WeightedAttr>& w);
  int overall(const Attributes& a, Pos p) const;
  int faceStat(const Attributes& a, size_t index, bool goalkeeper) const;

  const std::vector<AttrDef>& attributes() const { return attrs_; }
  const AttrDef& attribute(Attr a) const { return attrs_[static_cast<size_t>(a)]; }
  const std::vector<FaceStatDef>& faces(bool goalkeeper) const { return goalkeeper ? gkFaces_ : faces_; }
  const PositionDef& position(Pos p) const { return positions_[static_cast<size_t>(p)]; }
  std::string bandLabel(int overall) const;

  // Compares weights/labels with another model; used to verify that the JSON
  // file and the compiled defaults agree.
  bool sameAs(const RatingModel& other, std::string* diff) const;

 private:
  std::vector<AttrDef> attrs_;
  std::vector<FaceStatDef> faces_, gkFaces_;
  std::vector<PositionDef> positions_;
  std::vector<BandDef> bands_;
};

const RatingModel& ratingModel();
void setRatingModel(const RatingModel& model);

}  // namespace rsf
