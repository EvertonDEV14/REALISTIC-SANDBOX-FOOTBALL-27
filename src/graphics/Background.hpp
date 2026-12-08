#pragma once
#include "raylib.h"

namespace rsf {

enum class Backdrop { Menu, Hub, Calm, None };

// Animated RSF27 backdrop: navy gradient, blue glows, angular light shards and
// luminous lines. Covers the whole visible area (beyond 16:9 when needed).
// `image` (optional) is a player-imported background shown under a dark veil.
void drawBackdrop(Backdrop style, float time, bool animate, const Texture2D* image = nullptr);

}  // namespace rsf
