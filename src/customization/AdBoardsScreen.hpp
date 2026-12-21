#pragma once
#include <memory>
#include <string>

#include "app/Screen.hpp"

namespace rsf {

// Editor of the LED board advertising: picks a list (default, a competition,
// a club or a stadium), edits its ads (up to 8: picture, text, colours, how
// the picture fits) and shows the 8 slots of an example match with the lists
// combined the way the match combines them. Changes are saved at once in
// saves/universes/<id>/ads.json.
//
// `tab` 0 default, 1 competitions, 2 clubs, 3 stadiums; `id` preselects a
// list of that tab (a league id, a club id or a stadium id).
std::unique_ptr<Screen> makeAdBoardsScreen(int tab = 0, std::string id = {});

}  // namespace rsf
