#include "teams/Crest.hpp"

namespace rsf {

namespace {
const char* kShapeKeys[] = {"shield", "round", "pointed", "modern", "classic", "badge"};
const char* kShapeLabels[] = {"Escudo", "Circular", "Pontiagudo", "Moderno", "Clássico", "Distintivo"};
const char* kPatternKeys[] = {"plain", "stripes", "halves", "sash", "chevron", "band"};
const char* kPatternLabels[] = {"Liso", "Listras", "Metades", "Faixa diagonal", "Divisa", "Faixa horizontal"};
}  // namespace

const char* crestShapeKey(CrestShape s) { return kShapeKeys[static_cast<int>(s)]; }
CrestShape crestShapeFromKey(std::string_view k) {
  for (int i = 0; i < kCrestShapeCount; ++i)
    if (k == kShapeKeys[i]) return static_cast<CrestShape>(i);
  return CrestShape::Shield;
}
const char* crestShapeLabel(CrestShape s) { return kShapeLabels[static_cast<int>(s)]; }
const char* crestPatternKey(CrestPattern p) { return kPatternKeys[static_cast<int>(p)]; }
CrestPattern crestPatternFromKey(std::string_view k) {
  for (int i = 0; i < kCrestPatternCount; ++i)
    if (k == kPatternKeys[i]) return static_cast<CrestPattern>(i);
  return CrestPattern::Plain;
}
const char* crestPatternLabel(CrestPattern p) { return kPatternLabels[static_cast<int>(p)]; }

CrestSpec crestFromJson(const Json& j, const CrestSpec& fb) {
  CrestSpec c = fb;
  if (!j.is_object()) return c;
  c.shape = crestShapeFromKey(jstr(j, "shape", crestShapeKey(fb.shape)));
  c.pattern = crestPatternFromKey(jstr(j, "pattern", crestPatternKey(fb.pattern)));
  c.primary = Rgb::hex(jstr(j, "primary"), fb.primary);
  c.secondary = Rgb::hex(jstr(j, "secondary"), fb.secondary);
  c.accent = Rgb::hex(jstr(j, "accent"), fb.accent);
  c.text = jstr(j, "text", fb.text);
  return c;
}

Json crestToJson(const CrestSpec& c) {
  return Json{{"type", "procedural"},
              {"shape", crestShapeKey(c.shape)},
              {"pattern", crestPatternKey(c.pattern)},
              {"primary", c.primary.toHex()},
              {"secondary", c.secondary.toHex()},
              {"accent", c.accent.toHex()},
              {"text", c.text}};
}

}  // namespace rsf
