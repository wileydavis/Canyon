// CANYON - the surface: every physical control, in the order the hands meet
// them. One list, read by the plain-MIDI map (Main.cpp) and by the host that
// speaks to Canyon's own Grid profiles (GridHost.h), so the two can never
// disagree about which knob is which.
#pragma once
#include <string>
#include <vector>

#include "../engine/Engine.h"

namespace canyon {

enum Kind { K_ABS, K_TURN, K_PUSH, K_BUTTON };
struct Control {
    std::string name;     // as said aloud: "GROUND WHEN", "ENERGY", "STRIKE"
    Kind kind;
    int id;               // parameter id, or button id
    int module;           // 0..5: EF44 left, middle, right; EN16 left; PBF4; EN16 right
    int element;          // index within the module, as the Grid numbers them
    bool note;            // sent as a note (a press) or a controller (everything else)
    int channel = -1, number = -1, lsb = -1;   // what it turned out to send (plain MIDI only)
};

constexpr int kModules = 6;
inline const char* moduleName(int m) {
    static const char* n[kModules] = {"left EF44", "middle EF44", "right EF44", "left EN16", "PBF4", "right EN16"};
    return m >= 0 && m < kModules ? n[m] : "?";
}

inline std::vector<Control> makeSurface() {
    std::vector<Control> c;
    auto add = [&](const std::string& n, Kind k, int id, int mod, int el) { c.push_back({n, k, id, mod, el, k == K_PUSH || k == K_BUTTON}); };
    // three EF44 across the top: four knobs over four faders
    for (int side = 0; side < 2; ++side) {
        const int mod = side ? 2 : 0;
        for (int i = 0; i < 4; ++i) {
            const int v = side * 4 + i;
            add(std::string(voiceDef(v).name) + " WHEN", K_TURN, voiceParamId(v, VP_WHEN), mod, i);
            add(std::string(voiceDef(v).name) + " WHEN press", K_PUSH, voiceParamId(v, VP_WHEN), mod, i);
            add(std::string(voiceDef(v).name) + " TAPE", K_ABS, voiceParamId(v, VP_TAPE), mod, 4 + i);
        }
    }
    static const int knob[4] = {GP_PULSE, GP_ROOT, GP_SHADE, GP_CYCLE}, longF[4] = {GP_ENERGY, GP_WEIGHT, GP_LIGHT, GP_TENSION};
    static const int pot[4] = {GP_FEEL, GP_GEAR, GP_DRIFT, GP_TRAIL}, shortF[4] = {GP_TOUCH, GP_HEAT, GP_SPACE, GP_MEMORY};
    static const char* btn[4] = {"STRIKE", "CHOKE", "FALL", "RISE"};
    for (int i = 0; i < 4; ++i) {
        add(Engine::paramName(globalParamId(knob[i])), K_TURN, globalParamId(knob[i]), 1, i);
        add(std::string(Engine::paramName(globalParamId(knob[i]))) + " press", K_PUSH, globalParamId(knob[i]), 1, i);
        add(Engine::paramName(globalParamId(longF[i])), K_ABS, globalParamId(longF[i]), 1, 4 + i);
    }
    // the bottom row: EN16, PBF4, EN16
    static const int row[4] = {VP_TIME, VP_RETURN, VP_RING, VP_PRESENCE};
    for (int side = 0; side < 2; ++side)
        for (int r = 0; r < 4; ++r)
            for (int i = 0; i < 4; ++i) {
                const int v = side * 4 + i, id = voiceParamId(v, row[r]);
                add(Engine::paramName(id), K_TURN, id, side ? 5 : 3, r * 4 + i);
                add(std::string(Engine::paramName(id)) + " press", K_PUSH, id, side ? 5 : 3, r * 4 + i);
            }
    for (int i = 0; i < 4; ++i) {
        add(Engine::paramName(globalParamId(pot[i])), K_ABS, globalParamId(pot[i]), 4, i);
        add(Engine::paramName(globalParamId(shortF[i])), K_ABS, globalParamId(shortF[i]), 4, 4 + i);
        add(btn[i], K_BUTTON, i, 4, 8 + i);
    }
    return c;
}

} // namespace canyon
