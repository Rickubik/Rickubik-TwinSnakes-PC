#include "stage_area.h"

#include <mutex>

namespace rt::stagearea {

// The areas in the game's own words (its save screen's list); stages not confirmed are left out.
const char* name(const std::string& stage) {
    static constexpr struct {
        const char* stage;
        const char* area;
    } kAreas[] = {
        {"area01a", "Cargo Dock"},
        {"area02a", "Heliport"},
        {"area05a", "Holding Cells"},
        {"area06a", "Armory"},
        {"area07a", "Tank Hangar"},
        {"area08b", "Canyon"},
        {"area09a", "Nuke Building 1F"},
        {"area10a", "Nuke Building B1"},
        {"area13a", "Commander Room"},
        {"area14a", "Cave"},
        {"area15a", "Underground Passage"},
        {"area16a", "Medical Room"},
        {"area17a", "Communication Tower A"},
        {"area17b", "Communication Tower A Roof"},
        {"area17c", "Communication Tower A Roof"},
        {"area17d", "Communication Tower A Wall"},
        {"area17e", "Communication Tower Connecting Bridge"},
        {"area18a", "Communication Tower B"},
        {"area19a", "Communication Tower B Roof"},
        {"vr_a", "VR Missions"},
        {"vr_b", "VR Missions"},
    };
    for (const auto& a : kAreas)
        if (stage == a.stage) return a.area;
    return "";
}

namespace {
std::mutex s_mutex;
std::string s_current;
}  // namespace

void setCurrent(const std::string& stage) {
    std::lock_guard lock(s_mutex);
    if (s_current != stage) s_current = stage;
}

std::string current() {
    std::lock_guard lock(s_mutex);
    return s_current;
}

}  // namespace rt::stagearea
