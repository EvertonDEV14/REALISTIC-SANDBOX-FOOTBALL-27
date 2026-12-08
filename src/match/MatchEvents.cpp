#include "match/MatchEvents.hpp"

namespace rsf::match {

const char* restartLabel(RestartKind k) {
  switch (k) {
    case RestartKind::None: return "";
    case RestartKind::Kickoff: return "Saída de bola";
    case RestartKind::ThrowIn: return "Lateral";
    case RestartKind::Corner: return "Escanteio";
    case RestartKind::GoalKick: return "Tiro de meta";
    case RestartKind::FreeKick: return "Tiro livre direto";
    case RestartKind::IndirectFreeKick: return "Tiro livre indireto";
    case RestartKind::Penalty: return "Pênalti";
    case RestartKind::DropBall: return "Bola ao chão";
  }
  return "";
}

}  // namespace rsf::match
