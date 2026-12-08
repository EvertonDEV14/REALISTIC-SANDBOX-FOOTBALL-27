#pragma once
#include <functional>
#include <memory>
#include <string>

#include "app/Screen.hpp"

namespace rsf {

struct Stadium;

// "45.000 lugares · Grama natural · médio, cobertura parcial"
std::string stadiumSummary(const Stadium& st);

// Stadiums of the universe: search, created/edited badges, new stadium.
std::unique_ptr<Screen> makeStadiumListScreen();

// Stadium editor with a live 3D preview (the same scene the match draws):
// data, structure of the generated stands, pitch pattern, seats, imported
// 3D model and crowd ambience. `stadiumId` empty = new stadium. `clubId`
// gives the colours of the preview (seats in club colours and fans);
// otherwise a club that plays there. `onSaved` receives the id after each
// save (the club editor uses it to adopt a new stadium).
std::unique_ptr<Screen> makeStadiumEditorScreen(std::string stadiumId, std::string clubId = {},
                                                std::function<void(const std::string&)> onSaved = {});

}  // namespace rsf
