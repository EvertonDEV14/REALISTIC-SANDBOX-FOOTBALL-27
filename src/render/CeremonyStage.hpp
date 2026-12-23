#pragma once
// The things a final is staged with, built in code in the competition's own
// colours and with its own name (nothing written here belongs to one
// competition): the pedestal of the trophy, the round dais it stands on in
// the middle of the pitch, the frame round the mouth of the tunnel the teams
// come out of, the emblem of the competition (its trophy's outline). Geometry and pictures only: render/CeremonyRenderer uploads and
// draws them.
#include <string>

#include "raylib.h"
#include "render/Gfx.hpp"

namespace rsf::render {

class SceneFont;

// The competition's two colours as the pedestal and the stage wear them: the
// darker one covers them, the other one is their accent; `ink` is what is
// written on the first (the lightest of the accent and white that reads well).
struct CeremonyPalette {
  Color base{40, 60, 160, 255}, accent{255, 255, 255, 255}, ink{255, 255, 255, 255};
  Color ornament{255, 198, 88, 255};  // diamonds and lines: gold, or the ink on a colour gold is lost on
};
CeremonyPalette ceremonyPalette(Color primary, Color secondary);
// How much lighter one colour is than the other (WCAG contrast ratio, 1..21).
float contrastRatio(Color a, Color b);

namespace stage {

// The round emblem of a competition (size x size): the outline of its
// trophy (`model`, TrophyModel) in gold on its own colour, a ring round it.
// Clear outside the ring. To unload.
Image emblem(int model, const CeremonyPalette& pal, int size);

// The pedestal, standing on y = 0 round the y axis, podium::kPlinthHeight
// high: `solid` for the metal shader (enamel, gold, stone), `light` its ring
// of light and `print` what is printed on it, both for the lit shader; the
// print's texture is pedestalPrint().
void buildPedestal(gfx::MeshBuilder& solid, gfx::MeshBuilder& light, gfx::MeshBuilder& print, const CeremonyPalette& pal);
// Its texture: the competition's name running round it and its emblem.
Image pedestalPrint(const std::string& name, int trophy, const CeremonyPalette& pal, const SceneFont& font);
// The dais of two round steps under it (podium::kDaisHeight high).
void buildDais(gfx::MeshBuilder& solid, gfx::MeshBuilder& light, const CeremonyPalette& pal);

// The frame round the mouth of the tunnel (StadiumModel, canopy), in its
// place in the stadium: enamel in the competition's colour between two gold
// edges, a line of light along it.
void buildGate(gfx::MeshBuilder& solid, gfx::MeshBuilder& light, const CeremonyPalette& pal);

// A round contact shadow (size x size, white: tinted when drawn), dark
// inside `core` (0..1 of its radius) and fading out to its edge. To unload.
Image contactShadow(int size, float core);

}  // namespace stage

}  // namespace rsf::render
