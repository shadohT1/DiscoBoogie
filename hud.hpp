#pragma once

namespace hud
{
    // All entry points run on the game / GL thread.
    bool BeginFrame(bool menu);
    void LoadFonts();
    void PushMenuStyle();
    void PopMenuStyle();
    enum class Page { Replacements, Editor, Scene };
    Page MenuTabs(Page current);
    void RowLabel(const char* text, float width, bool changed = false);
    bool Choice(const char* text, bool selected, float width);
    void SectionHeader(const char* brand, const char* title, const char* status, bool changed = false);
    bool PrimaryButton(const char* label, float width);
    void Editor();
    void Draw();
    void Release();
}
