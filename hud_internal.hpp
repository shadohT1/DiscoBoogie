#pragma once
#include "imgui/imgui.h"
#include <array>
#include <filesystem>
#include <string>

namespace hud
{
    // Stored as indices in FieldHUD.ini. Append new parts to preserve old layouts.
    enum Part { Health, Energy, Weapons, Items, Friendly, Clock, Enemy, Map, Chat, Crosshair, Sensor, Count };
    struct Style
    {
        // Fraction of available travel, like HudCtrl::fracPos. Negative uses
        // the original script group's position, until first moved.
        float x = -1, y = -1, scale = 1;
        ImU32 accent, panel, text;
        bool operator==(const Style&) const = default;
    };
    struct Weapon { std::string icon; int ammo; bool active; };
    struct Frame
    {
        int health = 82, energy = 46, items[3] = { 1, 2, 3 };
        bool ctf = true;
        int scores[2] = { 2, 1 };
        std::string status[2] = { "H", "DDROP 18.0" }, clock = "07:42";
        std::array<Weapon, 5> weapons{};
        int rows = 0;
        ImVec2 anchors[3]{};
    };
    using Layout = std::array<Style, Count>;
    struct Rect { ImVec2 pos, size; };
    extern const Layout defaults;
    extern Layout layout;
    extern Frame live;
    extern bool playing;
    extern const char* problem;
    const std::filesystem::path& Folder();
    Rect Bounds(Part part);
    Rect NativeBounds(Part part);
    void AttachNative();
    void ReleaseNative();
    void PaintNative(bool editing, int previewSignal);
    void EndNativeFrame();
    const char* NativeStatus();
    const char* NativeWarning(Part part);
    bool ReticleAvailable();
    void PaintReticle(Rect box);
    inline constexpr float sensorWidth = 38, sensorHeight = 32;
    void PaintSensor(Rect box, int signal);
    void PaintMap(Rect box, ImTextureID image, float sourceWidth, bool square);
    void Paint(bool editing, const Frame& frame);
    ImFont* LabelFace(float height);
    bool Prepare();
    bool EnsureTexture();
}
