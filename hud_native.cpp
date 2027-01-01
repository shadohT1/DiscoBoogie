#define NOMINMAX
#include "hud_layer.hpp"
#include <intrin.h>
#include <algorithm>
#include <cstdio>

namespace hud
{
    namespace
    {
        constexpr int LayerIndex(Part p) { return p-Map; }
        native::Layer layers[2];
        bool squareMap = false;
        char* sensorControl = nullptr;
        ImVec2 sensorAnchor{};
        int sensorFrame = -1;

        bool mark = false;
        ImVec2 markSize{11,11};
        bool installed[Count]{};
        char status[128] = "idle";

        // Retail 1.40 SimGui::Control::renderChildControls dispatches these
        // callbacks with a surface, global origin and update rectangle.
        using Render = void(__thiscall*)(char*,void*,int,int,void*);
        constexpr uintptr_t render[] = {0x4968f0,0x450eb0};
        constexpr uintptr_t sensorRender = 0x481aa0;
        template<Part p>
        void __fastcall Control(char* self, void*, void* surface, int x, int y, void* update)
        {
            auto original = reinterpret_cast<Render>(render[LayerIndex(p)]);
            auto& layer = layers[LayerIndex(p)];
            // The commander has its own chat display.
            if (!playing || (p == Chat && self[0x24c]) || !wglGetCurrentContext())
                return original(self,surface,x,y,update);
            int w = *reinterpret_cast<int*>(self+0x1f8);
            int h = *reinterpret_cast<int*>(self+0x1fc);
            if (w < 1 || h < 1 || w > 4096 || h > 4096)
                return original(self,surface,x,y,update);
            layer.source = {{float(x),float(y)},{float(w),float(h)}};
            layer.seen = true;
            layer.failed = false;
            if (layout[p] == defaults[p])
                return original(self,surface,x,y,update);
            layer.failed = !layer.Begin(x,y,w,h,p == Map,layout[p].scale);
            original(self,surface,x,y,update);
            if constexpr (p == Map)
                squareMap = *reinterpret_cast<const unsigned char*>(0x006d163e) != 0; // 1.40 pref::miniMapSquare
            if (!layer.failed)
                layer.End();
        }

        void __fastcall SensorControl(char* self, void*, void* surface, int x, int y, void* update)
        {
            // Let FGHSensorPing decide visibility and advance the flash timer.
            // Only observe its two bitmap calls during this render.
            if (playing && installed[Crosshair] && wglGetCurrentContext())
            {
                sensorControl = self;
                sensorAnchor = {float(x),float(y)};
            }
            reinterpret_cast<Render>(sensorRender)(self,surface,x,y,update);
            sensorControl = nullptr;
        }

        using Bitmap = void(__thiscall*)(void*,char*,void*,void*,int);
        void __fastcall DrawBitmap(void* self, void*, char* bitmap, void* pos, void* color, int flags)
        {
            if (sensorControl && _ReturnAddress() == reinterpret_cast<void*>(0x481b3a))
            {
                sensorFrame = 0;
                return;
            }
            if (sensorControl && _ReturnAddress() == reinterpret_cast<void*>(0x481c1a))
            {
                // Retail 1.40 stores low, medium, high and solid alert
                // resource handles in order after the base at +0x220.
                sensorFrame = 1;
                for (int n = 1; n <= 4; ++n)
                {
                    auto resource = *reinterpret_cast<char**>(sensorControl+0x220+4*n);
                    if (resource && *reinterpret_cast<char**>(resource+0x14) == bitmap)
                    {
                        sensorFrame = n;
                        break;
                    }
                }
                return;
            }
            // Only the regular reticle bitmap call in Crosshair::renderTargets.
            // Leave the scope, target health, friend/foe markers and aiming alone.
            if (_ReturnAddress() == reinterpret_cast<void*>(0x45a0ab) && playing && ReticleAvailable())
            {
                int w = *reinterpret_cast<int*>(bitmap+0x10);
                int h = *reinterpret_cast<int*>(bitmap+0x14);
                if (w > 0 && w <= 128 && h > 0 && h <= 128)
                {
                    markSize = {float(w),float(h)};
                    if (layout[Crosshair] != defaults[Crosshair])
                    {
                        mark = true;
                        return;
                    }
                }
            }
            reinterpret_cast<Bitmap>(0x423ea0)(self,bitmap,pos,color,flags);
        }

