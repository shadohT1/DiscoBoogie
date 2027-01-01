#define NOMINMAX
#include <Windows.h>
#include <GL/gl.h>
#include "stb/stb_image.h"
#include "hud.hpp"
#include "hud_internal.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <memory>
#include <vector>

namespace hud
{
    // One atlas for the existing FieldHUD controls. Keep original pixels so
    // a color edit is reversible and never modifies the installed artwork.
    constexpr int side = 512;
    struct Sprite { int x, y, w, h; Part owner; };
    static std::map<std::string, Sprite, std::less<>> sprites;
    static std::vector<ImU32> original;
    static GLuint texture, enlarged;
    static int left = 1, top = 1, height = 0;
    // The two team wings again, without the flag. Only one mode shows at a
    // time, so its parts share these sprites and lend them their colors.
    static const char* const crests[] = {"crest0","crest1"};
    static Part crestOwner[] = {Count,Count};

    static bool Pack(const std::string& key, const unsigned char* rgba, int w, int h, Part owner = Count)
    {
        if (!rgba || w <= 0 || w > 256 || h <= 0 || h > 128)
            return false;
        if (left+w >= side)
        {
            left = 1;
            top += height+2;
            height = 0;
        }
        if (top+h >= side)
            return false;
        for (int i = 0; i < h; ++i)
            memcpy(&original[(top+i)*side+left],rgba+i*w*4,w*4);
        sprites.emplace(key,Sprite{left,top,w,h,owner});
        height = std::max(height,h);
        left += w+2;
        return true;
    }

    using Image = std::unique_ptr<unsigned char,decltype(&stbi_image_free)>;
    static bool Load(const std::string& key, Part owner = Count)
    {
        int w,h;
        const auto path = (Folder() / (key+".png")).string();
        if (!stbi_info(path.c_str(),&w,&h,nullptr) || w > 256 || h > 128)
            return false;
        Image data(stbi_load(path.c_str(),&w,&h,nullptr,4),stbi_image_free);
        if (!data)
            return false;
        if (key == "vitals")
            return h == 66 && Pack("upper",data.get(),w,33,Health) &&
                Pack("lower",data.get()+33*w*4,w,33,Energy);
        return Pack(key,data.get(),w,h,owner);
    }

    // The pennant stands on one flat shade. Cover it with its neighbor.
    static bool Crest(int i)
    {
        const auto it = sprites.find(i ? "wingb" : "winga");
        if (it == sprites.end()) return false;
        const auto s = it->second;
        if (s.w != 134 || s.h != 58) return false;
        std::vector<ImU32> copy(s.w*s.h);
        for (int y = 0; y < s.h; ++y)
            for (int x = 0; x < s.w; ++x)
            {
                const int a = i ? 133-x : x;
                const int from = a >= 27 && a < 54 && y >= 7 && y < 30 ? (i ? 133-26 : 26) : x;
                copy[y*s.w+x] = original[(s.y+y)*side+s.x+from];
            }
        return Pack(crests[i],reinterpret_cast<unsigned char*>(copy.data()),s.w,s.h,i ? Enemy : Friendly);
    }

    // Read an individual tiny, deflated PNG from the user's game archives.
    static bool StockIcon(const char* entry, const char* key)
    {
        std::ifstream file(Folder().parent_path().parent_path().parent_path() / "base" / "Interface.zip",std::ios::binary);
        unsigned char header[30];
        auto word = [&](int i) { return unsigned(header[i]) | (unsigned(header[i+1]) << 8); };
        auto dword = [&](int i) { return word(i) | (word(i+2) << 16); };
        while (file.read(reinterpret_cast<char*>(header),sizeof(header)) && dword(0) == 0x04034b50)
        {
            if (word(6) & 8 || word(26) > 1024)
                return false;
            std::string name(word(26),0);
            file.read(name.data(),name.size());
            file.seekg(word(28),std::ios::cur);
            auto packed = dword(18), size = dword(22);
            if (name != entry)
            {
                file.seekg(packed,std::ios::cur);
                continue;
            }
            if (word(8) != 8 || packed > 65536 || size > 65536)
                return false;
            std::vector<char> bytes(packed),png(size);
            if (!file.read(bytes.data(),packed) ||
                stbi_zlib_decode_noheader_buffer(png.data(),size,bytes.data(),packed) != int(size))
                return false;
            int w,h;
            auto src = reinterpret_cast<unsigned char*>(png.data());
            if (!stbi_info_from_memory(src,size,&w,&h,nullptr) || w > 64 || h > 32)
                return false;
            Image image(stbi_load_from_memory(src,size,&w,&h,nullptr,4),stbi_image_free);
            return Pack(key,image.get(),w,h);
        }
        return false;
    }

