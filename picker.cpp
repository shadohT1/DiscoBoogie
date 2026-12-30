#define NOMINMAX
#include "picker.hpp"
#include "hud.hpp"
#include "shapes.hpp"
#include <algorithm>

namespace picker
{
	namespace fs = std::filesystem;
	// Friendly labels follow the DBAll displays. Discovery, rather than this table,
	// decides which replacements are available, including models added later.
	enum Group { Players, Weapons, Ammo, Packs, Deployables, Shots, Base, Turrets, Vehicles, Doors, Lifts, Nature, Other, GroupCount };
	static constexpr const char* groups[GroupCount] = {
		"Players", "Weapons", "Ammo & pickups", "Packs", "Deployables", "Projectiles",
		"Base equipment", "Turrets", "Vehicles", "Doors", "Lifts", "Nature", "Other"
	};
	struct Item { const char* shape; const char* label; Group group; };
	static constexpr Item catalog[] = {
		{ "larmor", "Light male", Players }, { "lfemale", "Light female", Players },
		{ "marmor", "Medium male", Players }, { "mfemale", "Medium female", Players }, { "harmor", "Heavy", Players },
		{ "disc", "Disc launcher", Weapons }, { "chaingun", "Chaingun", Weapons },
		{ "plasma", "Plasma gun", Weapons }, { "grenadeL", "Grenade launcher", Weapons },
		{ "mortargun", "Mortar gun", Weapons }, { "sniper", "Laser rifle", Weapons },
		{ "energygun", "Blaster", Weapons }, { "shotgun", "Energy rifle", Weapons },
		{ "paintgun", "Targeting laser", Weapons }, { "repairgun", "Repair gun", Weapons },
		{ "discammo", "Discs", Ammo }, { "ammo1", "Bullets", Ammo }, { "plasammo", "Plasma cells", Ammo },
		{ "grenammo", "Grenades", Ammo }, { "mortarammo", "Mortar shells", Ammo }, { "mineammo", "Mine pack", Ammo },
		{ "armorkit", "Repair kit", Ammo }, { "armorpatch", "Repair patch", Ammo }, { "force", "Force beacon", Ammo },
		{ "jetpack", "Energy pack", Packs }, { "shieldpack", "Shield pack", Packs }, { "ammopack", "Ammo pack", Packs },
		{ "armorpack", "Repair pack", Packs }, { "sensorjampack", "Jammer pack", Packs },
		{ "camera", "Camera", Deployables }, { "sensor_small", "Motion sensor", Deployables },
		{ "radar_small", "Pulse sensor", Deployables }, { "sensor_jammer", "Jammer", Deployables },
		{ "remoteturret", "Remote turret", Deployables }, { "ammounit_remote", "Remote ammo", Deployables },
		{ "invent_remote", "Remote inventory", Deployables }, { "mine", "Mine", Deployables },
		{ "grenade", "Grenade", Shots }, { "discb", "Flying disc", Shots },
		{ "mortar", "Mortar shell", Shots }, { "rocket", "Rocket", Shots },
		{ "cmdpnl", "Command panel", Base }, { "inventory_sta", "Inventory station", Base },
		{ "ammounit", "Ammo station", Base }, { "flagstand", "Flag stand", Base },
		{ "tower", "Tower switch", Base }, { "magcargo", "Cargo crate", Base }, { "liqcyl", "Liquid barrel", Base },
		{ "generator", "Generator", Base }, { "generator_p", "Portable generator", Base }, { "solar_med", "Solar panel", Base },
		{ "radar", "Large radar", Base }, { "sensor_pulse_med", "Medium sensor", Base },
		{ "anten_small", "Small antenna", Base }, { "anten_med", "Medium antenna", Base },
		{ "anten_lrg", "Large antenna", Base }, { "anten_rod", "Rod antenna", Base }, { "anten_lava", "Array antenna", Base },
		{ "indoorgun", "Indoor gun", Turrets }, { "chainturret", "ELF turret", Turrets },
		{ "mortar_turret", "Mortar turret", Turrets }, { "hellfiregun", "Plasma turret", Turrets },
		{ "missileturret", "Missile turret", Turrets }, { "flyer", "Scout", Vehicles },
		{ "hover_apc_sml", "Light carrier", Vehicles }, { "hover_apc", "Heavy carrier", Vehicles },
		{ "vehi_pur_pnl", "Vehicle console", Vehicles }, { "vehi_pur_poles", "Vehicle pad", Vehicles },
		{ "plant1", "Foxtail", Nature }, { "plant2", "Bindweed", Nature },
		{ "tree1", "Leeward tree", Nature }, { "tree2", "Quill tree", Nature },
		{ "cactus1", "San Pedro cactus", Nature }, { "cactus2", "Barrel cactus", Nature }, { "cactus3", "Ocotillo cactus", Nature },
		{ "steamvent_grass", "Grass vent 1", Nature }, { "steamvent2_grass", "Grass vent 2", Nature },
		{ "steamvent_mud", "Mud vent 1", Nature }, { "steamvent2_mud", "Mud vent 2", Nature }
	};

