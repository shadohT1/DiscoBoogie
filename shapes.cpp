#include "shapes.hpp"
#include <Windows.h>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <plog/Log.h>
#include "Detours/src/detours.h"
#include "opengl.hpp"

namespace shapes
{
	// The game's own function that draws one part of a model, once animation has put the part in place.
	// It's a member function (__thiscall), which a plain function can only stand in for as __fastcall: "this" comes
	// first and the second argument is unused.
	typedef void(__fastcall* RenderPart)(const void* part, void* unused, const void* model, void* renderContext);
	static RenderPart originalRenderPart{ nullptr };

	// The parts drawn since the last frame, by file name.
	static std::map<std::string, std::set<std::string>> drawnParts;

	template <typename T>
	static T Read(const void* object, size_t offset)
	{
		return *reinterpret_cast<const T*>(static_cast<const char*>(object) + offset);
	}

	// Returns false if the part is hidden or has no names. (No C++ objects in here: __try doesn't allow them.)
	static bool ReadNames(const void* part, const void* model, char (&fileName)[64], char (&partName)[25])
	{
		__try
		{
			const void* file = Read<const void*>(model, 0x94); // null for debris
			const void* shape = Read<const void*>(model, 0x88);
			const int nameIndex = Read<short>(Read<const void*>(part, 0xC), 0);
			if (!Read<bool>(part, 0x18) || !file || nameIndex < 0 || nameIndex >= Read<int>(shape, 0xA4))
			{
				return false;
			}
			snprintf(fileName, sizeof(fileName), "%s", Read<const char*>(file, 0x28));
			snprintf(partName, sizeof(partName), "%.24s", Read<const char*>(shape, 0xB4) + nameIndex * 24);
			return fileName[0] != '\0';
		}
		__except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
		{
			return false;
		}
	}

	static void __fastcall RenderPartHook(const void* part, void* unused, const void* model, void* renderContext)
	{
		char fileName[64];
		char partName[25];
		if (opengl::showImGuiMenu && ReadNames(part, model, fileName, partName))
		{
			drawnParts[fileName].insert(partName);
		}
		originalRenderPart(part, unused, model, renderContext);
	}

	void AttachHook(void)
	{
		// Other versions have different code at this address, so compare the function's first instructions:
		// sub esp, 0C0h; cmp byte ptr [ecx+18h], 0; mov [esp+4Ch], ecx
		static const unsigned char expected[]{ 0x81, 0xEC, 0xC0, 0, 0, 0, 0x80, 0x79, 0x18, 0, 0x89, 0x4C, 0x24, 0x4C };
		void* const address = reinterpret_cast<void*>(0x00595810);
		void* const gameBase = reinterpret_cast<void*>(0x00400000);

		MEMORY_BASIC_INFORMATION memory{};
		VirtualQuery(address, &memory, sizeof(memory));
		if (memory.Type != MEM_IMAGE || memory.AllocationBase != gameBase || memcmp(address, expected, sizeof(expected)) != 0)
		{
			PLOG_WARNING << "Not Tribes 1.40 or 1.41, so the list of models stays empty";
			return;
		}
		originalRenderPart = reinterpret_cast<RenderPart>(address);
		DetourAttach(&(PVOID&)originalRenderPart, RenderPartHook);
	}

	void DrawWindow(void)
	{
		// Below the other windows, down to the bottom of the screen.
		ImGui::SetNextWindowPos(ImVec2(60, 240), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowSize(ImVec2(260, ImGui::GetIO().DisplaySize.y - 260), ImGuiCond_FirstUseEver);
		ImGui::Begin("Models on screen");
		if (!originalRenderPart)
		{
			ImGui::TextUnformatted("Needs Tribes 1.40 or 1.41.");
		}
		for (const auto& [fileName, partNames] : drawnParts)
		{
			if (ImGui::CollapsingHeader(fileName.c_str()))
			{
				for (const auto& partName : partNames)
				{
					ImGui::TextUnformatted(partName.c_str());
				}
			}
		}
		ImGui::End();
		drawnParts.clear();
	}
}