    bool Prepare()
    {
        problem = "FieldHUD art unavailable. The original script HUD will stay active.";
        std::error_code ec;
        if (!std::filesystem::exists(Folder() / "vitals.png",ec))
            return false;
        original.resize(side*side);
        if (!Load("vitals") || !Load("slot",Weapons) || !Load("selected",Weapons) ||
            !Load("items",Items) || !Load("winga",Friendly) || !Load("wingb",Enemy) ||
            !Load("chrono",Clock) || !Load("armor",Health) || !Load("jet",Energy))
            return false;
        for (auto name : { "disc","chaingun","grenade","plasma","sniper","blaster","elf","mortar",
            "target","repkit","beacon","gren","critical","home","colon" })
            if (!Load(name))
                return false;
        for (auto prefix : { "n", "score", "time" })
            for (int i = 0; i < 10; ++i)
                if (!Load(prefix+std::to_string(i)))
                    return false;
        if (!StockIcon("I_Infinity_on.png","unlimited") || !StockIcon("I_repair_on.png","repair"))
        {
            problem = "Could not read the two stock icons from base/Interface.zip.";
            return false;
        }
        // Optional loose reticle from this installation. Missing art must
        // leave the engine mark and all other HUD parts working.
        const auto reticle = (Folder().parent_path().parent_path().parent_path() /
            "base" / "Entities" / "h_reticle.png").string();
        int w,h;
        if (stbi_info(reticle.c_str(),&w,&h,nullptr) && w <= 128 && h <= 128)
        {
            Image data(stbi_load(reticle.c_str(),&w,&h,nullptr,4),stbi_image_free);
            Pack("reticle",data.get(),w,h,Crosshair);
        }
        // Full atlases keep every other panel and fall back to the flag wing.
        for (int i : {0,1}) Crest(i);
        problem = nullptr;
        return true;
    }

    void Release()
    {
        ReleaseNative();
        if (texture)
            glDeleteTextures(1,&texture);
        if (enlarged)
            glDeleteTextures(1,&enlarged);
        texture = enlarged = 0;
    }

    static ImU32 Shade(ImU32 pixel, Part p)
    {
        const auto& s = layout[p];
        auto c = ImGui::ColorConvertU32ToFloat4(pixel);
        if (p == Crosshair)
        {
            bool primary = c.x > c.y * 1.5f;
            auto color = primary ? s.accent : s.text;
            if (color == (primary ? defaults[p].accent : defaults[p].text))
                return pixel;
            auto tint = ImGui::ColorConvertU32ToFloat4(color);
            tint.w *= c.w;
            return ImGui::ColorConvertFloat4ToU32(tint);
        }
        // Original panels are dark blue with brighter trim. Preserve their
        // luminance differences, including the two tones in a flag wing.
        bool accent = std::max({ c.x,c.y,c.z }) > .39f;
        if (RoleOf(p) == Role::Left || RoleOf(p) == Role::Right)
            accent = std::max(c.x,c.z) > .25f;
        if (p == Weapons && c.x > .3f && c.x > c.z)
            accent = true;
        const auto color = accent ? s.accent : s.panel;
        if (color == (accent ? defaults[p].accent : defaults[p].panel))
            return pixel;
        auto tint = ImGui::ColorConvertU32ToFloat4(color);
        const float peak = std::max({c.x,c.y,c.z});
        float k = accent ? std::min(1.f,peak*1.12f) : std::clamp(peak*8.f,.6f,1.3f);
        return ImGui::ColorConvertFloat4ToU32({ tint.x*k,tint.y*k,tint.z*k,c.w*tint.w });
    }

