#define NOMINMAX
#include "hud.hpp"
#include "hud_internal.hpp"
#include "model.hpp"
#include <Windows.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <deque>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <vector>

namespace hud
{
    constexpr ImU32 panel = IM_COL32(7, 19, 29, 244), ink = IM_COL32(244, 250, 255, 255);
    const Layout defaults = [] {
        Layout l{};
        ImU32 accents[] = { IM_COL32(122,245,189,255), IM_COL32(98,218,250,255),
            IM_COL32(255,207,105,255), IM_COL32(100,139,158,255), IM_COL32(98,218,250,255),
            IM_COL32(174,193,202,255), IM_COL32(255,135,108,255) };
        for (int i = 0; i < Map; ++i)
            l[i] = { -1, -1, 1, accents[i], panel, ink };
        for (int i = Sensor+1; i < Count; ++i)
            l[i] = l[RoleOf(Part(i)) == Role::Right ? Enemy : Friendly];
        l[Chat] = {-1,-1,1,IM_COL32_WHITE,IM_COL32(7,19,29,0),IM_COL32(98,218,250,0)};
        l[Map] = {-1,-1,1,IM_COL32_WHITE,panel,IM_COL32(98,218,250,130)};
        l[Crosshair] = {-1,-1,1,IM_COL32(255,0,0,255),0,IM_COL32(255,255,0,255)};
        l[Sensor] = {-1,-1,1,IM_COL32(98,218,250,255),panel,IM_COL32(134,156,172,150)};
        return l;
    }();
    Layout layout = defaults;
    static const char* names[] = { "Health", "Energy", "Weapons", "Items",
        "Friendly flag & score", "Clock", "Enemy flag & score", "Minimap", "Chat", "Crosshair", "Sensor Ping",
        "Friendly towers & score", "Enemy towers & score", "Tower control",
        "Friendly targets & score", "Enemy targets & score", "Target status",
        "Friendly flags & score", "Enemy flags & score", "Flag status",
        "Your kills & rank", "Leader", "Friendly team score", "Enemy team score",
        "Team standings", "Rabbit flag", "Training objectives" };
    static_assert(std::size(names) == Count);
    static const ImVec2 sizes[] = { {224,33}, {224,33}, {156,188}, {156,36},
        {134,58}, {112,48}, {134,58} };
    static constexpr ImVec2 boardSize{268,99};
    Frame live;
    bool playing = false;
    const char* problem = nullptr;
    static bool editing = false;
    static Part selected = Health;
    static int grabbed = -1;
    static bool resizing = false;
    static ImVec2 mouseStart;
    static bool snapping = true;
    // Stored in row-major order in FieldHUD.ini. Keep editor preferences
    // separate from Style so a snap change never redirects a native control.
    static constexpr int bottomLeft = 6, noSnap = 9;
    static const char* const pointNames[] = {
        "Top left", "Top center", "Top right",
        "Middle left", "Center", "Middle right",
        "Bottom left", "Bottom center", "Bottom right", "Off"
    };
    static std::array<int,Count> points = [] {
        std::array<int,Count> initial;
        initial.fill(bottomLeft);
        return initial;
    }();
    static unsigned locks = 0;
    static bool showGrid = false;
    static int gridStep = 32;
    static int GridCenter(float extent) { return int(extent)/2; }
    static constexpr unsigned Bit(Part p) { return 1u << p; }
    static unsigned group = Bit(Health);
    static int scenario = 0, weapon = 0;
    // The mode shown in the editor. Zero follows the match, or shows CTF.
    static int previewMode = 0;
    static match::Mode EditMode()
    {
        return previewMode ? match::Mode(previewMode) :
            playing && live.mode != match::Unknown ? live.mode : match::CTF;
    }
    static unsigned Visible()
    {
        unsigned mask = 0;
        for (int i = 0; i < Count; ++i)
            if (Appears(Part(i),EditMode())) mask |= Bit(Part(i));
        return mask;
    }

    // Layouts of the other modes stay out of reach until they are shown. Move
    // the selection to the panel with the same role when the mode changes.
    static void KeepVisible()
    {
        const auto mask = Visible();
        if (!(mask & Bit(selected)))
        {
            const Part twin = PartOf(EditMode(),RoleOf(selected));
            const Part board = PartOf(EditMode(),Role::Board);
            selected = twin != Count ? twin : board != Count ? board : Clock;
        }
        group = (group & mask) | Bit(selected);
        if (grabbed >= 0 && !(mask & Bit(Part(grabbed)))) grabbed = -1;
    }
    static float oldScale;
    static const char* message = nullptr;

    struct Snapshot
    {
        Layout styles;
        std::array<int,Count> anchors;
        unsigned locked;
        bool operator==(const Snapshot&) const = default;
    };

    static Snapshot Current() { return {layout,points,locks}; }

    static void Restore(const Snapshot& state)
    {
        layout = state.styles;
        points = state.anchors;
        locks = state.locked;
        message = nullptr;
    }

    struct Profile { std::string name; Snapshot saved; };
    static std::vector<Profile> profiles{{"Main",Current()}};
    static size_t profile = 0, startup = 0;
    static std::deque<Snapshot> undo, redo;
    static Snapshot beforeEdit{};
    static bool coalescing = false;

    static void ResetHistory()
    {
        beforeEdit = Current();
        coalescing = false;
        undo.clear();
        redo.clear();
    }

    static void HistoryStep(bool forward)
    {
        auto& from = forward ? redo : undo;
        if (from.empty()) return;
        (forward ? undo : redo).push_back(Current());
        Restore(from.back());
        from.pop_back();
        beforeEdit = Current();
        coalescing = false;
    }

    // Record one edit per gesture, including a drag lasting many frames.
    static void FinishEdit(bool held)
    {
        if (beforeEdit != Current())
        {
            if (!coalescing)
            {
                if (undo.size() == 64) undo.pop_front();
                undo.push_back(beforeEdit);
                redo.clear();
            }
            message = nullptr;
            coalescing = held;
        }
        if (!held) coalescing = false;
    }

    const std::filesystem::path& Folder()
    {
        static const auto dir = model::GetReplacementsFolder().parent_path() / "config" / "Modules" / "FieldHUD";
        return dir;
    }

    static auto Settings() { return Folder().parent_path().parent_path() / "FieldHUD.ini"; }

    static bool NewName(const std::string& name)
    {
        if (name.empty() || name.size() > 24 || name.front() == ' ' || name.back() == ' ' ||
            name.find_first_of("#\r\n\t") != std::string::npos) return false;
        for (const auto& p : profiles)
            if (!_stricmp(name.c_str(),p.name.c_str())) return false;
        return true;
    }

