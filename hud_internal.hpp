#pragma once
#include "imgui/imgui.h"
#include "hud_match.hpp"
#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace hud
{
    // Stored as indices in FieldHUD.ini. Append new parts to preserve old layouts.
    // From HoldOurs on, each game mode has its own panels and so its own layout.
    enum Part { Health, Energy, Weapons, Items, Friendly, Clock, Enemy, Map, Chat, Crosshair, Sensor,
        HoldOurs, HoldTheirs, HoldBoard, RazeOurs, RazeTheirs, RazeBoard, FindOurs, FindTheirs, FindBoard,
        DuelSelf, DuelLeader, SquadOurs, SquadTheirs, TeamsBoard, RabbitBoard, TrainingBoard, Count };
    static_assert(Count <= 32); // locks and groups are 32-bit masks

    // Drawn by the game and redirected, instead of drawn from a Frame.
    constexpr bool Native(Part p) { return p >= Map && p <= Sensor; }

    enum class Role { Shared, Left, Right, Board };
    constexpr Role RoleOf(Part p)
    {
        switch (p)
        {
        case Friendly: case HoldOurs: case RazeOurs: case FindOurs: case DuelSelf: case SquadOurs: return Role::Left;
        case Enemy: case HoldTheirs: case RazeTheirs: case FindTheirs: case DuelLeader: case SquadTheirs: return Role::Right;
        case HoldBoard: case RazeBoard: case FindBoard: case TeamsBoard: case RabbitBoard: case TrainingBoard: return Role::Board;
        default: return Role::Shared;
        }
    }

    // The panel that plays a role in a mode, or Count if the mode has none.
    constexpr Part PartOf(match::Mode mode, Role role)
    {
        constexpr Part none[] = {Count,Count,Count};
        constexpr Part table[][3] = {
            {Count,Count,Count}, {Friendly,Enemy,Count}, {Friendly,Enemy,Count}, {HoldOurs,HoldTheirs,HoldBoard},
            {RazeOurs,RazeTheirs,RazeBoard}, {FindOurs,FindTheirs,FindBoard}, {DuelSelf,DuelLeader,Count},
            {SquadOurs,SquadTheirs,Count}, {Count,Count,TeamsBoard}, {Count,Count,RabbitBoard},
            {Friendly,Enemy,Count}, {Count,Count,TrainingBoard} };
        static_assert(std::size(table) == match::ModeCount);
        return (role == Role::Shared ? none : table[mode])[role == Role::Shared ? 0 : int(role)-1];
    }
    constexpr bool Appears(Part p, match::Mode mode)
    {
        return RoleOf(p) == Role::Shared || PartOf(mode,RoleOf(p)) == p;
    }

    struct Style
    {
        // Fraction of available travel, like HudCtrl::fracPos. Negative uses
        // the original script group's position, until first moved.
        float x = -1, y = -1, scale = 1;
        ImU32 accent, panel, text;
        bool operator==(const Style&) const = default;
    };
    struct Weapon { std::string icon; int ammo; bool active; };
    struct Cell
    {
        // Zero is this player's team and higher numbers are the others.
        enum { Open = -1, Unsure = -2, Loose = -3 };
        std::string name, value;
        int tone = Open;
        std::string note{};
        int column = -1;
        bool out = false, moving = false, own = false, dim = false, loose = false;
    };
    struct Board { std::string title, note, hint; std::vector<Cell> cells; bool table = false; };
    struct Frame
    {
        int health = 82, energy = 46, items[3] = { 1, 2, 3 };
        match::Mode mode = match::CTF;
        // A negative score is unknown. A dim one was true when last received.
        int scores[2] = { 2, 1 };
        bool dim[2] = {};
        std::string status[2] = { "H", "DDROP 18.0" }, clock = "07:42";
        Board board;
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
    ImVec2 PanelSize(Part part);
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

    // hud_mode.cpp
    const char* __cdecl MatchCommand(void*, int, int argc, const char** args);
    void Follow(Frame& frame, bool retail);
    void Compose(Frame& frame, const match::Tracker& tracker, int self, double now);
    void Sample(Frame& frame, match::Mode mode, bool busy, bool waiting, double time);
}
