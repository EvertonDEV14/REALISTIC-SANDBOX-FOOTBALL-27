#pragma once
#include "raylib.h"

namespace rsf {

// RSF27 wordmark (original identity): "REALISTIC SANDBOX" over "FOOTBALL" and
// a lime "27" plate. Returns the drawn width.
float drawGameLogo(Vector2 topLeft, float height, float alpha = 1.0f);
float gameLogoWidth(float height);

}  // namespace rsf