    static void Read()
    {
        std::ifstream file(Settings());
        std::string line;
        bool legacy = true;
        std::vector<unsigned> stored(1);
        // Active rows stay readable by older plugins. Extra profiles are
        // comments to those readers, so only the active layout is applied.
        Profile* target = &profiles.front();
        while (std::getline(file,line))
        {
            if (line.starts_with("# FieldHUD 2 ")) legacy = false;
            if (line.starts_with("# Active "))
            {
                if (NewName(line.substr(9))) profiles.front().name = line.substr(9);
                continue;
            }
            if (line.starts_with("# Profile "))
            {
                target = nullptr;
                if (NewName(line.substr(10)))
                {
                    profiles.push_back({line.substr(10),Current()});
                    target = &profiles.back();
                    stored.push_back(0);
                }
                continue;
            }
            if (!target) continue;
            if (target != &profiles.front())
            {
                if (!line.starts_with("#| ")) continue;
                line.erase(0,3);
            }
            size_t index;
            Style s{};
            std::istringstream in(line);
            if (in >> index >> s.x >> s.y >> s.scale >> std::hex >> s.accent >> s.panel >> s.text &&
                index < Count && s.scale >= .5f && s.scale <= 3 &&
                ((s.x == -1 && s.y == -1) || (s.x >= 0 && s.x <= 1 && s.y >= 0 && s.y <= 1)))
            {
                if (legacy && (index == Map || index == Sensor))
                {
                    if (index == Sensor && s.accent == IM_COL32(0,255,12,255)) s.accent = defaults[Sensor].accent;
                    if (s.panel == defaults[Chat].panel) s.panel = defaults[index].panel;
                    if (s.text == defaults[Chat].text) s.text = defaults[index].text;
                }
                auto& state = target->saved;
                stored[target-profiles.data()] |= Bit(Part(index));
                state.styles[index] = s;
                int point, locked;
                state.anchors[index] = (in >> std::dec >> point) && point >= 0 && point <= noSnap ? point : bottomLeft;
                if (in >> locked && locked == 1) state.locked |= Bit(Part(index));
            }
        }
        // A layout from before the other modes had panels. Start their team
        // wings where this player already put the CTF ones.
        for (size_t i = 0; i < profiles.size(); ++i)
            for (int p = Sensor+1; p < Count; ++p)
            {
                const auto role = RoleOf(Part(p));
                if ((stored[i] & Bit(Part(p))) || role == Role::Board) continue;
                const Part from = role == Role::Left ? Friendly : Enemy;
                auto& state = profiles[i].saved;
                state.styles[p] = state.styles[from];
                state.anchors[p] = state.anchors[from];
                if (state.locked & Bit(from)) state.locked |= Bit(Part(p));
            }
        Restore(profiles.front().saved);
    }

    static void SwitchProfile(size_t index)
    {
        profile = index;
        Restore(profiles[profile].saved);
        ResetHistory();
    }

    static bool Save(const std::string& copyName = {})
    {
        if (!copyName.empty() && !NewName(copyName)) return false;
        const auto path = Settings();
        auto temp = path;
        temp += ".tmp";
        std::ofstream out(temp);
        out << "# FieldHUD 2 | element x y scale accent panel text snapPoint locked\n"
            << std::setprecision(9);
        auto write = [&](const Profile& p,bool current) {
            out << (current ? "# Active " : "# Profile ") << p.name << '\n';
            for (int i = 0; i < Count; ++i)
            {
                const auto& s = p.saved.styles[i];
                out << (current ? "" : "#| ") << std::dec << i << ' ' << s.x << ' ' << s.y << ' ' << s.scale
                    << ' ' << std::hex << s.accent << ' ' << s.panel << ' ' << s.text
                    << ' ' << std::dec << p.saved.anchors[i] << ' ' << bool(p.saved.locked & Bit(Part(i))) << '\n';
            }
        };
        Profile next{copyName.empty() ? profiles[profile].name : copyName, Current()};
        write(next,true);
        for (size_t i = 0; i < profiles.size(); ++i)
            if (i != profile || !copyName.empty()) write(profiles[i],false);
        out.close();
        if (!out || !MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            message = "Save failed";
            return false;
        }
        if (copyName.empty())
            profiles[profile] = next;
        else
        {
            profiles.push_back(next);
            SwitchProfile(profiles.size()-1);
        }
        startup = profile;
        message = "Saved";
        return true;
    }

    static bool retail = false;

    // Same cdecl command ABI as HudKit. The script supplies a complete
    // snapshot each tick and explicitly ends it on playGui sleep.
    static const char* __cdecl Present(void*, int, int argc, const char** args)
    {
        playing = false;
        if (argc != 7 || problem)
            return "False";
        Frame next;
        std::istringstream info(args[1]), rack(args[3]), pos(args[6]);
        if (!(info >> next.health >> next.energy >> next.items[0] >> next.items[1] >> next.items[2]))
            return "False";
        next.mode = info >> next.scores[0] >> next.scores[1] ? match::CTF : match::Unknown;
        next.clock.assign(args[2], strnlen(args[2], 7));
        for (auto& row : next.weapons)
        {
            int active;
            if (!(rack >> row.icon >> row.ammo >> active))
                break;
            row.active = active != 0;
            next.rows++;
        }
        for (int i = 0; i < 2; ++i)
            next.status[i].assign(args[4+i], strnlen(args[4+i], 40));
        for (auto& a : next.anchors)
            if (!(pos >> a.x >> a.y))
                return "False";
        Follow(next,retail);
        live = std::move(next);
        playing = true;
        return "True";
    }

    static const char* __cdecl Status(void*, int, int, const char**)
    {
        return NativeStatus();
    }

    static void Register()
    {
        // Retail 1.40 CMDConsole::addCommand, as used by HudKit. Never touch
        // the console in another executable (including offline model viewers).
        constexpr unsigned char signature[] = { 0x8b,0x44,0x24,0x10,0x8b,0x4c,0x24,0x0c,
            0x8b,0x54,0x24,0x08,0x56,0x8b,0x35,0xa8,0x28,0x6e,0x00 };
        static bool registered = false;
        if (registered)
            return;
        const auto base = GetModuleHandleW(nullptr);
        auto address = reinterpret_cast<void*>(0x00403600);
        MEMORY_BASIC_INFORMATION m{};
        if (base != reinterpret_cast<HMODULE>(0x400000) ||
            !VirtualQuery(address, &m, sizeof(m)) || m.AllocationBase != base ||
            memcmp(address, signature, sizeof(signature)) != 0)
            return;
        auto console = *reinterpret_cast<void**>(0x006e284c);
        if (!console || !*reinterpret_cast<void**>(0x006e28a8))
            return;
        using Add = void(__thiscall*)(void*, int, const char*, decltype(&Present), int);
        AttachNative();
        reinterpret_cast<Add>(address)(console, 0, "FieldHUD::NativeStatus", Status, 0);
        reinterpret_cast<Add>(address)(console, 0, "FieldHUD::Match", MatchCommand, 0);
        reinterpret_cast<Add>(address)(console, 0, "FieldHUD::Present", Present, 0);
        registered = retail = true;
    }

    bool BeginFrame(bool menu)
    {
        editing = false;
        if (!menu)
        {
            grabbed = -1;
            coalescing = false;
            scenario = weapon = previewMode = 0;
        }
        static const bool ready = Prepare();
        if (ready)
        {
            static const bool read = (Read(), true);
            // Don't ask the script to hide its fallback until the game
            // context has successfully accepted the artwork.
            if (EnsureTexture())
                Register();
            else
                playing = false;
        }
        if (!playing)
            EndNativeFrame();
        return playing;
    }

    ImVec2 PanelSize(Part p)
    {
        if (p < Map) return sizes[p];
        if (p == RabbitBoard) return {200,23};
        return RoleOf(p) == Role::Board ? boardSize : sizes[Friendly];
    }
    static ImVec2 Size(Part p) { return Native(p) ? NativeBounds(p).size : PanelSize(p); }

    static float MaxScale(Part p)
    {
        const auto screen = ImGui::GetIO().DisplaySize;
        const auto d = Size(p);
        return std::max(.5f, std::min({ 3.f, screen.x / d.x, screen.y / d.y }));
    }

    // The two team wings that share a board's mode.
    static std::array<Part,2> Wings(Part board)
    {
        for (int m = 0; m < match::ModeCount; ++m)
            if (PartOf(match::Mode(m),Role::Board) == board)
                return {PartOf(match::Mode(m),Role::Left),PartOf(match::Mode(m),Role::Right)};
        return {Count,Count};
    }

