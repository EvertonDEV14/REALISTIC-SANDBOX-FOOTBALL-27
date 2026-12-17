#include "controls/Bindings.hpp"

#include <raylib.h>

namespace rsf::controls {

namespace {

const std::array<CmdInfo, kCmdCount> kTable = {{
    {Cmd::MoveUp, "moveUp", "Mover para cima", "Movimenta o jogador para o fundo da tela", Ctx::Movement, key(KEY_W), {}},
    {Cmd::MoveDown, "moveDown", "Mover para baixo", "Movimenta o jogador para a frente da tela", Ctx::Movement, key(KEY_S), {}},
    {Cmd::MoveLeft, "moveLeft", "Mover para a esquerda", "", Ctx::Movement, key(KEY_A), {}},
    {Cmd::MoveRight, "moveRight", "Mover para a direita", "", Ctx::Movement, key(KEY_D), {}},
    {Cmd::Sprint, "sprint", "Correr", "Segure para correr (gasta energia)", Ctx::Movement, key(KEY_LEFT_SHIFT), {}},
    {Cmd::Shoot, "shoot", "Chutar", "Segure para dar força; mira no cursor do mouse", Ctx::Attack, mouse(MOUSE_BUTTON_LEFT), {}},
    {Cmd::Pass, "pass", "Passe", "Passe para o companheiro mais próximo do cursor (segure para mais força)", Ctx::Attack,
     mouse(MOUSE_BUTTON_RIGHT), {}},
    {Cmd::ThroughPass, "throughPass", "Passe em profundidade", "Lança o companheiro no espaço à frente dele", Ctx::Attack,
     key(KEY_Q), {}},
    {Cmd::LoftedPass, "loftedPass", "Passe alto / cruzamento", "Bola pelo alto para o companheiro ou para o cursor",
     Ctx::Attack, key(KEY_F), {}},
    {Cmd::FinesseMod, "finesse", "Chute colocado (modificador)", "Segure ao soltar o chute para colocar com efeito",
     Ctx::Attack, key(KEY_LEFT_CONTROL), {}},
    {Cmd::LowShotMod, "lowShot", "Chute rasteiro (modificador)", "Segure ao soltar o chute para bater rasteiro", Ctx::Attack,
     key(KEY_C), {}},
    {Cmd::ChipMod, "chip", "Cavadinha (modificador)", "Segure ao soltar o chute para encobrir o goleiro", Ctx::Attack,
     key(KEY_R), {}},
    {Cmd::Shield, "shield", "Proteger a bola", "Segure para proteger a bola com o corpo", Ctx::Attack, key(KEY_SPACE), {}},
    {Cmd::SwitchPlayer, "switchPlayer", "Trocar jogador", "Seleciona o companheiro em melhor posição", Ctx::Defense,
     key(KEY_E), {}},
    {Cmd::Tackle, "tackle", "Desarme", "Tenta tirar a bola do adversário", Ctx::Defense, key(KEY_SPACE), {}},
    {Cmd::Slide, "slide", "Carrinho", "Desarme deslizando (arriscado)", Ctx::Defense, key(KEY_X), {}},
    {Cmd::Press, "press", "Pressionar", "Segure para pressionar o portador da bola", Ctx::Defense, mouse(MOUSE_BUTTON_LEFT), {}},
    {Cmd::Jockey, "jockey", "Conter", "Segure para acompanhar o atacante de frente", Ctx::Defense, mouse(MOUSE_BUTTON_RIGHT),
     {}},
    {Cmd::TeammatePress, "teammatePress", "Chamar pressão do companheiro", "Segure para um companheiro também pressionar",
     Ctx::Defense, key(KEY_C), {}},
    {Cmd::KeeperRush, "keeperRush", "Saída do goleiro", "Segure para o goleiro sair em direção à bola", Ctx::Defense,
     key(KEY_Q), {}},
    {Cmd::Pause, "pause", "Pausar", "Abre o menu de pausa", Ctx::Global, key(KEY_ESCAPE), key(KEY_P)},
    {Cmd::ToggleRadar, "toggleRadar", "Mostrar/ocultar radar", "", Ctx::Global, key(KEY_TAB), {}},
    {Cmd::CameraZoom, "cameraZoom", "Aproximar/afastar câmera", "Alterna entre câmera aberta e próxima", Ctx::Global,
     key(KEY_V), {}},
    {Cmd::SkipScene, "skipScene", "Pular cena", "Pula a preparação de uma bola parada (o cobrador já na marca)",
     Ctx::Global, key(KEY_ENTER), {}},
    {Cmd::PenaltyStyle, "penaltyStyle", "Estilo do pênalti", "Alterna entre normal, paradinha e rápida antes da cobrança",
     Ctx::Attack, key(KEY_T), {}},
}};

const char* mouseName(int b) {
  switch (b) {
    case MOUSE_BUTTON_LEFT: return "Botão esquerdo";
    case MOUSE_BUTTON_RIGHT: return "Botão direito";
    case MOUSE_BUTTON_MIDDLE: return "Botão do meio";
    case MOUSE_BUTTON_SIDE: return "Botão lateral";
    case MOUSE_BUTTON_EXTRA: return "Botão extra";
    case MOUSE_BUTTON_FORWARD: return "Botão avançar";
    case MOUSE_BUTTON_BACK: return "Botão voltar";
    default: return "Botão do mouse";
  }
}

bool rawDown(const Binding& b) {
  if (b.device == Binding::Key) return IsKeyDown(b.code);
  if (b.device == Binding::Mouse) return IsMouseButtonDown(b.code);
  return false;
}
bool rawPressed(const Binding& b) {
  if (b.device == Binding::Key) return IsKeyPressed(b.code);
  if (b.device == Binding::Mouse) return IsMouseButtonPressed(b.code);
  return false;
}
bool rawReleased(const Binding& b) {
  if (b.device == Binding::Key) return IsKeyReleased(b.code);
  if (b.device == Binding::Mouse) return IsMouseButtonReleased(b.code);
  return false;
}

}  // namespace

const std::array<CmdInfo, kCmdCount>& commandTable() { return kTable; }
const CmdInfo& info(Cmd c) { return kTable[static_cast<size_t>(c)]; }

const char* ctxLabel(Ctx c) {
  switch (c) {
    case Ctx::Global: return "Geral";
    case Ctx::Movement: return "Movimento";
    case Ctx::Attack: return "Com a bola";
    case Ctx::Defense: return "Sem a bola";
  }
  return "";
}

bool contextsOverlap(Ctx a, Ctx b) {
  if (a == Ctx::Global || b == Ctx::Global || a == Ctx::Movement || b == Ctx::Movement) return true;
  return a == b;
}

ControlMap defaultControls() {
  ControlMap m;
  for (const auto& c : kTable) {
    m.set(c.cmd, 0, c.primary);
    m.set(c.cmd, 1, c.secondary);
  }
  return m;
}

namespace {
Json bindingToJson(const Binding& b) {
  if (b.device == Binding::None) return nullptr;
  return Json{{"device", b.device == Binding::Key ? "key" : "mouse"}, {"code", b.code}};
}
bool bindingFromJson(const Json& j, Binding* out) {
  if (j.is_null()) {
    *out = Binding{};
    return true;
  }
  if (!j.is_object()) return false;
  std::string dev = jstr(j, "device");
  int code = jint(j, "code", -1);
  if (code < 0 || code > 512) return false;
  if (dev == "key") *out = key(code);
  else if (dev == "mouse" && code <= MOUSE_BUTTON_BACK) *out = mouse(code);
  else return false;
  return true;
}
}  // namespace

Json controlsToJson(const ControlMap& m) {
  Json j = Json::object();
  for (const auto& c : kTable) {
    j[c.id] = Json::array({bindingToJson(m.get(c.cmd, 0)), bindingToJson(m.get(c.cmd, 1))});
  }
  return j;
}

ControlMap controlsFromJson(const Json& j, const ControlMap& base) {
  ControlMap m = base;
  if (!j.is_object()) return m;
  for (const auto& c : kTable) {
    auto it = j.find(c.id);
    if (it == j.end() || !it->is_array()) continue;
    for (size_t s = 0; s < 2 && s < it->size(); ++s) {
      Binding b;
      if (bindingFromJson((*it)[s], &b)) m.set(c.cmd, static_cast<int>(s), b);
    }
  }
  return m;
}

std::string keyName(int k) {
  if (k >= KEY_A && k <= KEY_Z) return std::string(1, static_cast<char>('A' + (k - KEY_A)));
  if (k >= KEY_ZERO && k <= KEY_NINE) return std::string(1, static_cast<char>('0' + (k - KEY_ZERO)));
  if (k >= KEY_F1 && k <= KEY_F12) return "F" + std::to_string(k - KEY_F1 + 1);
  if (k >= KEY_KP_0 && k <= KEY_KP_9) return "Num " + std::to_string(k - KEY_KP_0);
  switch (k) {
    case KEY_SPACE: return "Espaço";
    case KEY_ESCAPE: return "Esc";
    case KEY_ENTER: return "Enter";
    case KEY_TAB: return "Tab";
    case KEY_BACKSPACE: return "Backspace";
    case KEY_INSERT: return "Insert";
    case KEY_DELETE: return "Delete";
    case KEY_RIGHT: return "Seta direita";
    case KEY_LEFT: return "Seta esquerda";
    case KEY_DOWN: return "Seta baixo";
    case KEY_UP: return "Seta cima";
    case KEY_PAGE_UP: return "Page Up";
    case KEY_PAGE_DOWN: return "Page Down";
    case KEY_HOME: return "Home";
    case KEY_END: return "End";
    case KEY_CAPS_LOCK: return "Caps Lock";
    case KEY_LEFT_SHIFT: return "Shift esq.";
    case KEY_RIGHT_SHIFT: return "Shift dir.";
    case KEY_LEFT_CONTROL: return "Ctrl esq.";
    case KEY_RIGHT_CONTROL: return "Ctrl dir.";
    case KEY_LEFT_ALT: return "Alt esq.";
    case KEY_RIGHT_ALT: return "Alt dir.";
    case KEY_APOSTROPHE: return "'";
    case KEY_COMMA: return ",";
    case KEY_MINUS: return "-";
    case KEY_PERIOD: return ".";
    case KEY_SLASH: return "/";
    case KEY_SEMICOLON: return ";";
    case KEY_EQUAL: return "=";
    case KEY_LEFT_BRACKET: return "[";
    case KEY_BACKSLASH: return "\\";
    case KEY_RIGHT_BRACKET: return "]";
    case KEY_GRAVE: return "`";
    case KEY_KP_DECIMAL: return "Num ,";
    case KEY_KP_DIVIDE: return "Num /";
    case KEY_KP_MULTIPLY: return "Num *";
    case KEY_KP_SUBTRACT: return "Num -";
    case KEY_KP_ADD: return "Num +";
    case KEY_KP_ENTER: return "Num Enter";
    default: return "Tecla " + std::to_string(k);
  }
}

std::string bindingLabel(const Binding& b) {
  if (b.device == Binding::Key) return keyName(b.code);
  if (b.device == Binding::Mouse) return mouseName(b.code);
  return "—";
}

std::vector<Conflict> findConflicts(const ControlMap& m) {
  std::vector<Conflict> out;
  for (int a = 0; a < kCmdCount; ++a) {
    for (int b = a + 1; b < kCmdCount; ++b) {
      if (!contextsOverlap(kTable[a].ctx, kTable[b].ctx)) continue;
      for (int sa = 0; sa < 2; ++sa) {
        const Binding& ba = m.b[a][sa];
        if (ba.empty()) continue;
        for (int sb = 0; sb < 2; ++sb) {
          if (ba == m.b[b][sb]) out.push_back({kTable[a].cmd, kTable[b].cmd, ba});
        }
      }
    }
  }
  return out;
}

AssignCheck checkAssign(const ControlMap& m, Cmd cmd, int slot, const Binding& b) {
  AssignCheck r;
  slot = slot == 0 ? 0 : 1;
  if (m.get(cmd, slot) == b) {
    r.unchanged = true;
    return r;
  }
  if (b.empty()) return r;
  r.otherSlot = m.get(cmd, 1 - slot) == b;
  for (const auto& c : kTable) {
    if (c.cmd == cmd) continue;
    for (int s = 0; s < 2; ++s) {
      if (!(m.get(c.cmd, s) == b)) continue;
      if (contextsOverlap(info(cmd).ctx, c.ctx)) r.clashes.push_back({c.cmd, s});
      else r.shared.push_back(c.cmd);
    }
  }
  return r;
}

void applyAssign(ControlMap& m, Cmd cmd, int slot, const Binding& b, bool swapClashes) {
  slot = slot == 0 ? 0 : 1;
  AssignCheck chk = checkAssign(m, cmd, slot, b);
  if (chk.unchanged) return;
  Binding previous = m.get(cmd, slot);
  if (chk.otherSlot) m.set(cmd, 1 - slot, previous);
  m.set(cmd, slot, b);
  if (swapClashes)
    for (const auto& [c, s] : chk.clashes) m.set(c, s, previous);
}

std::vector<Cmd> unboundCommands(const ControlMap& m) {
  std::vector<Cmd> out;
  for (const auto& c : kTable) {
    if (m.get(c.cmd, 0).empty() && m.get(c.cmd, 1).empty()) out.push_back(c.cmd);
  }
  return out;
}

bool down(const ControlMap& m, Cmd c) { return rawDown(m.get(c, 0)) || rawDown(m.get(c, 1)); }
bool pressed(const ControlMap& m, Cmd c) { return rawPressed(m.get(c, 0)) || rawPressed(m.get(c, 1)); }
bool released(const ControlMap& m, Cmd c) { return rawReleased(m.get(c, 0)) || rawReleased(m.get(c, 1)); }

bool captureBinding(Binding* out) {
  int k = GetKeyPressed();
  if (k > 0) {
    *out = key(k);
    return true;
  }
  for (int b = MOUSE_BUTTON_LEFT; b <= MOUSE_BUTTON_BACK; ++b) {
    if (IsMouseButtonPressed(b)) {
      *out = mouse(b);
      return true;
    }
  }
  return false;
}

}  // namespace rsf::controls