	struct Slot
	{
		std::string shape, label;
		Group group;
		std::string installed{ "Installed" };
		std::vector<std::string> files;
		std::vector<std::string> pictures;
		// Zero selects the usual replacement. One forces the original DTS.
		int selected{ 0 }, active{ 0 }, saved{ 0 };
		bool savedUnavailable{ false };
		std::shared_ptr<model::CustomModel> replacement;
		std::string error;

		bool Changed() const { return !savedUnavailable && selected != saved; }
		const char* Section() const { return group == Players ? "Players" : "Models"; }
		fs::path Folder() const { return fs::path(group == Players ? "players" : "variants") / shape; }
	};
	static std::vector<Slot> slots;
	static int counts[GroupCount]{};
	static std::string settings;
	static std::string message;
	static bool pending{ false };

	const std::shared_ptr<model::CustomModel>* Override(const std::string& stem)
	{
		for (const auto& slot : slots)
			if (slot.active != 0 && _stricmp(slot.shape.c_str(), stem.c_str()) == 0)
				return &slot.replacement;
		return nullptr;
	}

	static void Discover()
	{
		const auto root = model::GetReplacementsFolder();
		settings = (root / "player-models.ini").string();
		const auto labels = (root / "players" / "defaults.ini").string();
		for (const auto& item : catalog)
			if (item.group == Players)
				slots.push_back({ item.shape, item.label, Players });

		for (const auto& file : model::customModels)
		{
			if (file->m_ObjectPieces.empty())
				continue;
			const auto stem = fs::path(file->m_FileName).stem().string();
			const auto same = [&](const auto& slot) { return _stricmp(slot.shape.c_str(), stem.c_str()) == 0; };
			if (std::any_of(slots.begin(), slots.end(), same))
				continue;
			Slot slot{ stem, stem, Other };
			for (const auto& item : catalog)
			{
				if (_stricmp(item.shape, stem.c_str()) == 0)
				{
					slot.label = item.label;
					slot.group = item.group;
					break;
				}
			}
			if (!_strnicmp(stem.c_str(), "door", 4) || !_strnicmp(stem.c_str(), "newdoor", 7))
				slot.group = Doors;
			if (!_strnicmp(stem.c_str(), "elevator", 8))
				slot.group = Lifts;
			slots.push_back(std::move(slot));
		}

		for (auto& slot : slots)
		{
			++counts[slot.group];
			char name[MAX_PATH]{};
			if (slot.group == Players)
			{
				GetPrivateProfileStringA("Installed", slot.shape.c_str(), "", name, sizeof(name), labels.c_str());
				if (name[0])
					slot.installed += std::string(" - ") + name;
			}
			std::error_code ec;
			fs::directory_iterator entry{ root / slot.Folder(), ec };
			for (; !ec && entry != fs::directory_iterator{}; entry.increment(ec))
			{
				const auto& path = entry->path();
				if (!entry->is_regular_file(ec))
					continue;
				try
				{
					const auto ext = path.extension().wstring();
					if (!_wcsicmp(ext.c_str(), L".glb") || !_wcsicmp(ext.c_str(), L".gltf"))
						slot.files.push_back(path.filename().string());
					else if (!_wcsicmp(ext.c_str(), L".png") || !_wcsicmp(ext.c_str(), L".jpg"))
						slot.pictures.push_back(path.string());
				}
				catch (const std::system_error&) {} // outside the game's code page
			}
			std::sort(slot.files.begin(), slot.files.end());
			GetPrivateProfileStringA(slot.Section(), slot.shape.c_str(), "", name, sizeof(name), settings.c_str());
			if (!name[0])
				continue;
			if (_stricmp(name, "stock") == 0)
				slot.selected = 1;
			else
			{
				auto found = std::find_if(slot.files.begin(), slot.files.end(),
					[&](const auto& file) { return _stricmp(file.c_str(), name) == 0; });
				if (found != slot.files.end())
					slot.selected = 2 + static_cast<int>(found - slot.files.begin());
				else
					slot.error = "Saved file missing";
			}
			// Preserve a missing preference when saving unrelated changes. An explicit
			// choice or reset on this row can still replace it.
			slot.savedUnavailable = !slot.error.empty();
			slot.saved = slot.savedUnavailable ? -1 : slot.selected;
			pending |= slot.selected != 0;
		}
	}