        // Replace only a known dispatch slot. Do not overwrite another
        // plugin's callback or alter xChat's code inside onRender.
        bool Install(uintptr_t slot, uintptr_t expected, void* callback)
        {
            auto address = reinterpret_cast<void**>(slot);
            MEMORY_BASIC_INFORMATION region{};
            DWORD protection;
            if (!VirtualQuery(address,&region,sizeof(region)) || region.AllocationBase != GetModuleHandleW(nullptr)
                || region.State != MEM_COMMIT || !VirtualProtect(address,sizeof(void*),PAGE_READWRITE,&protection))
                return false;
            auto old = reinterpret_cast<void*>(expected);
            bool changed = InterlockedCompareExchangePointer(address,callback,old) == old;
            VirtualProtect(address,sizeof(void*),protection,&protection);
            return changed;
        }
    }

    void AttachNative()
    {
        installed[Map] = Install(0x65a904,render[LayerIndex(Map)],reinterpret_cast<void*>(&Control<Map>));
        installed[Chat] = Install(0x64f0dc,render[LayerIndex(Chat)],reinterpret_cast<void*>(&Control<Chat>));
        installed[Crosshair] = Install(0x64787c,0x423ea0,reinterpret_cast<void*>(&DrawBitmap));
        installed[Sensor] = Install(0x656db4,sensorRender,reinterpret_cast<void*>(&SensorControl));
    }

    void ReleaseNative()
    {
        for (auto& layer : layers) layer.Release();
        native::gl = {};
        mark = false;
        sensorFrame = -1;
    }

    Rect NativeBounds(Part p)
    {
        if (p == Crosshair) return {{},markSize};
        auto screen = ImGui::GetIO().DisplaySize;
        if (p == Sensor)
        {
            ImVec2 fallback{(screen.x-sensorWidth)*.814f,(screen.y-sensorHeight)*.254f};
            return {playing && sensorFrame >= 0 ? sensorAnchor : fallback,{sensorWidth,sensorHeight}};
        }
        auto& layer = layers[LayerIndex(p)];
        if (playing && layer.source.size.x > 0) return layer.source;
        if (p == Chat) return {{0,(screen.y-76)*.51f},{370,76}};
        float d = std::min(316.f,roundf(screen.y*.28f)+16.f);
        return {{screen.x-d,(screen.y-d)*.215f},{d,d}};
    }

    const char* NativeStatus() { return status; }

    const char* NativeWarning(Part part)
    {
        if (!Native(part)) return nullptr;
        if (part == Crosshair && !ReticleAvailable())
            return "Requires base/Entities/h_reticle.png";
        if (!playing) return "Preview only. Join a match to see live content.";
        if (!installed[part] || (part == Sensor && !installed[Crosshair]))
            return "Native control unavailable. Original rendering preserved.";
        if ((part == Map || part == Chat) && layers[LayerIndex(part)].failed)
            return "OpenGL capture unavailable. Original rendering preserved.";
        return nullptr;
    }

    void EndNativeFrame()
    {
        if (!playing)
            status[0] = 0;
        else
            std::snprintf(status,sizeof(status),"map %d chat %d reticle %d sensor %d frame %d",
                int(layers[0].captured),int(layers[1].captured),int(mark),
                int(sensorFrame >= 0),sensorFrame);
        for (auto& layer : layers)
        {
            layer.seen = layer.captured = false;
            if (!playing) layer.source = {};
        }
        mark = false;
        sensorFrame = -1;
    }

    void PaintNative(bool editing, int previewSignal)
    {
        auto* draw = ImGui::GetBackgroundDrawList();
        for (Part p : {Map,Chat})
        {
            const auto& layer = layers[LayerIndex(p)];
            const bool preview = editing && !layer.seen;
            if (!preview && !layer.captured) continue;
            auto [pos,size] = Bounds(p);
            if (p == Map)
            {
                PaintMap({pos,size},layer.captured ? layer.image : 0,NativeBounds(Map).size.x,squareMap);
                continue;
            }
            ImVec2 end{pos.x+size.x,pos.y+size.y};
            const auto& s = layout[p];
            draw->AddRectFilled(pos,end,s.panel);
            if (layer.captured)
                draw->AddImage(layer.image,pos,end,{0,1},{1,0},s.accent);
            else
            {
                draw->AddRect(pos,end,IM_COL32(140,180,192,140));
                const float font = 16.f*size.x/NativeBounds(p).size.x;
                draw->AddText(LabelFace(font),font,{pos.x+7,pos.y+5},s.accent,"Chat\nTeam: Defend our flag.");
            }
            draw->AddRect(pos,end,s.text,0,0,2);
        }
        if (editing && previewSignal >= 0)
            PaintSensor(Bounds(Sensor),previewSignal);
        else if (sensorFrame >= 0 || (editing && !playing))
            PaintSensor(Bounds(Sensor),std::max(0,sensorFrame));
        if (mark || (editing && !playing))
            PaintReticle(Bounds(Crosshair));
    }
}