    Rect Bounds(Part p)
    {
        const auto screen = ImGui::GetIO().DisplaySize;
        const auto& s = layout[p];
        const float scale = std::min(s.scale, MaxScale(p));
        const auto d = Size(p);
        ImVec2 dim{ roundf(d.x * scale), roundf(d.y * scale) };
        float dx = std::max(0.f, screen.x - dim.x), dy = std::max(0.f, screen.y - dim.y);
        ImVec2 pos{ dx*s.x, dy*s.y };
        if (s.x < 0)
        {
            const auto a = playing ? live.anchors[0] : ImVec2{ (screen.x-224)*.018f,(screen.y-66)*.965f };
            const auto b = playing ? live.anchors[1] : ImVec2{ (screen.x-156)*.982f,(screen.y-230)*.96f };
            const auto c = playing ? live.anchors[2] : ImVec2{ (screen.x-400)*.5f,(screen.y-60)*.03f };
            switch (p)
            {
            case Health: pos = { a.x, a.y+33-dim.y }; break;
            case Energy: pos = { a.x, a.y+33 }; break;
            case Weapons: pos = { b.x+156-dim.x,b.y+188-dim.y }; break;
            case Items: pos = { b.x+156-dim.x,b.y+194 }; break;
            case Friendly: pos = { c.x+151-dim.x,c.y }; break;
            case Clock: pos = { c.x+200-dim.x/2,c.y }; break;
            case Enemy: pos = { c.x+249,c.y }; break;
            case Map: case Chat: case Sensor: pos = NativeBounds(p).pos; break;
            case Crosshair: pos = { floorf(screen.x/2)-floorf(dim.x/2),floorf(screen.y/2)-floorf(dim.y/2) }; break;
            default:
                if (RoleOf(p) == Role::Left) pos = { c.x+151-dim.x,c.y };
                else if (RoleOf(p) == Role::Right) pos = { c.x+249,c.y };
                else
                {
                    // Centered under the clock, clear of the wings, or above
                    // it for a match bar at the bottom of the screen.
                    const auto [at,size] = Bounds(Clock);
                    pos.x = at.x+(size.x-dim.x)/2;
                    float low = at.y+size.y, high = at.y;
                    for (Part w : Wings(p))
                    {
                        if (w == Count) continue;
                        const auto wing = Bounds(w);
                        if (wing.pos.y >= at.y+size.y || wing.pos.y+wing.size.y <= at.y ||
                            wing.pos.x >= pos.x+dim.x || wing.pos.x+wing.size.x <= pos.x) continue;
                        low = std::max(low,wing.pos.y+wing.size.y);
                        high = std::min(high,wing.pos.y);
                    }
                    pos.y = low+4 > dy ? high-4-dim.y : low+4;
                }
                break;
            }
        }
        pos = { roundf(std::clamp(pos.x,0.f,dx)), roundf(std::clamp(pos.y,0.f,dy)) };

        // Positions shrink with the screen but panels don't, so ones that join up at full size slide over each other in a
        // small window. Push them back to the lip, in pixels, that their artwork shares.
        // ponytail: also undoes a deeper overlap made on purpose; save the screen size with the layout if anyone wants that
        static const struct { Part part, beside; bool across; float lip; } joints[] = {
            {Health,Energy,false,1}, {Weapons,Items,false,4}, {Friendly,Clock,true,7}
        };
        const bool wing = RoleOf(p) == Role::Left || RoleOf(p) == Role::Right;
        if (RoleOf(p) == Role::Board && s.x >= 0)
        {
            const auto wings = Wings(p);
            for (Part beside : {Clock,wings[0],wings[1]})
            {
                if (beside == Count) continue;
                const auto [at,size] = Bounds(beside);
                if (pos.x >= at.x+size.x || pos.x+dim.x <= at.x || pos.y >= at.y+size.y || pos.y+dim.y <= at.y) continue;
                pos.y = std::clamp(pos.y+dim.y/2 < at.y+size.y/2 ? at.y-dim.y : at.y+size.y,0.f,dy);
            }
        }
        for (const auto& joint : joints)
        {
            if (joint.part != (wing ? Friendly : p) || s.x < 0) continue; // the original positions are in pixels already
            const auto [at,size] = Bounds(joint.beside);
            const float lip = roundf(joint.lip*scale);
            const float overX = std::min(pos.x+dim.x,at.x+size.x)-std::max(pos.x,at.x);
            const float overY = std::min(pos.y+dim.y,at.y+size.y)-std::max(pos.y,at.y);
            if (overX <= 0 || overY <= 0 || (joint.across ? overX : overY) <= lip) continue;
            if (joint.across)
                pos.x = std::clamp(pos.x+dim.x/2 < at.x+size.x/2 ? at.x-dim.x+lip : at.x+size.x-lip,0.f,dx);
            else
                pos.y = std::clamp(pos.y+dim.y/2 < at.y+size.y/2 ? at.y-dim.y+lip : at.y+size.y-lip,0.f,dy);
        }
        return { pos, dim };
    }

    static void Move(Part p, ImVec2 pos)
    {
        auto screen = ImGui::GetIO().DisplaySize;
        auto dim = Bounds(p).size;
        layout[p].x = std::clamp(pos.x/std::max(1.f,screen.x-dim.x),0.f,1.f);
        layout[p].y = std::clamp(pos.y/std::max(1.f,screen.y-dim.y),0.f,1.f);
    }

    static void Color(const char* label, ImU32& value)
    {
        auto c = ImGui::ColorConvertU32ToFloat4(value);
        if (ImGui::ColorEdit4(label, &c.x, ImGuiColorEditFlags_NoInputs |
            ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf))
            value = ImGui::ColorConvertFloat4ToU32(c);
    }

    // Keep a fixed snapshot for the entire drag. A group stops at the
    // first screen edge it reaches, without squeezing the other members.
    struct Selection
    {
        std::array<Rect,Count> boxes{};
        Rect area{};
        unsigned mask = 0, hidden = 0;
        int point = bottomLeft;

        void Capture()
        {
            const unsigned visible = Visible();
            mask = group & visible & ~locks;
            hidden = ~visible;
            if (!mask) mask = Bit(selected);
            point = points[selected];
            ImVec2 lo = ImGui::GetIO().DisplaySize, hi{};
            for (int i = 0; i < Count; ++i)
            {
                boxes[i] = Bounds(Part(i));
                if (!(mask & Bit(Part(i)))) continue;
                auto [pos,size] = boxes[i];
                lo.x = std::min(lo.x,pos.x);
                lo.y = std::min(lo.y,pos.y);
                hi.x = std::max(hi.x,pos.x+size.x);
                hi.y = std::max(hi.y,pos.y+size.y);
            }
            area = {lo,{hi.x-lo.x,hi.y-lo.y}};
        }