	// Load just one fit at a time in the 32-bit game. The worker owns the new model until
	// it exits. Only the render thread changes the live matches or touches OpenGL.
	struct Load
	{
		Slot* slot;
		int choice;
		std::string path;
		std::shared_ptr<model::CustomModel> result;
	};
	static Load load{};
	static HANDLE worker{};

	static DWORD WINAPI Prepare(void*)
	{
		try
		{
			auto file = std::make_shared<model::CustomModel>(load.path);
			if (!file->m_SucessfullyLoadedModel || file->m_ObjectPieces.empty() ||
				(load.slot->group == Players && !file->m_Bends))
				return 1;
			model::AddSkins(*file, load.slot->pictures);
			for (auto& piece : file->m_Pieces)
				for (auto& texture : piece.m_Textures)
					texture.Compress();
			load.result = std::move(file);
			return 0;
		}
		catch (const std::exception&) { return 1; }
	}

	static void Apply(Slot& slot, std::shared_ptr<model::CustomModel> next)
	{
		shapes::ForgetShape(slot.shape);
		if (slot.replacement)
			opengl::ReleaseBuffers(*slot.replacement);
		slot.replacement = std::move(next);
		slot.active = slot.selected;
	}

	void Update()
	{
		static const bool discovered = (Discover(), true);
		if (!pending && !worker)
			return;
		if (worker && WaitForSingleObject(worker, 0) == WAIT_OBJECT_0)
		{
			CloseHandle(worker);
			worker = nullptr;
			auto& slot = *load.slot;
			if (slot.selected == load.choice)
			{
				if (load.result)
					Apply(slot, std::move(load.result));
				else
				{
					slot.error = "Could not load " + slot.files[load.choice - 2];
					slot.savedUnavailable = slot.selected == slot.saved;
					slot.selected = slot.active;
				}
			}
			load = {};
		}
		pending = false;
		for (auto& slot : slots)
		{
			if (slot.selected == slot.active)
				continue;
			if (slot.selected < 2)
				Apply(slot, nullptr);
			else if (!worker)
			{
				load = { &slot, slot.selected, (slot.Folder() / slot.files[slot.selected - 2]).string() };
				worker = CreateThread(nullptr, 0, Prepare, nullptr, 0, nullptr);
				if (!worker)
				{
					slot.error = "Could not start loader";
					slot.savedUnavailable = slot.selected == slot.saved;
					slot.selected = slot.active;
				}
			}
		}
	}

	void ReleaseBuffers()
	{
		for (auto& slot : slots)
			if (slot.replacement)
				opengl::ReleaseBuffers(*slot.replacement);
	}

	static std::string Label(const Slot& slot, int choice)
	{
		if (choice == 0) return slot.installed;
		if (choice == 1) return "Stock Tribes";
		return fs::path(slot.files[choice - 2]).stem().string();
	}

	static void Choose(Slot& slot, int choice)
	{
		slot.error.clear();
		slot.savedUnavailable = false;
		slot.selected = choice;
		pending = true;
		message.clear();
	}

	static void DrawRow(Slot& slot, bool armorList)
	{
		ImGui::PushID(slot.shape.c_str());
		const auto text = slot.label + (slot.selected != slot.active ? "..." : slot.Changed() ? " *" : "");
		const float column = floorf(ImGui::GetContentRegionAvail().x * (armorList ? .30f : .40f));
		hud::RowLabel(text.c_str(),column-8,slot.Changed());
		ImGui::SetItemTooltip("%s\n%s.dts", slot.label.c_str(), slot.shape.c_str());
		ImGui::SameLine(column);
		if (slot.files.empty() && slot.group != Players)
		{
			const float half = floorf((ImGui::GetContentRegionAvail().x-2)*.5f);
			if (hud::Choice("Installed",slot.selected == 0,half))
				Choose(slot, 0);
			ImGui::SameLine(0,2);
			if (hud::Choice("Stock",slot.selected == 1,-1))
				Choose(slot, 1);
		}
		else
		{
			const int count = static_cast<int>(slot.files.size()) + 2;
			if (ImGui::ArrowButton("Previous", ImGuiDir_Left))
				Choose(slot, (slot.selected + count - 1) % count);
			ImGui::SameLine();
			ImGui::SetNextItemWidth(-ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x);
			if (ImGui::BeginCombo("##model", Label(slot, slot.selected).c_str(), ImGuiComboFlags_HeightLarge))
			{
				for (int i = 0; i < count; ++i)
				{
					ImGui::PushID(i);
					const bool selected = i == slot.selected;
					if (ImGui::Selectable(Label(slot, i).c_str(), selected))
						Choose(slot, i);
					if (selected)
						ImGui::SetItemDefaultFocus();
					ImGui::PopID();
				}
				ImGui::EndCombo();
			}
			ImGui::SameLine();
			if (ImGui::ArrowButton("Next", ImGuiDir_Right))
				Choose(slot, (slot.selected + 1) % count);
		}
		if (!slot.error.empty())
		{
			ImGui::PushStyleColor(ImGuiCol_Text,IM_COL32(255,135,108,255));
			ImGui::TextWrapped("%s",slot.error.c_str());
			ImGui::PopStyleColor();
		}
		ImGui::PopID();
	}

