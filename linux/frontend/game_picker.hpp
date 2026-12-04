// Finding the game folder: automatic search (home, ~/Games, SD cards and USB drives), then a folder dialog
// (kdialog / zenity) when it is not found, and saving the answer in the settings file.
#pragma once

#include <string>

namespace cyport::lnx {

// The folder that holds Cyberpunk2077.app for what the user picked: that folder, the .app (or a folder inside it), or
// a folder that contains the game folder. "" when there is no game there.
std::string resolve_game_root(const std::string& picked);
// Looks next to the AppImage, in ~, ~/Games and the mounted drives (/run/media/$USER/*, two levels down). "" when not found.
std::string find_game_root_automatically();
// Asks with a message box and a folder dialog until the game is found or the user quits ("" = quit).
std::string ask_for_game_root(const std::string& looked_at);
// Writes game_dir = dir into the settings file (adds it if missing).
bool save_game_dir(const std::string& cfg_path, const std::string& dir);

}  // namespace cyport::lnx
