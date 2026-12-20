#include "players/PenaltyStyle.hpp"

#include <algorithm>
#include <array>

namespace rsf {

namespace {

struct StyleNames {
  PenaltyStyle style;
  const char* key;
  const char* label;
  const char* name;
  const char* about;
};

const std::array<StyleNames, kPenaltyStyleCount> kNames = {{
    {PenaltyStyle::Normal, "traditional", "TRADICIONAL", "Tradicional",
     "Corrida normal de poucos passos, sem surpresa: o chute mais firme."},
    {PenaltyStyle::Stutter, "stutter", "PARADINHA", "Paradinha",
     "Quase para antes da bola olhando o goleiro: se ele cair antes, dá para mudar a mira. Um pouco menos precisa."},
    {PenaltyStyle::Quick, "short-run", "CORRIDA CURTA", "Corrida curta",
     "Um ou dois passos e o chute logo: o goleiro tem pouco tempo para ler a cobrança."},
    {PenaltyStyle::Pause, "pause", "PAUSA", "Pausa antes do chute",
     "Segura o último passo por um instante antes de bater: quebra o tempo do goleiro."},
    {PenaltyStyle::LongRun, "long-run", "CORRIDA LONGA", "Corrida longa",
     "Sai de longe e chega rápido: a bola vai mais forte, um pouco menos colocada."},
    {PenaltyStyle::ShortSteps, "short-steps", "PASSOS CURTOS", "Característico: passos curtos",
     "Trote de passos curtos e rápidos até a bola: o goleiro não acerta o momento do chute."},
}};

const StyleNames& namesOf(PenaltyStyle s) {
  int k = std::clamp(static_cast<int>(s), 0, kPenaltyStyleCount - 1);
  return kNames[static_cast<size_t>(k)];
}

}  // namespace

const char* penaltyStyleKey(PenaltyStyle s) { return namesOf(s).key; }
const char* penaltyStyleLabel(PenaltyStyle s) { return namesOf(s).label; }
const char* penaltyStyleName(PenaltyStyle s) { return namesOf(s).name; }
const char* penaltyStyleAbout(PenaltyStyle s) { return namesOf(s).about; }

std::optional<PenaltyStyle> penaltyStyleFromKey(std::string_view key) {
  for (const StyleNames& n : kNames)
    if (key == n.key) return n.style;
  return std::nullopt;
}

PenaltyStyle nextPenaltyStyle(PenaltyStyle s) {
  return static_cast<PenaltyStyle>((static_cast<int>(s) + 1) % kPenaltyStyleCount);
}

PenaltyStyle generatedPenaltyStyle(const std::string& id, int composure, int shotPower) {
  // a draw of its own from the id (not the one of the foot or the look)
  uint32_t h = 2166136261u;
  for (unsigned char c : id) h = (h ^ c) * 16777619u;
  h = (h ^ 0x9e3779b9u) * 16777619u;
  h ^= h >> 16;
  h *= 0x7feb352dU;
  h ^= h >> 15;
  h *= 0x846ca68bU;
  h ^= h >> 16;
  float cool = std::clamp(static_cast<float>(composure), 0.0f, 99.0f) / 99.0f;
  float power = std::clamp(static_cast<float>(shotPower), 0.0f, 99.0f) / 99.0f;
  // weights by style (the order of the enum)
  std::array<float, kPenaltyStyleCount> w = {
      36.0f,                       // traditional
      6.0f + 14.0f * cool,         // stutter: the cool heads
      12.0f,                       // short run
      7.0f + 9.0f * cool,          // pause
      6.0f + 14.0f * power,        // long run: the powerful strikers
      9.0f,                        // short steps
  };
  float total = 0.0f;
  for (float x : w) total += x;
  float u = static_cast<float>(h % 100000u) / 100000.0f * total;
  for (int k = 0; k < kPenaltyStyleCount; ++k) {
    if (u < w[static_cast<size_t>(k)]) return static_cast<PenaltyStyle>(k);
    u -= w[static_cast<size_t>(k)];
  }
  return PenaltyStyle::Normal;
}

}  // namespace rsf