    // A narrower reconstruction filter for enlarged bitmap art. Each
    // quarter pixel leans toward its source texel. Weight RGB by coverage
    // so transparent black doesn't darken fine strokes. Never sample an
    // adjacent sprite, even on the seam between the two vitals panels.
    static std::vector<ImU32> Magnify(const std::vector<ImU32>& pixels)
    {
        std::vector<ImU32> result(4*side*side);
        for (const auto& [name,s] : sprites)
            for (int y = s.y; y < s.y+s.h; ++y)
                for (int x = s.x; x < s.x+s.w; ++x)
                {
                    const auto a = pixels[y*side+x];
                    for (int j : {0,1})
                        for (int i : {0,1})
                        {
                            const auto b = pixels[y*side+std::clamp(x+2*i-1,s.x,s.x+s.w-1)];
                            const auto c = pixels[std::clamp(y+2*j-1,s.y,s.y+s.h-1)*side+x];
                            const unsigned wa = 6*(a>>24), wb = b>>24, wc = c>>24;
                            const unsigned sum = wa+wb+wc;
                            if (!sum) continue;
                            auto channel = [&](int k) {
                                return (wa*((a>>k)&255)+wb*((b>>k)&255)+wc*((c>>k)&255)+sum/2)/sum;
                            };
                            result[(2*y+j)*2*side+2*x+i] = IM_COL32(channel(0),channel(8),channel(16),(sum+4)/8);
                        }
                }
        return result;
    }

