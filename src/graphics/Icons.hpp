#pragma once
#include <cstdint>

#include "raylib.h"

namespace rsf {

// Vector icons drawn with primitives (no image assets, any size).
enum class Icon : uint8_t {
  None,
  ChevronLeft, ChevronRight, ChevronUp, ChevronDown, ArrowLeft, ArrowRight,
  Check, Close, Plus, Minus, Play, Pause, Stop,
  Gear, Home, Trophy, Calendar, Users, User, Shirt, Ball, Folder, Image, Music,
  Trash, Edit, Save, Lock, Warning, Info, Star, Mail, Money, Chart, Stadium, Clock,
  Power, Search, Refresh, Swap, Volume, Keyboard, Gamepad, Upload, Shield, Briefcase,
  Palette, Formation, Flag, Bolt, List, Grid,
};

void drawIcon(Icon icon, Rectangle box, Color color);

}  // namespace rsf
