#pragma once
#include <array>
#include <string>
#include <vector>

#include "core/Json.hpp"

namespace rsf::controls {

// Where a command is used. Commands of contexts that are never active at the
// same time (attacking vs defending) may share a key; everything else must
// be unique.
enum class Ctx : uint8_t { Global, Movement, Attack, Defense };

// Every match command that can be remapped (keyboard and mouse only).
enum class Cmd : uint8_t {
  MoveUp, MoveDown, MoveLeft, MoveRight, Sprint,
  Shoot, Pass, ThroughPass, LoftedPass, FinesseMod, LowShotMod, ChipMod, Shield,
  SwitchPlayer, Tackle, Slide, Press, Jockey, TeammatePress, KeeperRush,
  Pause, ToggleRadar, CameraZoom, SkipScene, PenaltyStyle,
  Count
};
inline constexpr int kCmdCount = static_cast<int>(Cmd::Count);

struct Binding {
  enum Device : uint8_t { None, Key, Mouse } device = None;
  int code = 0;  // raylib KeyboardKey or MouseButton
  bool operator==(const Binding&) const = default;
  bool empty() const { return device == None; }
};
inline Binding key(int k) { return Binding{Binding::Key, k}; }
inline Binding mouse(int b) { return Binding{Binding::Mouse, b}; }

struct CmdInfo {
  Cmd cmd;
  const char* id;     // stable JSON key
  const char* label;  // shown to the player (pt-BR)
  const char* help;
  Ctx ctx;
  Binding primary;
  Binding secondary;
};
const std::array<CmdInfo, kCmdCount>& commandTable();
const CmdInfo& info(Cmd c);
const char* ctxLabel(Ctx c);
bool contextsOverlap(Ctx a, Ctx b);

struct ControlMap {
  std::array<std::array<Binding, 2>, kCmdCount> b{};
  const Binding& get(Cmd c, int slot) const { return b[static_cast<size_t>(c)][static_cast<size_t>(slot)]; }
  void set(Cmd c, int slot, Binding v) { b[static_cast<size_t>(c)][static_cast<size_t>(slot)] = v; }
  bool operator==(const ControlMap&) const = default;
};

ControlMap defaultControls();
Json controlsToJson(const ControlMap& m);
ControlMap controlsFromJson(const Json& j, const ControlMap& base);

std::string bindingLabel(const Binding& b);  // "W", "Shift esq.", "Botão esquerdo"
std::string keyName(int key);

struct Conflict {
  Cmd a, b;
  Binding binding;
};
// Same key/button used by two commands whose contexts can be active together.
std::vector<Conflict> findConflicts(const ControlMap& m);
// Commands without any binding.
std::vector<Cmd> unboundCommands(const ControlMap& m);

// What happens if `b` becomes key `slot` of `cmd` (remapping screen).
struct AssignCheck {
  bool unchanged = false;                    // it already is
  bool otherSlot = false;                    // it is the command's other key: the two are swapped
  std::vector<std::pair<Cmd, int>> clashes;  // used by commands active at the same time (conflict)
  std::vector<Cmd> shared;                   // used by commands never active together (allowed)
};
AssignCheck checkAssign(const ControlMap& m, Cmd cmd, int slot, const Binding& b);
// Applies it. With swapClashes the clashing commands get the key `cmd` had before.
void applyAssign(ControlMap& m, Cmd cmd, int slot, const Binding& b, bool swapClashes);

// ---- Runtime queries (raylib input) ----
bool down(const ControlMap& m, Cmd c);
bool pressed(const ControlMap& m, Cmd c);
bool released(const ControlMap& m, Cmd c);
// Key or mouse button pressed this frame (for the remapping screen).
bool captureBinding(Binding* out);

}  // namespace rsf::controls