	static void Save()
	{
		bool saved = true;
		for (auto& slot : slots)
		{
			if (!slot.Changed())
				continue;
			const char* value = slot.active == 0 ? nullptr : slot.active == 1 ? "stock" : slot.files[slot.active - 2].c_str();
			if (WritePrivateProfileStringA(slot.Section(), slot.shape.c_str(), value, settings.c_str()))
				slot.saved = slot.active;
			else
				saved = false;
		}
		message = saved ? "Saved" : "Save failed";
	}

	static bool Contains(const std::string& value, const char* search)
	{
		for (const char* p = value.c_str(); *p; ++p)
			if (!_strnicmp(p, search, strlen(search)))
				return true;
		return false;
	}

	void DrawPicker()
	{
		static int group = Players;
		static char search[64]{};
		const auto dirty = std::count_if(slots.begin(), slots.end(), [](const Slot& s) { return s.Changed(); });
		const bool loading = std::any_of(slots.begin(), slots.end(), [](const Slot& s) { return s.selected != s.active; });
		const std::string status = loading ? "Loading..." : !message.empty() ? message :
			dirty ? std::to_string(dirty)+" unsaved" : "Ready";
		const auto errors = std::count_if(slots.begin(),slots.end(),[](const Slot& s) { return !s.error.empty(); });
		const auto summary = errors && !dirty && !loading && message.empty() ?
			std::to_string(errors)+" unavailable" : status;
		hud::SectionHeader("MODELS",search[0] ? "Search results" : groups[group],summary.c_str(),
			dirty || loading || errors || message == "Save failed");
		bool changed = false;
		ImGui::SetNextItemWidth(153);
		if (ImGui::BeginCombo("##category", search[0] ? "All categories" : groups[group], ImGuiComboFlags_HeightLarge))
		{
			for (int i = 0; i < GroupCount; ++i)
			{
				if (!counts[i])
					continue;
				const auto title = std::string(groups[i]) + " (" + std::to_string(counts[i]) + ")";
				if (ImGui::Selectable(title.c_str(), !search[0] && group == i))
				{
					group = i;
					search[0] = 0;
					changed = true;
				}
			}
			ImGui::EndCombo();
		}
		ImGui::SameLine();
		ImGui::SetNextItemWidth(search[0] ? -30.f : -1.f);
		changed |= ImGui::InputTextWithHint("##filter", "Search all models", search, sizeof(search), ImGuiInputTextFlags_EscapeClearsAll);
		if (search[0])
		{
			ImGui::SameLine();
			if (ImGui::Button("X"))
			{
				search[0] = 0;
				changed = true;
			}
			ImGui::SetItemTooltip("Clear search");
		}
		const auto matches = [&](const Slot& slot) {
			return search[0] ? Contains(slot.label, search) || Contains(slot.shape, search) : slot.group == group;
		};

		ImGui::Separator();
		int shown = 0;
		if (ImGui::BeginChild("##choices", { 0, -ImGui::GetFrameHeightWithSpacing() - 6 }))
		{
			if (changed)
				ImGui::SetScrollY(0);
			for (auto& slot : slots)
			{
				if (matches(slot))
				{
					DrawRow(slot,!search[0] && group == Players);
					++shown;
				}
			}
			if (!shown)
				ImGui::TextDisabled(search[0] ? "No matches. Try a model name or filename." : "No models installed in this category.");
		}
		ImGui::EndChild();
		ImGui::Separator();

		ImGui::BeginDisabled(loading);
		if (hud::PrimaryButton("Save choices",124))
			Save();
		ImGui::SetItemTooltip("Save changes across all categories");
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(!shown);
		if (ImGui::Button(search[0] ? "Reset results" : "Reset group"))
			for (auto& slot : slots)
				if (matches(slot))
					Choose(slot, 0);
		ImGui::SetItemTooltip("Return these %d models to Installed", shown);
		ImGui::EndDisabled();
		const auto count = std::to_string(shown)+(shown == 1 ? " model" : " models");
		ImGui::SameLine(ImGui::GetWindowContentRegionMax().x-ImGui::CalcTextSize(count.c_str()).x-5);
		ImGui::TextDisabled("%s",count.c_str());
	}
}