        // Apply the primary element's point to the whole selection. Round
        // half spans down to the same pixel as the grid on odd dimensions.
        float Align(bool horizontal, float delta, float& guide) const
        {
            auto axis = [horizontal](ImVec2 v) { return horizontal ? v.x : v.y; };
            const float span = axis(area.size);
            const float extent = axis(ImGui::GetIO().DisplaySize);
            const int side = horizontal ? point % 3 : point / 3;
            const float lo = point == noSnap ? 0.f : floorf(span*side*.5f);
            const float hi = lo + std::max(0.f,extent-span);
            const float start = axis(area.pos)+lo;
            const float pos = std::clamp(roundf(start+delta),lo,hi);
            guide = -1;
            if (!snapping || point == noSnap) return pos-start;

            const float center = float(GridCenter(extent));
            if (showGrid)
            {
                // A centered grid rarely ends exactly at the screen border.
                // Compare the closest legal line with flush placement on
                // either side, independently for each axis.
                const float first = ceilf((lo-center)/gridStep);
                const float last = floorf((hi-center)/gridStep);
                if (first > last) return pos-start;
                const float nearest = roundf((pos-center)/gridStep);
                guide = center + std::clamp(nearest,first,last)*gridStep;
                const bool nearStart = pos-lo <= hi-pos;
                const float edge = nearStart ? lo : hi;
                if (fabsf(edge-pos) < fabsf(guide-pos))
                {
                    guide = nearStart ? 0.f : extent;
                    return edge-start;
                }
                return guide-start;
            }

            float best = 7;
            auto consider = [&](float target) {
                const float distance = fabsf(target-pos);
                if (target >= lo && target <= hi && distance < best)
                {
                    best = distance;
                    guide = target;
                }
            };
            consider(0);
            consider(extent);
            consider(center);
            for (int i = 0; i < Count; ++i)
            {
                if ((mask | hidden) & Bit(Part(i))) continue;
                const float a = axis(boxes[i].pos);
                consider(a);
                consider(a+axis(boxes[i].size));
            }
            return (guide >= 0 ? guide : pos)-start;
        }

        void Translate(float x, float y) const
        {
            if (!x && !y) return;
            for (int i = 0; i < Count; ++i)
                if ((mask & ~locks) & Bit(Part(i)))
                    Move(Part(i),{boxes[i].pos.x+x,boxes[i].pos.y+y});
        }

        void Nudge(int dx, int dy) const
        {
            const auto screen = ImGui::GetIO().DisplaySize;
            Translate(std::clamp(float(dx),-area.pos.x,std::max(0.f,screen.x-area.size.x)-area.pos.x),
                std::clamp(float(dy),-area.pos.y,std::max(0.f,screen.y-area.size.y)-area.pos.y));
        }

        // Align to the primary, or keep the two outer panels fixed and
        // space the intervening ones by their actual scaled extents.
        bool Arrange(bool horizontal, int side, bool apply) const
        {
            if ((locks & Bit(selected)) || std::popcount(mask) < (side == 3 ? 3 : 2)) return false;
            auto axis = [horizontal](ImVec2 v) { return horizontal ? v.x : v.y; };
            auto start = [&](Part p) { return axis(boxes[p].pos); };
            auto size = [&](Part p) { return axis(boxes[p].size); };
            auto place = [&](Part p,float at) {
                if (start(p) == roundf(at)) return;
                auto pos = boxes[p].pos;
                (horizontal ? pos.x : pos.y) = roundf(at);
                Move(p,pos);
            };
            std::array<Part,Count> parts;
            int n = 0;
            float total = 0, maxSize = 0;
            for (int i = 0; i < Count; ++i)
            {
                if (!(mask & Bit(Part(i)))) continue;
                parts[n++] = Part(i);
                total += size(Part(i));
                maxSize = std::max(maxSize,size(Part(i)));
            }
            if (side == 3)
            {
                std::stable_sort(parts.begin(),parts.begin()+n,[&](Part a,Part b){return start(a)<start(b);});
                const Part last = parts[n-1];
                const float free = start(last)+size(last)-start(parts[0])-total;
                if (free < 0 || !apply) return free >= 0;
                float pos = start(parts[0]);
                for (int i = 1; i < n-1; ++i)
                {
                    pos += size(parts[i-1]);
                    place(parts[i],pos+free*i/(n-1));
                }
            }
            else if (apply)
            {
                auto offset = [side](float span){return floorf(span*side*.5f);};
                const float lo = offset(maxSize);
                const float hi = lo + std::max(0.f,axis(ImGui::GetIO().DisplaySize)-maxSize);
                const float target = std::clamp(start(selected)+offset(size(selected)),lo,hi);
                for (int i = 0; i < n; ++i)
                    place(parts[i],target-offset(size(parts[i])));
            }
            return true;
        }
    };
    static Selection drag;
    static ImVec2 guides{-1,-1};

    static void Select(Part p, bool toggle)
    {
        if (toggle && (group & Bit(p)) && group != Bit(p))
        {
            group &= ~Bit(p);
            if (selected == p)
                for (int i = 0; i < Count; ++i)
                    if (group & Bit(Part(i))) { selected = Part(i); break; }
            return;
        }
        if (toggle) group |= Bit(p);
        else if (!(group & Bit(p))) group = Bit(p);
        selected = p;
    }

    enum Scenario { Normal, Critical, Flags, Pulse, Detected, Battle, Waiting };
    static const char* const states[] = { "Live", "Low health / empty jets", "Flags / objectives in play",
        "Sensor pulse", "Full sensor alert", "All alerts", "Waiting for match data" };
    static const char* const weapons[] = { "Live weapon", "Disc launcher", "Chaingun", "Grenade launcher",
        "Plasma gun", "Sniper rifle", "Blaster", "ELF gun", "Mortar", "Targeting laser", "Repair gun" };

    // Never overwrite a snapshot from the game, even for a single frame.
    static int Simulate(Frame& f, double time)
    {
        if (scenario == Critical || scenario == Battle)
        {
            f.health = 18;
            f.energy = 0;
        }
        const bool busy = scenario == Flags || scenario == Battle;
        if (previewMode || busy || scenario == Waiting || f.mode == match::Unknown)
            Sample(f,EditMode(),busy,scenario == Waiting,time);
        if (weapon)
        {
            static const Weapon rack[] = { {"disc",15,true},{"chaingun",100,true},{"grenade",8,true},
                {"plasma",20,true},{"sniper",-1,true},{"blaster",-1,true},{"elf",-1,true},
                {"mortar",0,true},{"target",-1,true},{"repair",-1,true} };
            static_assert(std::size(weapons) == std::size(rack)+1);
            f.rows = 0;
            f.weapons[f.rows++] = rack[weapon-1];
            for (int i : {1,0,2,3,4})
            {
                if (i == weapon-1 || f.rows == 5) continue;
                f.weapons[f.rows] = rack[i];
                f.weapons[f.rows++].active = false;
            }
        }
        if (scenario == Detected || scenario == Battle) return 4;
        if (scenario == Pulse) return int(fmod(time*4,4.));
        return -1;
    }

    static ImFont* editorFont = nullptr;
    static ImFont* labelFont = nullptr;

    ImFont* LabelFace(float height)
    {
        if (height > 17 && labelFont) return labelFont;
        return editorFont ? editorFont : ImGui::GetFont();
    }

