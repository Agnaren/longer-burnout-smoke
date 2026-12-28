// The settings file: a few lines the player can change, also while the game runs.
#pragma once
#include "smoke.hpp"
#include <cstdio>
#include <cstdlib>

namespace smoke {
struct Settings {
    bool on = true;
    float longer = 3.0f;
    float thicker = 1.5f;
    // Less than the smoke: there is dust behind every car on dirt, all the time, not just during a burnout.
    bool dustOn = true;
    float dustLonger = 2.5f;
    float dustThicker = 1.25f;
    bool dustThere = false; // the file has lines for the dust; one from version 1.0 doesn't

    // Thicker is mostly more puffs, and partly bigger ones: they overlap more, without turning into a wall.
    static Factors factors(bool on, float longer, float thicker) noexcept {
        if (!on) return {};
        return {longer, thicker, 1.0f + (thicker - 1.0f) * 0.5f};
    }
    Factors factors() const noexcept { return factors(on, longer, thicker); }
    Factors dust() const noexcept { return factors(dustOn, dustLonger, dustThicker); }
};

constexpr const char* kSmokeText =
    "; Longer burnout smoke by Agnaren\r\n"
    "; You can change this while the game runs: save the file and the smoke follows in a few seconds.\r\n"
    "\r\n"
    "[Smoke]\r\n"
    "; 1 = on, 0 = the game's own smoke\r\n"
    "On=1\r\n"
    "\r\n"
    "; How many times longer the smoke stays. 1 is like the game, 10 is the most.\r\n"
    "Longer=3\r\n"
    "\r\n"
    "; How many times thicker it is. 1 is like the game, 4 is the most.\r\n"
    "; Lower this first if the game gets slow in the smoke.\r\n"
    "Thicker=1.5\r\n";

constexpr const char* kDustText =
    "\r\n"
    "[Dust]\r\n"
    "; The dust behind the wheels on sand, dirt, gravel and dry grass.\r\n"
    "; 1 = on, 0 = the game's own dust\r\n"
    "DustOn=1\r\n"
    "\r\n"
    "; How many times longer the dust stays. 1 is like the game, 10 is the most.\r\n"
    "DustLonger=2.5\r\n"
    "\r\n"
    "; How many times thicker it is. 1 is like the game, 4 is the most.\r\n"
    "; Lower this first if the game gets slow in the dust.\r\n"
    "DustThicker=1.25\r\n";

inline std::string settingsText() { return std::string(kSmokeText) + kDustText; }

// Reads "Name=number" lines. What is missing or can't be read keeps its standard value.
inline Settings parse(const std::string& text) {
    Settings s;
    for (size_t from = 0; from < text.size();) {
        size_t end = text.find('\n', from);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(from, end - from);
        from = end + 1;
        std::string clean;
        for (char c : line) {
            if (c == ';' || c == '#') break;
            if (c == ' ' || c == '\t' || c == '\r') continue;
            clean += c == ',' ? '.' : static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c); // 1,5 is 1.5
        }
        const size_t is = clean.find('=');
        if (is == std::string::npos || is + 1 >= clean.size()) continue;
        const std::string name = clean.substr(0, is);
        char* rest = nullptr;
        const float value = std::strtof(clean.c_str() + is + 1, &rest);
        if (!rest || *rest != 0 || !std::isfinite(value)) continue;
        if (name == "on") s.on = value != 0;
        else if (name == "longer") s.longer = std::clamp(value, 1.0f, 10.0f);
        else if (name == "thicker") s.thicker = std::clamp(value, 1.0f, 4.0f);
        else if (name == "duston") s.dustOn = value != 0, s.dustThere = true;
        else if (name == "dustlonger") s.dustLonger = std::clamp(value, 1.0f, 10.0f), s.dustThere = true;
        else if (name == "dustthicker") s.dustThicker = std::clamp(value, 1.0f, 4.0f), s.dustThere = true;
    }
    return s;
}
} // namespace smoke
