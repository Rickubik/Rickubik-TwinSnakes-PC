// What the game asks of Android itself, through the activity (java/.../GameActivity.java).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "../runtime/http.h"

namespace rt::android {

void restart(bool toTitle,
             bool toLauncher);  // a new instance takes over, then this process ends (returns if it could not)
void leave();                // the game is closing: its task goes too, so the system does not start it again
int fetch(const http::Request& request,
          const std::function<bool(const char*, size_t, uint64_t)>& received);  // the status
bool decodeAudio(const std::string& path, std::vector<int16_t>& out, int& rate, int& channels);

}  // namespace rt::android
