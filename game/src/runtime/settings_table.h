// settings.ini's keys (settings_table.cpp): a setting's text into its member and back. No file, no window: tests/settings.
#pragma once
#include <string>
#include <vector>

#include "settings.h"

namespace rt::settings {
enum class Taken { Yes, NotAValue, NoSuchKey };  // (NotAValue: the setting stays as it was)
Taken take(Settings& s, const std::string& key, const std::string& value);
std::string fileText(const Settings& s);  // the whole settings.ini, with the lines that explain it
std::vector<std::string> fileKeys();  // in the file's order, without the actions' keys and buttons
bool perfDefaultsSeen();  // a file read so far had perf_defaults
std::string cheatItemNames(unsigned long long bits);  // cheat_list.h's keys, comma-separated
std::string cheatWeaponNames(unsigned long long bits);
}  // namespace rt::settings