    static bool StoreAtlas(GLuint& id, int size, const std::vector<ImU32>& pixels)
    {
        if (!id) glGenTextures(1,&id);
        if (!id) return false;
        glBindTexture(GL_TEXTURE_2D,id);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,size,size,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        GLint width = 0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&width);
        return width == size;
    }

    static bool Upload()
    {
        static Layout baked{};
        static Part crestBaked[] = {Count,Count};
        bool changed = !texture;
        bool large = layout[Crosshair].scale > 1;
        for (int i = 0; i < Count; ++i)
        {
            const auto p = Part(i);
            if (Native(p) || (i > Sensor && p != crestOwner[0] && p != crestOwner[1])) continue;
            changed |= layout[i].accent != baked[i].accent || layout[i].panel != baked[i].panel;
            large |= layout[i].scale > 1;
        }
        for (int i : {0,1}) changed |= crestOwner[i] != Count && crestOwner[i] != crestBaked[i];
        changed |= layout[Crosshair].accent != baked[Crosshair].accent ||
            layout[Crosshair].text != baked[Crosshair].text;
        if (!changed && (!large || enlarged))
            return true;
        auto pixels = original;
        for (const auto& [name,s] : sprites)
        {
            if (s.owner == Count)
                continue;
            auto owner = s.owner;
            for (int i : {0,1})
                if (name == crests[i] && crestOwner[i] != Count) owner = crestBaked[i] = crestOwner[i];
            for (int y = s.y; y < s.y+s.h; ++y)
                for (int x = s.x; x < s.x+s.w; ++x)
                    pixels[y*side+x] = Shade(original[y*side+x],owner);
        }
        GLint previous;
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&previous);
        glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
        glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
        glPixelStorei(GL_UNPACK_SKIP_ROWS,0);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);
        glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        const bool ok = !changed || StoreAtlas(texture,side,pixels);
        if (ok && (large || enlarged) && !StoreAtlas(enlarged,2*side,Magnify(pixels)))
        {
            glDeleteTextures(1,&enlarged);
            enlarged = 0;
        }
        glPopClientAttrib();
        glBindTexture(GL_TEXTURE_2D,previous);
        if (!ok)
        {
            Release();
            return false;
        }
        baked = layout;
        return true;
    }

    bool EnsureTexture()
    {
        if (texture)
            return true;
        problem = Upload() ? nullptr : "FieldHUD texture unavailable. Using the script HUD.";
        return !problem;
    }

    bool ReticleAvailable() { return texture && sprites.contains("reticle"); }

    void PaintReticle(Rect box)
    {
        if (!ReticleAvailable()) return;
        const auto& s = sprites.at("reticle");
        ImGui::GetBackgroundDrawList()->AddImage(enlarged && box.size.x > s.w ? enlarged : texture,box.pos,
            {box.pos.x+box.size.x,box.pos.y+box.size.y},{s.x/float(side),s.y/float(side)},
            {(s.x+s.w)/float(side),(s.y+s.h)/float(side)});
    }

    void PaintMap(Rect box, ImTextureID image, float sourceWidth, bool square)
    {
        // The mission texture ends at its world bounds. The compass and
        // stencil extend farther, so fill the dial behind the terrain.
        auto* dl = ImGui::GetBackgroundDrawList();
        const auto& s = layout[Map];
        const ImVec2 center{box.pos.x+box.size.x*.5f,box.pos.y+box.size.y*.5f};
        const float scale = box.size.x/sourceWidth;
        const float r = std::max(1.f,box.size.x*.5f-8.f*scale);
        const ImVec2 lo{center.x-r,center.y-r}, hi{center.x+r,center.y+r};
        if (square) dl->AddRectFilled(lo,hi,s.panel);
        else dl->AddCircleFilled(center,r,s.panel);
        const auto grid = IM_COL32(98,180,206,(s.panel>>24)/5);
        for (int i=-5;i<=5;++i)
        {
            float offset = r*i/6.f;
            float half = square ? r : sqrtf(r*r-offset*offset);
            dl->AddLine({center.x-half,center.y+offset},{center.x+half,center.y+offset},grid);
            dl->AddLine({center.x+offset,center.y-half},{center.x+offset,center.y+half},grid);
        }
        if (image)
            dl->AddImage(image,box.pos,{box.pos.x+box.size.x,box.pos.y+box.size.y},{0,1},{1,0},s.accent);
        if (square) dl->AddRect(lo,hi,s.text,0,0,std::max(1.f,scale));
        else dl->AddCircle(center,r,s.text,0,std::max(1.f,scale));
    }

    void PaintSensor(Rect box, int signal)
    {
        // The stock ping sprites use the same red at every alert level.
        // The low, medium and high frames expand the waves around the mast.
        const auto& s = layout[Sensor];
        auto* dl = ImGui::GetBackgroundDrawList();
        const float k = box.size.x / sensorWidth;
        auto pt = [&](float x,float y) {
            return ImVec2{box.pos.x+x*k,box.pos.y+y*box.size.y/sensorHeight};
        };
        const ImU32 alert = signal > 0 ? IM_COL32(255,0,0,255) : s.accent;
        const ImVec2 panel[] = {pt(0,8),pt(8,0),pt(38,0),pt(38,24),pt(30,32),pt(0,32)};
        dl->AddConvexPolyFilled(panel,6,s.panel);
        dl->AddPolyline(panel,6,signal == 4 ? alert : s.text,ImDrawFlags_Closed,std::max(1.f,k));
        const auto center = pt(19,14);
        dl->AddCircleFilled(center,2.7f*k,alert);
        dl->AddTriangleFilled(pt(19,15),pt(22,25),pt(16,25),alert);
        const int waves = signal == 0 ? 2 : std::min(2,signal-1);
        for (int i = 0; i < waves; ++i)
            for (float a : {0.f,3.14159265f})
            {
                dl->PathArcTo(center,k*(6.5f+4.5f*i),a-.78f,a+.78f,10);
                dl->PathStroke(alert,0,std::max(1.f,2.f*k));
            }
    }

    struct Canvas
    {
        Part p;
        Rect box = Bounds(p);
        float scale = box.size.x / PanelSize(p).x;
        ImU32 text = layout[p].text;
        ImDrawList* draw = ImGui::GetBackgroundDrawList();

        ImVec2 At(float x, float y) const { return {box.pos.x+roundf(x*scale),box.pos.y+roundf(y*scale)}; }

        void Icon(const std::string& name, float x, float y, ImU32 color = IM_COL32_WHITE, float fraction = 1)
        {
            auto it = sprites.find(name);
            if (it == sprites.end() || fraction <= 0)
                return;
            auto& s = it->second;
            float w = s.w*std::min(1.f,fraction);
            draw->AddImage(enlarged && scale > 1 ? enlarged : texture,At(x,y),At(x+w,y+s.h),{s.x/float(side),s.y/float(side)},
                {(s.x+w)/side,(s.y+s.h)/float(side)},color);
        }

        void Number(std::string value, float center, float y, ImU32 text)
        {
            bool score = RoleOf(p) == Role::Left || RoleOf(p) == Role::Right;
            const char* prefix = score ? "score" : p == Clock ? "time" : "n";
            float w = score ? 17.f : p == Clock ? 14.f : 11.f;
            float x = center - floorf((value.size()*w-(p == Clock ? 6 : 0))/2);
            for (char c : value)
            {
                if (c == '-') draw->AddRectFilled(At(x+3,y+13),At(x+w-3,y+16),text);
                else Icon(c == ':' ? "colon" : std::string(prefix)+c,x,y,text);
                x += c == ':' ? 8 : w;
            }
        }

        void Number(std::string value, float center, float y) { Number(std::move(value),center,y,text); }

        static ImU32 Fade(ImU32 color, float k)
        {
            return (color & 0xffffff) | (ImU32((color>>24)*k) << 24);
        }

        void Poly(ImU32 color, std::initializer_list<ImVec2> points, bool mirror = false)
        {
            ImVec2 at[8];
            int n = 0;
            for (auto q : points) at[n++] = At(mirror ? PanelSize(p).x-q.x : q.x,q.y);
            if (mirror) std::reverse(at,at+n);
            draw->AddConvexPolyFilled(at,n,color);
        }

        // One emblem per mode, in the place and color of the CTF pennant.
        void Emblem(match::Mode mode, bool mirror)
        {
            const auto color = layout[p].accent;
            const auto hole = Fade(layout[p].panel,1);
            auto spot = [&](float x, float y) { return At(mirror ? 134-x : x,y); };
            switch (mode)
            {
            case match::CaptureHold: // tower
                for (float x : {30.f,37.f,44.f}) Poly(color,{{x,8},{x+5,8},{x+5,12},{x,12}},mirror);
                Poly(color,{{30,12},{49,12},{46,16},{33,16}},mirror);
                Poly(color,{{35,16},{44,16},{47,28},{32,28}},mirror);
                break;
            case match::DefendDestroy: // target
                draw->AddCircle(spot(40,18),8*scale,color,24,2.5f*scale);
                draw->AddCircleFilled(spot(40,18),2.5f*scale,color);
                for (auto [x,y] : {ImVec2{40,7},{40,25}}) Poly(color,{{x-1,y},{x+1,y},{x+1,y+4},{x-1,y+4}},mirror);
                for (auto [x,y] : {ImVec2{29,18},{47,18}}) Poly(color,{{x,y-1},{x+4,y-1},{x+4,y+1},{x,y+1}},mirror);
                break;
            case match::FindRetrieve: // artifact
                Poly(color,{{34,8},{46,8},{51,15},{29,15}},mirror);
                Poly(color,{{29,16.5f},{51,16.5f},{40,29}},mirror);
                break;
            case match::Deathmatch: // skull
                draw->AddCircleFilled(spot(40,16),8.5f*scale,color,24);
                Poly(color,{{35,22},{45,22},{45,28},{35,28}},mirror);
                for (float x : {36.5f,43.5f}) draw->AddCircleFilled(spot(x,16.5f),2.3f*scale,hole);
                for (float x : {38.f,41.f}) Poly(hole,{{x,25},{x+1,25},{x+1,28},{x,28}},mirror);
                break;
            case match::TeamDeathmatch: // squad
                for (float x : {34.f,46.f})
                {
                    draw->AddCircleFilled(spot(x,12),3.6f*scale,color);
                    Poly(color,{{x-3,17},{x+3,17},{x+5,28},{x-5,28}},mirror);
                }
                break;
            default: break;
            }
        }

        // Shorten a label that doesn't fit, rather than squeezing it.
        void Label(std::string_view text, float x, float y, float height, float width, ImU32 color, int align = 0)
        {
            const float font = height*scale;
            auto* face = LabelFace(font);
            auto span = [&](std::string_view s) { return face->CalcTextSizeA(font,FLT_MAX,0,s.data(),s.data()+s.size()).x; };
            float w = span(text), dots = 0;
            if (w > width*scale)
            {
                dots = span("..");
                while (!text.empty() && (w = span(text)+dots) > width*scale) text.remove_suffix(1);
            }
            auto at = At(x,y);
            at.x += align == 0 ? 0 : align == 1 ? floorf((width*scale-w)/2) : floorf(width*scale-w);
            draw->AddText(face,font,at,color,text.data(),text.data()+text.size());
            if (dots) draw->AddText(face,font,{at.x+w-dots,at.y},color,"..");
        }

        void Tables(const Board& b)
        {
            const auto& s = layout[p];
            static const ImU32 others[] = { IM_COL32(255,135,108,255), IM_COL32(255,207,105,255),
                IM_COL32(122,245,189,255), IM_COL32(190,160,255,255) };
            const ImU32 slate = IM_COL32(134,156,172,255), gold = IM_COL32(255,207,105,255);
            auto shade = [&](int tone) {
                return tone == 0 ? s.accent : tone > 0 ? others[(tone-1)%4] : tone == Cell::Loose ? gold : slate;
            };
            const auto size = PanelSize(p);
            const bool wide = b.table && b.cells.size() <= 4;
            const bool single = wide || p == RabbitBoard;
            const int across = single ? 1 : 2;
            const float row = 17, width = (size.x-12-(across-1)*4)/across;

            // Each target list keeps to its own side. Everything else fills
            // the rows in order.
            int used[2] = {}, rows = 0;
            const int most = int((size.y-16-(b.hint.empty() ? 2 : 15))/row);
            struct Place { const Cell* cell; int column, row; };
            std::array<Place,match::lines> places;
            int n = 0, hidden = 0;
            for (const auto& c : b.cells)
            {
                const int column = single ? 0 : c.column >= 0 ? c.column : used[1] < used[0];
                if (used[column] >= most || n == int(places.size())) { ++hidden; continue; }
                places[n++] = {&c,column,used[column]++};
            }
            rows = std::max(used[0],used[1]);
            std::string_view hint = b.hint;
            char more[96];
            if (hidden)
            {
                std::snprintf(more,sizeof(more),"+%d more   %s",hidden,b.hint.c_str());
                hint = match::Trim(more);
            }
            const float h = 16+rows*row+(hint.empty() ? 2 : 15);
            // Hug the nearer screen edge when there are fewer rows.
            if (box.pos.y+box.size.y/2 > ImGui::GetIO().DisplaySize.y/2)
                box.pos.y += box.size.y-roundf(h*scale);

            Poly(s.panel,{{0,0},{size.x,0},{size.x-5,h-5},{size.x-10,h},{10,h},{5,h-5}});
            Poly(s.accent,{{0,0},{size.x,0},{size.x-.5f,1.5f},{.5f,1.5f}});
            const float note = b.note.empty() ? 0 : size.x*.38f;
            Label(b.title,9,2,13,size.x-18-note,s.accent);
            if (note) Label(b.note,size.x-9-note,2,13,note,slate,2);
            for (int i = 0; i < n; ++i)
            {
                const auto& c = *places[i].cell;
                const float x = 6+places[i].column*(width+4), y = 16+places[i].row*row;
                const auto color = shade(c.tone);
                const auto ink = c.out ? Fade(s.text,.45f) : c.tone == Cell::Unsure ? slate : s.text;
                Poly(Fade(color,c.out ? .07f : c.own ? .30f : .16f),{{x,y},{x+width,y},{x+width,y+row-1},{x,y+row-1}});
                // A solid edge is held. A carried one is still on the move.
                if (c.moving || c.tone == Cell::Open)
                    for (float part : {0.f,6.f,12.f}) Poly(color,{{x,y+part},{x+3,y+part},{x+3,y+part+3},{x,y+part+3}});
                else if (!c.out) Poly(color,{{x,y},{x+3,y},{x+3,y+row-1},{x,y+row-1}});
                if (wide)
                {
                    Label(c.name,x+8,y+1,14,width*.48f,ink);
                    Label(c.note,x+width*.53f,y+1,13,width*.28f,c.loose ? gold : slate);
                    Label(c.value,x+width*.8f,y+1,14,width*.2f-5,c.dim ? Fade(s.text,.5f) : s.text,2);
                    continue;
                }
                // A value takes the room it needs, up to half of the cell.
                const float font = 12*scale;
                const float value = c.value.empty() ? 0 :
                    std::min(width*.5f,LabelFace(font)->CalcTextSizeA(font,FLT_MAX,0,c.value.c_str()).x/scale+3);
                Label(c.name,x+8,y+1,14,width-13-value,ink);
                if (value) Label(c.value,x+width-5-value,y+2,12,value,c.tone == Cell::Open ? slate : color,2);
                if (c.out)
                {
                    const float font = 14*scale;
                    const float w = std::min((width-13)*scale,LabelFace(font)->CalcTextSizeA(font,FLT_MAX,0,c.name.c_str()).x);
                    const auto at = At(x+8,y+9);
                    draw->AddLine(at,{at.x+w,at.y},Fade(color,.9f),std::max(1.f,scale));
                }
            }
            if (!hint.empty()) Label(hint,10,h-14,12,size.x-20,slate,1);
        }

        void Wing(match::Mode mode, int score, bool dim, const std::string& status)
        {
            bool ours = RoleOf(p) == Role::Left;
            if (p == Friendly || p == Enemy)
                Icon(ours ? "winga" : "wingb",0,0);
            else if (sprites.contains(crests[!ours]))
            {
                Icon(crests[!ours],0,0);
                Emblem(mode,!ours);
            }
            else Icon(ours ? "winga" : "wingb",0,0);
            Number(score < 0 ? "--" : std::to_string(score),ours ? 92.f : 42.f,4,dim ? Fade(text,.5f) : text);
            float cx = ours ? 80.f : 54.f;
            if (status.size() < 2 || status[0] == 'H')
                Icon("home",cx-42,37,text);
            else
            {
                auto str = status.c_str()+1;
                float font = 15*scale;
                auto* face = LabelFace(font);
                float width = face->CalcTextSizeA(font,FLT_MAX,0,str).x;
                if (width > 84*scale)
                    font *= 84*scale/width;
                auto at = At(cx,45);
                at.y -= floorf(font/2);
                at.x -= floorf(std::min(width,84*scale)/2);
                draw->AddText(face,font,at,status[0] == 'D' ? layout[p].accent : text,str);
            }
        }
    };

    void Paint(bool editing, const Frame& f)
    {
        const Part wings[] = {PartOf(f.mode,Role::Left),PartOf(f.mode,Role::Right)};
        for (int i : {0,1}) crestOwner[i] = wings[i] > Sensor ? wings[i] : Count;
        if (!Upload())
            return;
        for (Part p : { Health, Energy })
        {
            Canvas c{p};
            int value = p == Health ? f.health : f.energy;
            c.Icon(p == Health ? "upper" : "lower",0,0);
            c.Icon(p == Energy ? "jet" : value <= 25 ? "critical" : "armor",35,p == Health ? 12.f : 11.f,
                IM_COL32_WHITE,value*.01f);
            c.Number(std::to_string(value),190,p == Health ? 8.f : 7.f);
        }
        Canvas rack{Weapons}, items{Items};
        const Weapon examples[] = { {"grenade",8,false},{"chaingun",100,false},{"disc",15,true} };
        bool preview = editing && !f.rows;
        for (int i = 0; i < (preview ? 3 : f.rows); ++i)
        {
            auto& row = preview ? examples[i] : f.weapons[i];
            float y = 152.f - i*38;
            rack.Icon(row.active ? "selected" : "slot",0,y);
            bool repair = row.icon == "repair";
            rack.Icon(row.icon,repair ? 93.f : 79.f,y+(repair ? 7 : 2));
            if (row.ammo < 0)
                rack.Icon("unlimited",29,y+15,rack.text);
            else
                rack.Number(std::to_string(row.ammo),35,y+9);
        }
        items.Icon("items",0,0);
        const char* icons[] = {"repkit","beacon","gren"};
        for (int i = 0; i < 3; ++i)
        {
            items.Icon(icons[i],2.f+i*52,5);
            items.Number(std::to_string(f.items[i]),39.f+i*52,9);
        }
        // Match the script HUD. Each wing overlaps the clock's outer lip
        // by seven pixels at the default alignment.
        Canvas clock{Clock};
        clock.Icon("chrono",0,0);
        for (int i : {0,1})
            if (wings[i] != Count) Canvas{wings[i]}.Wing(f.mode,f.scores[i],f.dim[i],f.status[i]);
        clock.Number(f.clock,56,6);
        if (const Part board = PartOf(f.mode,Role::Board); board != Count) Canvas{board}.Tables(f.board);
    }
}