    void LoadFonts()
    {
        auto* fonts = ImGui::GetIO().Fonts;
        if (!fonts->Fonts.empty()) return;
        fonts->AddFontDefault();
        char dir[MAX_PATH]{};
        auto n = GetWindowsDirectoryA(dir,MAX_PATH);
        if (!n || n >= MAX_PATH) return;
        auto path = std::string(dir)+"/Fonts/bahnschrift.ttf";
        if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES) return;
        editorFont = fonts->AddFontFromFileTTF(path.c_str(),17);
        labelFont = fonts->AddFontFromFileTTF(path.c_str(),38);
    }

    constexpr ImU32 cyan = IM_COL32(98,218,250,255), mint = IM_COL32(122,245,189,255);
    constexpr ImU32 slate = IM_COL32(134,156,172,255), gold = IM_COL32(255,207,105,255);
    constexpr ImU32 inset = IM_COL32(17,39,54,255), active = IM_COL32(26,79,102,255);
    constexpr ImU32 trim = IM_COL32(49,83,101,255), highlight = IM_COL32(41,114,139,255);
    constexpr ImU32 surface = IM_COL32(7,19,29,255), muted = IM_COL32(161,184,197,255);
    static const struct { ImGuiCol slot; ImU32 color; } menuColors[] = {
        {ImGuiCol_WindowBg,surface}, {ImGuiCol_PopupBg,surface}, {ImGuiCol_Border,trim},
        {ImGuiCol_TitleBg,inset}, {ImGuiCol_TitleBgActive,inset}, {ImGuiCol_TitleBgCollapsed,inset},
        {ImGuiCol_Text,ink}, {ImGuiCol_TextDisabled,muted}, {ImGuiCol_Separator,trim},
        {ImGuiCol_ScrollbarBg,surface}, {ImGuiCol_ScrollbarGrab,trim},
        {ImGuiCol_ScrollbarGrabHovered,highlight}, {ImGuiCol_ScrollbarGrabActive,cyan},
        {ImGuiCol_FrameBg,inset}, {ImGuiCol_FrameBgHovered,trim},
        {ImGuiCol_FrameBgActive,active}, {ImGuiCol_CheckMark,mint}, {ImGuiCol_SliderGrab,highlight},
        {ImGuiCol_SliderGrabActive,slate}, {ImGuiCol_Button,inset},
        {ImGuiCol_ButtonHovered,active}, {ImGuiCol_ButtonActive,highlight},
        {ImGuiCol_Header,active}, {ImGuiCol_HeaderHovered,trim}, {ImGuiCol_HeaderActive,highlight},
        {ImGuiCol_TextSelectedBg,highlight},
        {ImGuiCol_ResizeGrip,active}, {ImGuiCol_ResizeGripHovered,cyan}, {ImGuiCol_ResizeGripActive,mint}
    };

    void PushMenuStyle()
    {
        for (auto entry : menuColors) ImGui::PushStyleColor(entry.slot,entry.color);
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding,0.f);
        ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize,6.f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{7,3});
        ImGui::PushFont(editorFont);
    }

    void PopMenuStyle()
    {
        ImGui::PopFont();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(int(std::size(menuColors)));
    }

    Page MenuTabs(Page current)
    {
        auto* draw = ImGui::GetWindowDrawList();
        const auto window = ImGui::GetWindowPos();
        const float right = window.x+ImGui::GetWindowWidth()-9;
        const float top = window.y+ImGui::GetStyle().FramePadding.y;
        const float key = right-ImGui::CalcTextSize("Insert   Close").x;
        draw->PushClipRect(window,{right,top+ImGui::GetFontSize()+2},false);
        draw->AddRect({key-5,top},{key+ImGui::CalcTextSize("Insert").x+4,top+ImGui::GetFontSize()},trim);
        draw->AddText({key,top},cyan,"Insert");
        draw->AddText({right-ImGui::CalcTextSize("Close").x,top},muted,"Close");
        draw->PopClipRect();
        const float width = ImGui::GetContentRegionAvail().x;
        const float h = ImGui::GetFrameHeight()+3;
        const float third = floorf((width-4)/3);
        Page next = current;
        for (Page page : {Page::Replacements,Page::Editor,Page::Scene})
        {
            if (page != Page::Replacements) ImGui::SameLine(0,2);
            const char* label = page == Page::Replacements ? "Replacements" :
                page == Page::Editor ? "HUD Editor" : "On screen";
            const float w = page == Page::Scene ? width-4-2*third : third;
            const auto a = ImGui::GetCursorScreenPos();
            const bool selected = page == current;
            if (ImGui::InvisibleButton(label,{w,h},ImGuiButtonFlags_EnableNav)) next = page;
            const bool hover = ImGui::IsItemHovered();
            if (hover) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            draw->AddRectFilled(a,{a.x+w,a.y+h},selected ? active : hover ? trim : inset);
            if (selected)
                draw->AddQuadFilled({a.x,a.y+h-2},{a.x+w,a.y+h-2},{a.x+w-3,a.y+h},{a.x,a.y+h},cyan);
            const float text = ImGui::CalcTextSize(label).x;
            const bool icon = w >= text+29;
            const float x = a.x+floorf((w-text-(icon ? 22 : 0))*.5f);
            const float y = a.y+floorf(h*.5f);
            draw->AddText({x+(icon ? 22 : 0),y-floorf(ImGui::GetFontSize()*.5f)},selected || hover ? ink : muted,label);
            if (!icon) continue;
            const auto color = selected ? cyan : muted;
            if (page == Page::Editor)
            {
                for (float offset : {-5.f,0.f,5.f})
                {
                    draw->AddLine({x,y+offset},{x+14,y+offset},color);
                    const float knob = x+(offset == 0 ? 10 : 4);
                    draw->AddRectFilled({knob-1,y+offset-2},{knob+2,y+offset+3},color);
                }
            }
            else
            {
                const ImVec2 top[] = {{x,y-3},{x+7,y-7},{x+14,y-3},{x+7,y+1}};
                draw->AddPolyline(top,4,color,ImDrawFlags_Closed,1.5f);
                const ImVec2 base[] = {{x,y+3},{x+7,y+7},{x+14,y+3}};
                draw->AddPolyline(base,3,color,0,1.5f);
                if (page == Page::Scene)
                    for (int i=0;i<3;++i) draw->AddLine(top[(4-i)%4],base[i],color);
                else
                {
                    const ImVec2 middle[] = {{x,y},{x+7,y+4},{x+14,y}};
                    draw->AddPolyline(middle,3,color,0,1.5f);
                }
            }
        }
        return next;
    }

    // Keep names inside their own column. The full text remains available
    // on hover even when an unusually long profile or filename is clipped.
    void RowLabel(const char* text, float width, bool changed)
    {
        const auto a = ImGui::GetCursorScreenPos();
        const float h = ImGui::GetFrameHeight();
        auto* draw = ImGui::GetWindowDrawList();
        ImGui::Dummy({width,h});
        const bool clipped = ImGui::CalcTextSize(text).x > width;
        const float end = a.x+width-(clipped ? ImGui::CalcTextSize("...").x : 0);
        const float y = a.y+ImGui::GetStyle().FramePadding.y;
        const auto color = changed ? gold : ink;
        draw->PushClipRect(a,{end,a.y+h},true);
        draw->AddText({a.x,y},color,text);
        draw->PopClipRect();
        if (clipped) draw->AddText({end,y},color,"...");
        if (clipped) ImGui::SetItemTooltip("%s",text);
    }

    bool Choice(const char* text, bool selected, float width)
    {
        ImGui::PushStyleColor(ImGuiCol_Button,selected ? active : inset);
        ImGui::PushStyleColor(ImGuiCol_Text,selected ? cyan : muted);
        const bool pressed = ImGui::Button(text,{width,0});
        ImGui::PopStyleColor(2);
        if (selected)
        {
            auto a = ImGui::GetItemRectMin();
            auto b = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddRectFilled(a,{a.x+2,b.y},ImGui::GetColorU32(cyan));
        }
        return pressed;
    }

    void SectionHeader(const char* brand, const char* title, const char* status, bool changed)
    {
        auto* draw = ImGui::GetWindowDrawList();
        const auto a = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        const float h = ImGui::GetFrameHeight();
        const float y = a.y+ImGui::GetStyle().FramePadding.y;
        const float cut = a.x+ImGui::CalcTextSize(brand).x+15;
        draw->AddText({a.x+2,y},cyan,brand);
        draw->AddQuadFilled({cut+5,a.y+4},{cut+8,a.y+4},{cut+2,a.y+h-4},{cut-1,a.y+h-4},highlight);
        const float right = a.x+width-6-ImGui::CalcTextSize(status).x;
        const auto color = changed ? gold : mint;
        draw->AddCircleFilled({right-10,a.y+h*.5f},3,color);
        draw->AddText({right,y},color,status);
        ImGui::Indent(cut-a.x+18);
        RowLabel(title,right-cut-40);
        ImGui::Unindent(cut-a.x+18);
        ImGui::Separator();
    }

    bool PrimaryButton(const char* label,float width)
    {
        ImGui::PushStyleColor(ImGuiCol_Button,cyan);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,mint);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,slate);
        ImGui::PushStyleColor(ImGuiCol_Text,panel);
        const bool clicked = ImGui::Button(label,{width,0});
        ImGui::PopStyleColor(4);
        return clicked;
    }

    static void GroupPicker()
    {
        // The clock is shared. The rest of the match bar belongs to the mode.
        unsigned match = Bit(Clock);
        for (int i = 0; i < Count; ++i)
            if (RoleOf(Part(i)) != Role::Shared && Appears(Part(i),EditMode())) match |= Bit(Part(i));
        const struct { const char* name; Part first; unsigned mask; } presets[] = {
            {"Single",Health,0}, {"Vitals",Health,Bit(Health)|Bit(Energy)},
            {"Loadout",Weapons,Bit(Weapons)|Bit(Items)}, {"Match",Clock,match}
        };
        const char* name = "Custom";
        for (auto p : presets)
            if (group == (p.mask ? p.mask : Bit(selected))) name = p.name;
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##group",name))
        {
            for (auto p : presets)
                if (ImGui::Selectable(p.name,p.name == name))
                {
                    group = p.mask ? p.mask : Bit(selected);
                    if (!(group & Bit(selected))) selected = p.first;
                }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("Move elements together. Shift-click a panel to add or remove it.");
    }

    static void SnapPointPicker()
    {
        auto& point = points[selected];
        constexpr float cell = 19;
        auto* draw = ImGui::GetWindowDrawList();
        ImGui::PushID("snapPoint");
        ImGui::BeginGroup();
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{0,0});
        for (int i = 0; i < noSnap; ++i)
        {
            if (i%3) ImGui::SameLine();
            if (ImGui::InvisibleButton(pointNames[i],{cell,cell}))
                point = i;
            const bool hover = ImGui::IsItemHovered();
            const auto a = ImGui::GetItemRectMin();
            const ImVec2 at{a.x+cell*.5f,a.y+cell*.5f};
            draw->AddRectFilled(a,ImGui::GetItemRectMax(),hover ? active : inset);
            if (i == point) draw->AddCircle(at,7,cyan,16,1);
            draw->AddCircleFilled(at,i == point ? 4.f : 3.f,i == point ? cyan : hover ? ink : slate);
            if (hover) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetItemTooltip("%s",pointNames[i]);
        }
        ImGui::PopStyleVar();
        ImGui::EndGroup();
        ImGui::PopID();
    }

    static void ProfilesPopup()
    {
        static char name[25]{};
        if (ImGui::Button("Profiles",{-1,0}))
        {
            name[0] = 0;
            ImGui::OpenPopup("##profiles");
        }
        if (!ImGui::BeginPopup("##profiles")) return;
        ImGui::TextDisabled("LAYOUT PROFILES");
        const bool dirty = Current() != profiles[profile].saved;
        if (dirty) ImGui::TextUnformatted("Save or revert edits before switching.");
        else ImGui::TextDisabled("Save layout to use it on next launch.");
        ImGui::BeginDisabled(dirty);
        ImGui::BeginChild("##list",{280,std::min(5.f,float(profiles.size()))*ImGui::GetTextLineHeightWithSpacing()+4});
        for (size_t i = 0; i < profiles.size(); ++i)
        {
            if (ImGui::Selectable(profiles[i].name.c_str(),profile == i))
            {
                if (i != profile) SwitchProfile(i);
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndChild();
        ImGui::EndDisabled();
        ImGui::Separator();
        ImGui::TextDisabled("COPY CURRENT LAYOUT");
        ImGui::SetNextItemWidth(-86);
        ImGui::InputTextWithHint("##newProfile","New name",name,sizeof(name));
        ImGui::SameLine();
        const bool valid = NewName(name);
        ImGui::BeginDisabled(!valid);
        if (PrimaryButton("Save as",-1) && Save(name))
            ImGui::CloseCurrentPopup();
        ImGui::EndDisabled();
        if (name[0] && !valid) ImGui::TextDisabled("Use a unique name without # or outer spaces.");
        ImGui::EndPopup();
    }

    static void ArrangePopup(bool locked, float width)
    {
        const int count = std::popcount(group & ~locks);
        ImGui::BeginDisabled(locked || count < 2);
        if (ImGui::Button("Align",{width,0})) ImGui::OpenPopup("##align");
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("Shift-click at least two unlocked panels to align them.");
        if (!ImGui::BeginPopup("##align")) return;
        Selection selection;
        selection.Capture();
        ImGui::TextDisabled("Align to %s",names[selected]);
        const char* labels[] = {"Left","Center X","Right","Top","Center Y","Bottom"};
        for (int i = 0; i < 6; ++i)
        {
            if (i%3) ImGui::SameLine();
            if (ImGui::Button(labels[i],{84,0}))
            {
                selection.Arrange(i<3,i%3,true);
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::Separator();
        ImGui::TextDisabled("Equal gaps between outer panels");
        for (bool horizontal : {true,false})
        {
            if (!horizontal) ImGui::SameLine();
            ImGui::BeginDisabled(!selection.Arrange(horizontal,3,false));
            if (ImGui::Button(horizontal ? "Horizontal" : "Vertical",{130,0}))
            {
                selection.Arrange(horizontal,3,true);
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("Needs three unlocked panels with room between the two ends.");
        }
        ImGui::EndPopup();
    }

    static bool ArrowHeld()
    {
        return ImGui::IsKeyDown(ImGuiKey_LeftArrow) || ImGui::IsKeyDown(ImGuiKey_RightArrow) ||
            ImGui::IsKeyDown(ImGuiKey_UpArrow) || ImGui::IsKeyDown(ImGuiKey_DownArrow);
    }

    static void EditTools()
    {
        auto& io = ImGui::GetIO();
        ImGui::SetNextFrameWantCaptureKeyboard(true);
        bool locked = (locks & Bit(selected)) != 0;
        if (!ImGui::IsAnyItemActive() && !io.WantTextInput && !ImGui::IsMouseDown(0) && grabbed < 0 &&
            !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel))
        {
            if (io.KeyCtrl)
            {
                if (ImGui::IsKeyPressed(ImGuiKey_Z,false)) HistoryStep(io.KeyShift);
                else if (ImGui::IsKeyPressed(ImGuiKey_Y,false)) HistoryStep(true);
            }
            else if (!locked && !io.KeyAlt && ArrowHeld())
            {
                int dx = int(ImGui::IsKeyPressed(ImGuiKey_RightArrow))-int(ImGui::IsKeyPressed(ImGuiKey_LeftArrow));
                int dy = int(ImGui::IsKeyPressed(ImGuiKey_DownArrow))-int(ImGui::IsKeyPressed(ImGuiKey_UpArrow));
                const int step = io.KeyShift ? 10 : 1;
                Selection s;
                s.Capture();
                s.Nudge(dx*step,dy*step);
            }
        }
        const float unit = floorf((ImGui::GetContentRegionAvail().x-4*ImGui::GetStyle().ItemSpacing.x)/5.5f);
        ImGui::BeginDisabled(undo.empty());
        if (ImGui::Button("Undo",{unit,0})) HistoryStep(false);
        ImGui::SetItemTooltip("Undo the last edit (Ctrl+Z)");
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(redo.empty());
        if (ImGui::Button("Redo",{unit,0})) HistoryStep(true);
        ImGui::SetItemTooltip("Redo (Ctrl+Y)");
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (Choice(locked ? "Locked" : "Lock",locked,unit*1.15f))
        {
            locks ^= Bit(selected);
            locked = !locked;
        }
        ImGui::SetItemTooltip("Protect %s from editing. Select it in the list to unlock.",names[selected]);
        ImGui::SameLine();
        ArrangePopup(locked,unit);
        ImGui::SameLine();
        ProfilesPopup();
    }

    void Editor()
    {
        if (problem)
        {
            ImGui::TextWrapped("%s", problem);
            return;
        }
        editing = true;
        beforeEdit = Current();
        const float width = ImGui::GetContentRegionAvail().x;
        const float split = floorf((width-ImGui::GetStyle().ItemSpacing.x)*.5f);
        const bool dirty = Current() != profiles[profile].saved || profile != startup;
        SectionHeader("FIELDHUD",profiles[profile].name.c_str(),message ? message : dirty ? "Unsaved" : "Saved",dirty);
        KeepVisible();
        ImGui::SetNextItemWidth(split);
        if (ImGui::BeginCombo("##element",names[selected],ImGuiComboFlags_HeightLarge))
        {
            for (int i = 0; i < Count; ++i)
                if (Appears(Part(i),EditMode()) && ImGui::Selectable(names[i],i == selected))
                    Select(Part(i),false);
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("Move");
        ImGui::SameLine();
        GroupPicker();
        EditTools();
        ImGui::Spacing();

        auto& s = layout[selected];
        const bool locked = (locks & Bit(selected)) != 0;
        ImGui::BeginDisabled(locked);
        Selection current;
        current.Capture();
        auto [pos,size] = current.area;
        auto screen = ImGui::GetIO().DisplaySize;
        int x = int(pos.x), y = int(pos.y);
        float unusedGuide;
        ImGui::SetNextItemWidth(split);
        if (ImGui::SliderInt("##x",&x,0,std::max(0,int(screen.x-size.x)), "X    %d px",ImGuiSliderFlags_AlwaysClamp))
            current.Translate(showGrid ? current.Align(true,x-pos.x,unusedGuide) : x-pos.x,0);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1);
        if (ImGui::SliderInt("##y",&y,0,std::max(0,int(screen.y-size.y)), "Y    %d px",ImGuiSliderFlags_AlwaysClamp))
            current.Translate(0,showGrid ? current.Align(false,y-pos.y,unusedGuide) : y-pos.y);
        int percent = int(roundf(std::min(s.scale,MaxScale(selected))*100));
        ImGui::SetNextItemWidth(floorf(width*.35f));
        if (ImGui::SliderInt("##size",&percent,50,int(MaxScale(selected)*100),"Size    %d%%",ImGuiSliderFlags_AlwaysClamp))
            s.scale = percent*.01f;
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::Checkbox("Snap",&snapping);
        ImGui::SetItemTooltip("Enable snapping for all elements except those set to Off.");
        ImGui::SameLine();
        ImGui::Checkbox("Grid",&showGrid);
        ImGui::SetItemTooltip("Show the grid while editing. Enable Snap to align to it.");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderInt("##spacing",&gridStep,8,128,"%d px",ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("Grid spacing. Ctrl-click to enter an exact pixel value.");
        ImGui::Spacing();
        ImGui::BeginDisabled(locked);
        SnapPointPicker();
        ImGui::SameLine(0,12);
        ImGui::BeginGroup();
        const float col = floorf(ImGui::GetContentRegionAvail().x/3);
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("Snap point");
        ImGui::SameLine(col);
        ImGui::TextUnformatted(points[selected] == noSnap ? "Free move" : pointNames[points[selected]]);
        ImGui::SameLine(col*2);
        if (Choice("Off",points[selected] == noSnap,44)) points[selected] = noSnap;
        ImGui::SetItemTooltip("Disable snapping for this element. Click a dot to enable it again.");
        if (selected == Crosshair)
        {
            Color("Primary",s.accent); ImGui::SameLine(col);
            Color("Secondary",s.text); ImGui::SameLine(col*2);
            if (ImGui::Button("Center"))
                s.x = s.y = -1;
        }
        else
        {
            Color(selected == Map || selected == Chat ? "Tint" : "Accent", s.accent); ImGui::SameLine(col);
            Color("Panel", s.panel); ImGui::SameLine(col*2);
            Color(Native(selected) ? "Border" : "Text", s.text);
        }
        ImGui::EndGroup();
        ImGui::EndDisabled();
        ImGui::Separator();
        const bool simulated = scenario || weapon || previewMode;
        ImGui::PushStyleColor(ImGuiCol_Text,simulated ? gold : cyan);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("PREVIEW");
        ImGui::PopStyleColor();
        ImGui::SetItemTooltip("%s",simulated ? "Simulation ends on tab exit" :
            playing ? "Following the match" : "Sample data");
        ImGui::SameLine(split+ImGui::GetStyle().ItemSpacing.x);
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##mode",previewMode ? match::titles[previewMode] :
            playing ? "Current game mode" : "Game mode",ImGuiComboFlags_HeightLarge))
        {
            for (int i = 0; i < match::ModeCount; ++i)
                if (ImGui::Selectable(i ? match::titles[i] : playing ? "Current game mode" : "Default",i == previewMode))
                {
                    previewMode = i;
                    KeepVisible();
                }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("Show and arrange the panels of another game mode. Each mode keeps its own layout.");
        ImGui::SetNextItemWidth(split);
        ImGui::Combo("##scenario",&scenario,states,int(std::size(states)));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1);
        ImGui::Combo("##weapon",&weapon,weapons,int(std::size(weapons)));
        ImGui::Separator();
        if (PrimaryButton("Save layout",width*.33f)) Save();
        ImGui::SameLine();
        if (ImGui::Button("Revert",{width*.23f,0}))
        {
            Restore(profiles[profile].saved);
        }
        ImGui::SetItemTooltip("Discard unsaved changes on all elements");
        ImGui::SameLine();
        ImGui::BeginDisabled(locked);
        if (ImGui::Button("Reset element",{-1,0}))
        {
            s = defaults[selected];
            points[selected] = bottomLeft;
            message = nullptr;
        }
        ImGui::EndDisabled();
        ImGui::TextDisabled(locked ? "Click Locked to edit this element." :
            "Arrows  1 px     Shift + arrows  10 px     Shift-click  Group");
        if (auto warning = NativeWarning(selected))
            ImGui::TextWrapped("%s",warning);
        else if (selected == Crosshair)
            ImGui::TextDisabled("Moving the mark does not change your aim.");
        else if (selected == Sensor)
            ImGui::TextDisabled("Red pulses on detection. A red outline means full alert.");
        else if (selected == Map)
            ImGui::TextDisabled("The grid shows the area beyond the mission map.");
        else if (selected == Chat)
            ImGui::TextDisabled("Raise panel or border opacity to make them visible.");
        else if (group != Bit(selected))
            ImGui::TextDisabled("Size, colors and reset only affect %s.",names[selected]);
    }

    // Keep the padded resize handle inside the viewport. The padding is
    // only for picking and never affects placement or the saved bounds.
    static Rect EditorBox(Part p)
    {
        auto [pos,size] = Bounds(p);
        const float pad = p == Crosshair ? 12.f : p == Sensor ? 6.f : 0.f;
        const auto screen = ImGui::GetIO().DisplaySize;
        const ImVec2 lo{std::max(0.f,pos.x-pad),std::max(0.f,pos.y-pad)};
        const ImVec2 hi{std::min(screen.x,pos.x+size.x+pad),std::min(screen.y,pos.y+size.y+pad)};
        return {lo,{hi.x-lo.x,hi.y-lo.y}};
    }

    static int Manipulate()
    {
        guides = {-1,-1};
        KeepVisible();
        auto& io = ImGui::GetIO();
        auto mouse = io.MousePos;
        bool free = !ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) && !ImGui::IsAnyItemActive()
            && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
        int hover = -1;
        bool handle = false;
        if (free && grabbed < 0)
        {
            for (int i = Count; i >= 0; --i)
            {
                // The minimap's rectangular hit area extends behind the
                // sensor even in the transparent corners of a round map.
                if (i == Count && selected == Map) continue;
                auto p = i == Count ? selected : Part(i);
                if ((locks & Bit(p)) || !Appears(p,EditMode())) continue;
                auto [pos,size] = EditorBox(p);
                float dx = mouse.x-pos.x, dy = mouse.y-pos.y;
                if (dx < 0 || dy < 0 || dx > size.x || dy > size.y)
                    continue;
                hover = p;
                handle = dx >= size.x-14 && dy >= size.y-14;
                if (ImGui::IsMouseClicked(0))
                {
                    bool toggle = io.KeyShift || (GetKeyState(VK_SHIFT) & 0x8000);
                    Select(p,toggle);
                    if (toggle) break;
                    grabbed = p;
                    drag.Capture();
                    resizing = handle;
                    mouseStart = mouse;
                    oldScale = std::min(layout[p].scale,MaxScale(p));
                }
                break;
            }
        }
        if (!ImGui::IsMouseDown(0) || !ImGui::IsMousePosValid())
            grabbed = -1;
        if (grabbed >= 0 && ImGui::IsMouseDragging(0, 1))
        {
            const auto p = Part(grabbed);
            const float x = mouse.x-mouseStart.x, y = mouse.y-mouseStart.y;
            if (resizing)
            {
                const auto d = Size(p);
                float delta = (x*d.x+y*d.y)/(d.x*d.x+d.y*d.y);
                layout[p].scale = std::clamp(oldScale+delta,.5f,MaxScale(p));
                if (p != Crosshair)
                    Move(p,drag.boxes[p].pos);
            }
            else
                drag.Translate(drag.Align(true,x,guides.x),drag.Align(false,y,guides.y));
            message = nullptr;
        }
        if (hover >= 0 || grabbed >= 0)
            ImGui::SetMouseCursor((grabbed >= 0 ? resizing : handle) ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeAll);
        return hover;
    }

    static void DrawSelection(int hover)
    {
        auto* draw = ImGui::GetBackgroundDrawList();
        const auto screen = ImGui::GetIO().DisplaySize;
        for (int i = 0; i < Count; ++i)
        {
            const auto part = Part(i);
            const bool member = (group & Bit(part)) != 0;
            if ((!member && i != hover) || !Appears(part,EditMode())) continue;
            const auto [pos,dim] = EditorBox(part);
            ImVec2 corner{pos.x+dim.x,pos.y+dim.y};
            const bool locked = (locks & Bit(part)) != 0;
            const ImU32 color = locked ? slate : i == selected ? gold : cyan;
            draw->AddRect(pos,corner,panel,0,0,3);
            draw->AddRect(pos,corner,color);
            const float arm = std::min({10.f,dim.x*.28f,dim.y*.28f});
            for (float x : {pos.x,corner.x})
                for (float y : {pos.y,corner.y})
                {
                    const float dx = x == pos.x ? 1.f : -1.f;
                    const float dy = y == pos.y ? 1.f : -1.f;
                    draw->AddRectFilled({x,y},{x+dx*arm,y+dy*2},color);
                    draw->AddRectFilled({x,y},{x+dx*2,y+dy*arm},color);
                }
            if (i == selected && !locked)
                draw->AddTriangleFilled(corner,{corner.x-13,corner.y},{corner.x,corner.y-13},gold);
        }
        if (grabbed < 0 && hover < 0) return;
        const Part p = Part(grabbed >= 0 ? grabbed : hover);
        const auto [pos,size] = Bounds(p);
        char label[96];
        if (grabbed < 0) std::snprintf(label,sizeof(label),"%s",names[p]);
        else if (resizing) std::snprintf(label,sizeof(label),"%s    %.0f x %.0f px",names[p],size.x,size.y);
        else std::snprintf(label,sizeof(label),"%s    X %.0f    Y %.0f",names[p],pos.x,pos.y);
        auto* face = LabelFace(16);
        const float w = ceilf(face->CalcTextSizeA(16,FLT_MAX,0,label).x)+18;
        const float x = std::clamp(pos.x,0.f,std::max(0.f,screen.x-w));
        const float y = pos.y >= 36 ? pos.y-36 : std::min(pos.y+size.y+12,screen.y-24);
        draw->AddRectFilled({x,y},{x+w,y+24},surface);
        draw->AddRectFilled({x,y},{x+2,y+24},p == selected ? gold : cyan);
        draw->AddText(face,16,{x+9,y+4},ink,label);
    }

    static void DrawGrid()
    {
        auto* draw = ImGui::GetBackgroundDrawList();
        const auto screen = ImGui::GetIO().DisplaySize;
        // Center the grid on the aiming point, even at odd resolutions.
        // A one-pixel dark edge keeps the fine lines legible against sky.
        for (bool vertical : {true,false})
        {
            const int extent = int(vertical ? screen.x : screen.y);
            const int center = GridCenter(float(extent));
            for (int p = center % gridStep; p < extent; p += gridStep)
            {
                const int index = (p-center)/gridStep;
                const int alpha = index == 0 ? 155 : index % 4 == 0 ? 88 : 46;
                const float at = float(p);
                const ImVec2 a = vertical ? ImVec2{at,0} : ImVec2{0,at};
                const ImVec2 b = vertical ? ImVec2{at,screen.y} : ImVec2{screen.x,at};
                const ImVec2 edge = vertical ? ImVec2{1,0} : ImVec2{0,1};
                draw->AddLine({a.x+edge.x,a.y+edge.y},{b.x+edge.x,b.y+edge.y},IM_COL32(7,19,29,alpha));
                draw->AddLine(a,b,IM_COL32(98,218,250,alpha));
            }
        }
    }

    void Draw()
    {
        int hover = -1;
        if (editing)
        {
            hover = Manipulate();
            FinishEdit(ImGui::IsMouseDown(0) || ArrowHeld() || ImGui::IsAnyItemActive());
            if (showGrid) DrawGrid();
        }
        else
        {
            grabbed = -1;
            coalescing = false;
            scenario = weapon = previewMode = 0;
        }
        if (playing || editing)
        {
            Frame sample;
            const Frame* f = playing ? &live : &sample;
            int signal = -1;
            if (editing && (scenario || weapon || previewMode || (playing && live.mode == match::Unknown)))
            {
                if (playing) sample = live;
                signal = Simulate(sample,ImGui::GetTime());
                f = &sample;
            }
            Paint(editing,*f);
            if (!problem)
                PaintNative(editing,signal);
        }
        if (editing)
        {
            auto* draw = ImGui::GetBackgroundDrawList();
            auto screen = ImGui::GetIO().DisplaySize;
            if (guides.x >= 0)
            {
                float x = std::min(guides.x,screen.x-1);
                draw->AddLine({x,0},{x,screen.y},cyan);
            }
            if (guides.y >= 0)
            {
                float y = std::min(guides.y,screen.y-1);
                draw->AddLine({0,y},{screen.x,y},cyan);
            }
            if (guides.x >= 0 && guides.y >= 0)
            {
                draw->AddCircleFilled(guides,5,panel);
                draw->AddCircleFilled(guides,3,cyan);
            }
            DrawSelection(hover);
        }
        EndNativeFrame();
    }
}
