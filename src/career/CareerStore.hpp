#pragma once
#include <optional>
#include <string>
#include <vector>

#include "career/Career.hpp"
#include "core/Paths.hpp"

namespace rsf {

// Summary used by the "continue / load career" screens.
struct CareerSummary {
  std::string id;
  std::string name;
  std::string managerName;
  std::string clubId;
  std::string season;
  Date currentDate;
  std::string updatedAt;
  bool compatible = true;  // false when written by a newer game version
  std::string problem;     // why it cannot be loaded
};

// Career saves live in saves/careers/<id>.json (one file per career).
class CareerStore {
 public:
  explicit CareerStore(AppPaths paths) : paths_(std::move(paths)) {}

  std::vector<CareerSummary> list() const;  // most recent first
  std::optional<CareerSummary> latest() const;
  bool load(const std::string& id, CareerSave& out, std::string* err) const;
  bool save(CareerSave& career, std::string* err) const;  // updates updatedAt
  bool remove(const std::string& id, std::string* err) const;

 private:
  std::filesystem::path fileFor(const std::string& id) const;
  AppPaths paths_;
};

}  // namespace rsf
