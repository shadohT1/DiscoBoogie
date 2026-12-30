#define NOMINMAX
#include "shapes.hpp"
#include "picker.hpp"
#include "hud.hpp"
#include <Windows.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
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
	// The one that draws a whole model, by calling the above for each part.
	typedef void(__fastcall* RenderModel)(const void* model, void* unused, void* renderContext);
	static RenderModel originalRenderModel{ nullptr };
	static void* const gameBase = reinterpret_cast<void*>(0x00400000);

	// The parts drawn since the last frame, by file name.
	static std::map<std::string, std::set<std::string>> drawnParts;

	const PartReplacement* currentReplacement{ nullptr };
	bool areBentDrawn{ false };

	bool IsDue(const Object& object)
	{
		return object.m_IsShown && !(object.m_Bend && areBentDrawn);
	}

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
			const void* file = Read<const void*>(model, 0x94); // not null for debris, which shares it with the whole model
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

	// The lists that make up a model in the game's memory.
	struct Node
	{
		short m_Name, m_Parent, m_Sequences[2], m_RestingPlace;
	};
	struct Place
	{
		short m_Turn[4]; // a quaternion, times 32767
		float m_Shift[3];
	};
	struct Name
	{
		char m_Text[24];
	};
	struct Part
	{
		short m_Name, m_Flags;
		int m_Mesh;
		short m_Node, m_Unused;
		float m_Offset[3];
		short m_Sequences[2];
	};
	// An animation can have films: pictures that take turns in the place of another one.
	struct Sequence
	{
		int m_Name, m_IsLoop;
		float m_Duration;
		int m_Priority, m_FirstTrigger, m_TriggerCount, m_FilmCount, m_FirstFilm;
	};
	struct Track
	{
		short m_Sequence, m_KeyCount, m_FirstKey;
	};
	struct Key
	{
		float m_Moment;
		unsigned short m_Picture, m_PlaceOf; // the latter in its lower 12 bits
	};
	struct Material
	{
		char m_Look[24], m_FileName[32], m_Physics[16];
	};
	static_assert(sizeof(Node) == 10 && sizeof(Place) == 20 && sizeof(Name) == 24 && sizeof(Part) == 28 &&
				  sizeof(Sequence) == 32 && sizeof(Track) == 6 && sizeof(Key) == 8 && sizeof(Material) == 72);

	struct Shape
	{
		std::vector<Node> m_Nodes;
		std::vector<Place> m_Places;
		std::vector<Name> m_Names;
		std::vector<Part> m_Parts;
		std::vector<Sequence> m_Sequences;
		std::vector<Track> m_Tracks;
		std::vector<Key> m_Keys;
		std::vector<Material> m_Materials;
	};

	template <typename T>
	static bool CopyList(const void* object, size_t countOffset, size_t listOffset, std::vector<T>& list)
	{
		const int count = Read<int>(object, countOffset);
		if (count < 0 || count > USHRT_MAX)
		{
			return false;
		}
		list.resize(count);
		// Unlike an ordinary copy, this doesn't crash if the memory isn't there.
		return count == 0 ||
			ReadProcessMemory(GetCurrentProcess(), Read<const void*>(object, listOffset), list.data(), count * sizeof(T), nullptr);
	}

	static bool CopyShape(const void* shape, const void* materials, Shape& copy)
	{
		return CopyList(shape, 0x2C, 0x3C, copy.m_Nodes) && CopyList(shape, 0x90, 0xA0, copy.m_Places) &&
			CopyList(shape, 0xA4, 0xB4, copy.m_Names) && CopyList(shape, 0xB8, 0xC8, copy.m_Parts) &&
			CopyList(shape, 0x40, 0x50, copy.m_Sequences) && CopyList(shape, 0x68, 0x78, copy.m_Tracks) &&
			CopyList(shape, 0x7C, 0x8C, copy.m_Keys) && (!materials || CopyList(materials, 0x28, 0x20, copy.m_Materials));
	}

	// The nodes that hold a node, from the top of the model down to the node itself.
	static std::vector<int> GetNodes(const Shape& shape, size_t node)
	{
		std::vector<int> nodes;
		while (node < shape.m_Nodes.size() && nodes.size() < shape.m_Nodes.size())
		{
			nodes.insert(nodes.begin(), node);
			node = shape.m_Nodes[node].m_Parent;
		}
		return nodes;
	}

	// The game moves whatever is drawn for a part to where the part is. A file has everything in place already, so this
	// first undoes the place that the part has while nothing moves.
	static DirectX::XMFLOAT4X4 GetPlacement(const Shape& shape, const Part& part, const std::vector<int>& nodes, bool hasBounds)
	{
		using namespace DirectX;
		XMMATRIX place = XMMatrixTranslation(part.m_Offset[0], part.m_Offset[1], part.m_Offset[2]);
		// The top node, "bounds", moves the model as a whole. Only files made around an import have that in them.
		for (size_t i = nodes.size(); i-- > (hasBounds ? 0u : 1u);)
		{
			const Place& node = shape.m_Places.at(shape.m_Nodes[nodes[i]].m_RestingPlace);
			const XMVECTOR turn = XMVectorSet(node.m_Turn[0], node.m_Turn[1], node.m_Turn[2], node.m_Turn[3]) / 32767;
			place *= XMMatrixRotationQuaternion(XMQuaternionConjugate(turn));
			place *= XMMatrixTranslation(node.m_Shift[0], node.m_Shift[1], node.m_Shift[2]);
		}

		XMFLOAT4X4 placement;
		XMStoreFloat4x4(&placement, XMMatrixInverse(nullptr, place));
		return placement;
	}

	// Where an object of a file is, in the axes of the file. The animations are the ones that run now, the most important
	// first, each with the moment that it has come to.
	static DirectX::XMMATRIX GetPlace(const model::CustomModel& customModel, int joint,
									  const std::vector<std::pair<const model::Animation*, float>>& animations)
	{
		using namespace DirectX;
		XMMATRIX place = XMMatrixIdentity();
		for (; joint >= 0; joint = customModel.m_Joints[joint].m_Parent)
		{
			XMVECTOR form[model::FormCount];
			for (int i = 0; i < model::FormCount; i++)
			{
				form[i] = XMLoadFloat4(&customModel.m_Joints[joint].m_Form[i]);
			}
			bool isMoved{ false };
			for (size_t i = 0; i < animations.size() && !isMoved; i++) // like in the game, only the first that has it moves it
			{
				for (const auto& track : animations[i].first->m_Tracks)
				{
					if (track.m_Joint != joint)
					{
						continue;
					}
					const auto& moments = track.m_Moments;
					const float moment = animations[i].second;
					const size_t next = std::upper_bound(moments.begin(), moments.end(), moment) - moments.begin();
					const size_t last = next > 0 ? next - 1 : 0;
					XMVECTOR value = XMLoadFloat4(&track.m_Values[last]);
					if (next > 0 && next < moments.size() && !track.m_IsStep)
					{
						const XMVECTOR nextValue = XMLoadFloat4(&track.m_Values[next]);
						const float share = (moment - moments[last]) / (moments[next] - moments[last]);
						value = track.m_Form == model::Turn ? XMQuaternionSlerp(value, nextValue, share) : XMVectorLerp(value, nextValue, share);
					}
					form[track.m_Form] = value;
					isMoved = true;
				}
			}
			place *= XMMatrixScalingFromVector(form[model::Size]) * XMMatrixRotationQuaternion(form[model::Turn]) *
				XMMatrixTranslationFromVector(form[model::Shift]);
		}
		return place;
	}

	// Names compare by their letters and digits, so "Barrel_32" and Blender's "barrel 32.001" are the game's "barrel 32".
	// The number at the end tells which version of the part it is, and can be left out.
	static std::string GetKey(std::string name, bool withNumber)
	{
		const auto cutNumber = [&](const char* separators)
		{
			const size_t separator = name.find_last_not_of("0123456789");
			if (separator != std::string::npos && separator + 1 < name.size() && strchr(separators, name[separator]))
			{
				name.resize(separator);
			}
		};
		cutNumber(".");
		if (!withNumber)
		{
			cutNumber(" _-");
		}

		std::string key;
		for (const unsigned char letter : name)
		{
			if (isalnum(letter))
			{
				key += static_cast<char>(tolower(letter));
			}
		}
		return key;
	}

	// Nodes have the number of their version too, but right behind the name: the bone "head" is the game's "head50".
	static std::string GetNodeKey(const std::string& name, bool withNumber)
	{
		const auto key = GetKey(name, true);
		return withNumber ? key : key.substr(0, key.find_last_not_of("0123456789") + 1);
	}

	static std::string CutExtension(const std::string& name)
	{
		return name.substr(0, name.rfind('.'));
	}

	static std::string GetPictureName(const Material& picture)
	{
		std::string name(picture.m_FileName, strnlen(picture.m_FileName, sizeof(picture.m_FileName)));
		if (name.size() > 4 && name.starts_with("_d") && name[3] == '_')
		{
			// The game calls a picture that it has drawn damage on _d1_, _d2_ or _d3_ and the old name.
			name.erase(0, 4);
		}
		return CutExtension(name);
	}

	// The pictures of a model that take turns, by name.
	static std::map<std::string, Object> FindFilms(const Shape& shape)
	{
		std::map<std::string, Object> films;
		for (const Sequence& sequence : shape.m_Sequences)
		{
			for (int film = 0; film < sequence.m_FilmCount; film++)
			{
				const Track& track = shape.m_Tracks.at(sequence.m_FirstFilm + film);
				for (int i = 0; i < track.m_KeyCount; i++)
				{
					const Key& key = shape.m_Keys.at(track.m_FirstKey + i);
					const int placeOf = key.m_PlaceOf & 0xFFF;
					for (const int picture : { placeOf, static_cast<int>(key.m_Picture) })
					{
						films[GetKey(GetPictureName(shape.m_Materials.at(picture)), true)] = { nullptr, picture, placeOf };
					}
				}
			}
		}
		return films;
	}

	// Shares the objects of a file out over the parts of a model. A model has a version of itself for each distance, each
	// under a top node of its own. A file can do the same, or have just one that serves for every distance.
	static std::vector<PartReplacement> ShareOut(const Shape& shape, const std::shared_ptr<model::CustomModel>& customModel)
	{
		using namespace DirectX;
		struct PartInfo
		{
			std::vector<int> m_Nodes;
			int m_Version{ 0 }; // the version's top node, or 0 for the box around the model, which the game never draws
			std::string m_Keys[2]; // without and with its number
		};
		// Parts that start hidden are effects, such as the flashes of a gun. The game keeps its own, and those that the file
		// asks it to keep.
		const auto isEffect = [&](size_t part)
		{
			const auto& text = shape.m_Names.at(shape.m_Parts[part].m_Name).m_Text;
			const auto key = GetKey(std::string(text, strnlen(text, sizeof(text))), false);
			return (shape.m_Parts[part].m_Flags & 1) != 0 ||
				std::any_of(customModel->m_Kept.begin(), customModel->m_Kept.end(), [&](const std::string& name) { return GetKey(name, false) == key; });
		};
		std::vector<PartInfo> parts;
		std::map<int, size_t> mainParts; // the part of each version that is nearest to the top
		for (const Part& part : shape.m_Parts)
		{
			const Name& name = shape.m_Names.at(part.m_Name);
			const std::string text(name.m_Text, strnlen(name.m_Text, sizeof(name.m_Text)));
			PartInfo info{ GetNodes(shape, part.m_Node) };
			info.m_Version = info.m_Nodes.size() > 1 ? info.m_Nodes[1] : 0;
			info.m_Keys[0] = GetKey(text, false);
			info.m_Keys[1] = GetKey(text, true);
			if (info.m_Version != 0 && !isEffect(parts.size()))
			{
				size_t& mainPart = mainParts.try_emplace(info.m_Version, parts.size()).first->second;
				if (mainPart < parts.size() && info.m_Nodes.size() < parts[mainPart].m_Nodes.size())
				{
					mainPart = parts.size();
				}
			}
			parts.push_back(std::move(info));
		}

		// The part with the name of an object or, if there is none, of the nearest object that it is attached to.
		const auto findPart = [&](const model::ObjectPiece& object, bool withNumber, int version)
		{
			for (const auto& name : object.m_Names)
			{
				for (const bool exact : { true, withNumber })
				{
					const auto key = GetKey(name, exact);
					for (size_t i = 0; i < parts.size(); i++)
					{
						if (parts[i].m_Keys[exact] == key && parts[i].m_Version != 0 && (version == 0 || parts[i].m_Version == version))
						{
							return i;
						}
					}
				}
			}
			return parts.size();
		};

		// Likewise the node of a version for a bone, or the given one if there is none.
		struct NodeInfo
		{
			int m_Version{ 0 };
			std::string m_Keys[2]; // without and with its number
			std::string m_BoneKey; // without its number, whatever is before that
		};
		std::vector<NodeInfo> nodes(shape.m_Nodes.size());
		for (size_t i = 0; i < nodes.size(); i++)
		{
			const auto& text = shape.m_Names.at(shape.m_Nodes[i].m_Name).m_Text;
			const std::string name(text, strnlen(text, sizeof(text)));
			const auto holders = GetNodes(shape, i);
			nodes[i] = { holders.size() > 1 ? holders[1] : 0, { GetKey(name, false), GetKey(name, true) }, GetNodeKey(name, false) };
		}
		const auto findNode = [&](const model::Bone& bone, int version, int otherwise)
		{
			for (const auto& name : bone.m_Names)
			{
				for (const bool withNumber : { true, false })
				{
					const auto key = GetNodeKey(name, withNumber);
					for (size_t i = 0; i < nodes.size() && !key.empty(); i++)
					{
						if (nodes[i].m_Version == version && (withNumber ? nodes[i].m_Keys[1] : nodes[i].m_BoneKey) == key)
						{
							return static_cast<int>(i);
						}
					}
				}
			}
			return otherwise;
		};
		const auto getBend = [&](const std::vector<model::Bone>& bones, int version, int otherwise)
		{
			auto bend = std::make_shared<Bend>();
			for (const model::Bone& bone : bones)
			{
				const int node = findNode(bone, version, otherwise);
				const auto toNode = GetPlacement(shape, Part{}, GetNodes(shape, node), customModel->m_HasBounds);
				bend->m_Nodes.push_back(node);
				XMStoreFloat4x4(&bend->m_ToNodes.emplace_back(), XMLoadFloat4x4(&bone.m_Placement) * XMLoadFloat4x4(&toNode));
			}
			bend->m_Bones.resize(bones.size());
			return bend;
		};

		std::vector<int> versions; // the version that each object is made for, 0 if its name doesn't tell, or -1 for none
		std::map<int, int> sizes; // how much the file has for each version
		for (const auto& object : customModel->m_ObjectPieces)
		{
			const size_t match = findPart(object, true, 0);
			const size_t namesake = findPart(object, false, 0);
			versions.push_back(match < parts.size() ? parts[match].m_Version : 0);
			if (namesake < parts.size() && isEffect(namesake))
			{
				versions.back() = -1;
			}
			else if (versions.back() != 0)
			{
				sizes[versions.back()] += object.m_Count;
			}
		}
		const auto largest = std::max_element(sizes.begin(), sizes.end(), [](const auto& a, const auto& b) { return a.second < b.second; });

		std::vector<const model::Animation*> animations;
		for (const Sequence& sequence : shape.m_Sequences)
		{
			const auto& text = shape.m_Names.at(sequence.m_Name).m_Text;
			const auto key = GetKey(std::string(text, strnlen(text, sizeof(text))), true);
			const auto namesake = std::find_if(customModel->m_Animations.begin(), customModel->m_Animations.end(),
											   [&](const model::Animation& animation) { return GetKey(animation.m_Name, true) == key; });
			animations.push_back(namesake != customModel->m_Animations.end() ? &*namesake : nullptr);
		}
		// How many of an object's names are of things that move in the file, which is all up to the topmost that does.
		const auto countMoving = [&](int joint)
		{
			size_t count{ 0 };
			for (size_t i = 1; joint >= 0; joint = customModel->m_Joints[joint].m_Parent, i++)
			{
				for (const auto* animation : animations)
				{
					if (animation && std::any_of(animation->m_Tracks.begin(), animation->m_Tracks.end(),
												 [&](const model::Track& track) { return track.m_Joint == joint; }))
					{
						count = i;
					}
				}
			}
			return count;
		};

		// The node with the name of an object or of the nearest that it is attached to, or -1 if a part has that name. What
		// moves by itself also goes along with an object that shows and moves with a part, like a flame on a jet that turns.
		// Something empty with the name of a part only tells when to show what's attached to it.
		const auto findCarrier = [&](const std::vector<std::string>& names, size_t first, int version)
		{
			const auto findNamesake = [&](const auto& list, const std::string& name)
			{
				for (const bool exact : { true, false })
				{
					const auto isNamesake = [&, key = GetKey(name, exact)](const auto& info) { return info.m_Version == version && info.m_Keys[exact] == key; };
					const auto namesake = std::find_if(list.begin(), list.end(), isNamesake);
					if (namesake != list.end())
					{
						return static_cast<int>(namesake - list.begin());
					}
				}
				return -1;
			};
			for (size_t i = first; i < names.size(); i++)
			{
				const int part = findNamesake(parts, names[i]);
				const auto isHolder = [&](const model::ObjectPiece& piece) { return std::equal(piece.m_Names.begin(), piece.m_Names.end(), names.begin() + i, names.end()); };
				const bool carries = first > 0 && std::any_of(customModel->m_ObjectPieces.begin(), customModel->m_ObjectPieces.end(), isHolder);
				const int node = part < 0 ? findNamesake(nodes, names[i]) : carries ? shape.m_Parts[part].m_Node : -1;
				if (part >= 0 || node >= 0)
				{
					return node;
				}
			}
			return -1;
		};

		const auto films = FindFilms(shape);
		std::vector<PartReplacement> replacements(parts.size());
		for (const auto& [version, mainPart] : mainParts)
		{
			const int source = sizes.empty() || sizes.count(version) ? version : largest->first;
			for (size_t i = 0; i < versions.size(); i++)
			{
				if (versions[i] == 0 || versions[i] == source)
				{
					const auto& piece = customModel->m_ObjectPieces[i];
					const size_t match = findPart(piece, false, version);
					const size_t part = match < parts.size() ? match : mainPart;
					auto& objects = replacements[part].m_Objects;

					// An object whose material is named like a picture from a film only shows when that picture has its turn.
					const auto film = films.find(GetKey(CutExtension(customModel->m_Pieces[piece.m_Piece].m_Material), true));
					Object object = film != films.end() ? film->second : Object{};
					object.m_Piece = &piece;
					const size_t movingCount = countMoving(piece.m_Joint);
					object.m_MovesItself = movingCount > 0;
					object.m_IsShown = object.m_PlaceOf < 0 || std::none_of(objects.begin(), objects.end(), [&](const Object& other)
					{
						return other.m_PlaceOf == object.m_PlaceOf && other.m_Picture != object.m_Picture;
					});
					const auto& surface = customModel->m_Pieces[piece.m_Piece];
					const auto skin = std::find_if(shape.m_Materials.begin(), shape.m_Materials.end(), [&](const Material& picture)
					{
						return model::IsSkinOf(GetPictureName(picture), surface.m_Material);
					});
					if (surface.m_Textures.size() > model::TextureCount && skin != shape.m_Materials.end())
					{
						object.m_SkinOf = static_cast<int>(skin - shape.m_Materials.begin());
					}
					if (piece.m_Bones.empty())
					{
						object.m_Node = findCarrier(piece.m_Names, movingCount, version);
						if (object.m_Node >= 0)
						{
							object.m_ToNode = GetPlacement(shape, Part{}, GetNodes(shape, object.m_Node), customModel->m_HasBounds);
						}
						objects.push_back(object);
						continue;
					}
					object.m_Bend = getBend(piece.m_Bones, version, shape.m_Parts[part].m_Node);
					for (size_t k = 0; k < parts.size(); k++)
					{
						if (parts[k].m_Version == version && !isEffect(k))
						{
							replacements[k].m_Objects.push_back(object);
						}
					}
				}
			}
		}
		for (size_t i = 0; i < parts.size(); i++)
		{
			if (parts[i].m_Version != 0 && !isEffect(i))
			{
				replacements[i].m_CustomModel = customModel;
				replacements[i].m_Animations = animations;
				replacements[i].m_TopPlacement = GetPlacement(shape, Part{}, { parts[i].m_Nodes[0] }, customModel->m_HasBounds);
				for (Object& object : replacements[i].m_Objects)
				{
					object.m_Placement = GetPlacement(shape, shape.m_Parts[i], parts[i].m_Nodes, customModel->m_HasBounds);
				}
			}
		}
		return replacements;
	}

	// The .glb or .gltf file that is named like a model: chaingun.glb for chaingun.DTS.
	static std::shared_ptr<model::CustomModel> FindFile(const std::string& shapeName)
	{
		const auto stem = CutExtension(shapeName);
		if (const auto* choice = picker::Override(stem))
			return *choice;
		for (const auto& customModel : model::customModels)
		{
			if (!customModel->m_ObjectPieces.empty() &&
				_stricmp(CutExtension(customModel->m_FileName).c_str(), stem.c_str()) == 0)
			{
				return customModel;
			}
		}
		return nullptr;
	}

	// With other settings, or without OpenGL, the game doesn't draw its models in a way that we can replace.
	static bool CanReplace(void)
	{
		return Read<bool>(gameBase, 0x301318) && // the driver has vertex arrays
			Read<bool>(gameBase, 0x2C712C) && // $pref::OpenGL::useMultiTexturing
			Read<int>(gameBase, 0x2C7130) <= 0 && // $pref::OpenGL::singlePassThreshold
			wglGetCurrentContext() != nullptr;
	}

	// The game may keep the same shape loaded through many changes of replacement.
	struct Match
	{
		const void* m_File{ nullptr };
		const void* m_PartList{ nullptr };
		int m_PartCount{ 0 };
		std::string m_Stem;
		std::vector<PartReplacement> m_Parts;
	};
	static std::unordered_map<const void*, Match> matches;

	void ForgetShape(const std::string& shape)
	{
		std::erase_if(matches, [&shape](const auto& entry) {
			return _stricmp(entry.second.m_Stem.c_str(), shape.c_str()) == 0;
		});
	}

	// Whether the model has all the nodes that FollowGame needs. The pieces of something blown apart don't: they share the
	// shape and file of the whole model, but keep their nodes in another list and leave this one empty.
	static bool HasNodes(const PartReplacement& replacement, const void* part, const void* model)
	{
		const int count = Read<const void*>(model, 0x3C) ? Read<int>(model, 0x2C) : 0;
		const auto isThere = [count](int node) { return node >= 0 && node < count; };
		return isThere(Read<const Part*>(part, 0xC)->m_Node) &&
			std::all_of(replacement.m_Objects.begin(), replacement.m_Objects.end(), [&](const Object& object)
			{
				return (object.m_Node < 0 || isThere(object.m_Node)) &&
					(!object.m_Bend || std::all_of(object.m_Bend->m_Nodes.begin(), object.m_Bend->m_Nodes.end(), isThere));
			});
	}

	static PartReplacement* FindReplacement(const void* part, const void* model)
	{
		if (!CanReplace())
		{
			return nullptr;
		}

		const void* shape = Read<const void*>(model, 0x88);
		const void* file = Read<const void*>(model, 0x94);
		const void* partList = Read<const void*>(shape, 0xC8);
		const int partCount = Read<int>(shape, 0xB8);
		Match& match = matches[shape];
		if (match.m_File != file || match.m_PartList != partList || match.m_PartCount != partCount)
		{
			char fileName[64];
			char partName[25];
			if (!ReadNames(part, model, fileName, partName))
			{
				return nullptr;
			}
			match = { file, partList, partCount, CutExtension(fileName) };
			const auto customModel = FindFile(fileName);
			Shape copy;
			if (customModel && CopyShape(shape, Read<const void*>(model, 0x8C), copy))
			{
				try
				{
					match.m_Parts = ShareOut(copy, customModel);
				}
				catch (const std::out_of_range&)
				{
					PLOG_ERROR << "Left " << fileName << " alone: its parts don't fit together";
				}
			}
		}

		const size_t index = (Read<const char*>(part, 0xC) - static_cast<const char*>(partList)) / sizeof(Part);
		if (index >= match.m_Parts.size() || !match.m_Parts[index].m_CustomModel ||
			match.m_Parts[index].m_CustomModel->m_TexturesLeft > 0 ||
			(match.m_Parts[index].m_CustomModel->m_Bends && !opengl::CanBend()) ||
			!HasNodes(match.m_Parts[index], part, model))
		{
			return nullptr;
		}
		return &match.m_Parts[index];
	}

	// Has a part look like the game's does at this moment: with the same UV map, and with the pictures that have their turn.
	static void FollowGame(PartReplacement& replacement, const void* part, const void* model)
	{
		replacement.m_UVMap = Read<int>(part, 8);
		const int* shownPictures = Read<const int*>(model, 0x98); // for each picture, the one in its place now
		for (const Object& turn : replacement.m_Objects)
		{
			// Where the file has nothing for the picture that shows now, it stays as it is.
			if (shownPictures && turn.m_PlaceOf >= 0 && shownPictures[turn.m_PlaceOf] == turn.m_Picture)
			{
				for (Object& object : replacement.m_Objects)
				{
					if (object.m_PlaceOf == turn.m_PlaceOf)
					{
						object.m_IsShown = object.m_Picture == turn.m_Picture;
					}
				}
			}
		}

		// Players of all teams share the same model, but each has a list of its own with the pictures of their skin.
		for (Object& object : replacement.m_Objects)
		{
			if (object.m_SkinOf >= 0 && IsDue(object))
			{
				const auto* pictures = Read<const Material*>(Read<const void*>(model, 0x8C), 0x20);
				const auto name = GetPictureName(pictures[object.m_SkinOf]);
				const auto& textures = replacement.m_CustomModel->m_Pieces[object.m_Piece->m_Piece].m_Textures;
				const auto skin = std::find_if(textures.begin() + model::TextureCount, textures.end(),
											   [&](const model::Texture& texture) { return _stricmp(texture.m_Skin.c_str(), name.c_str()) == 0; });
				object.m_Colour = skin != textures.end() ? skin - textures.begin() : model::Colour;
			}
		}

		const auto areAny = [&](auto are) { return std::any_of(replacement.m_Objects.begin(), replacement.m_Objects.end(), are); };
		const bool moveThemselves = areAny([](const Object& object) { return object.m_MovesItself; });
		if (!moveThemselves && !areAny([](const Object& object) { return object.m_Node >= 0 || (object.m_Bend && IsDue(object)); }))
		{
			return;
		}

		// The game is about to move all of this to where its part is now. What bends, goes with a node or moves by itself
		// doesn't follow that.
		using namespace DirectX;
		const auto getNodePlace = [nodes = Read<const char*>(model, 0x3C)](int index)
		{
			const float* node = reinterpret_cast<const float*>(nodes + index * 0x34);
			return XMMATRIX(node[1], node[2], node[3], 0, node[4], node[5], node[6], 0, node[7], node[8], node[9], 0, node[10], node[11], node[12], 1);
		};
		const Part& record = *Read<const Part*>(part, 0xC);
		const XMMATRIX partPlace = XMMatrixTranslation(record.m_Offset[0], record.m_Offset[1], record.m_Offset[2]) * getNodePlace(record.m_Node);
		const XMMATRIX fromModel = XMMatrixInverse(nullptr, partPlace);
		for (Object& object : replacement.m_Objects)
		{
			if (object.m_Node >= 0)
			{
				XMStoreFloat4x4(&object.m_Placement, XMLoadFloat4x4(&object.m_ToNode) * getNodePlace(object.m_Node) * fromModel);
			}
			else if (object.m_Bend && IsDue(object))
			{
				XMStoreFloat4x4(&object.m_Placement, fromModel);
				for (size_t i = 0; i < object.m_Bend->m_Nodes.size(); i++)
				{
					XMStoreFloat3x4(&object.m_Bend->m_Bones[i], XMLoadFloat4x4(&object.m_Bend->m_ToNodes[i]) * getNodePlace(object.m_Bend->m_Nodes[i]));
				}
			}
		}
		if (!moveThemselves)
		{
			return;
		}

		const void* shape = Read<const void*>(model, 0x88);
		const char* sequences = Read<const char*>(shape, 0x50);
		const void* const* threads = Read<const void* const*>(model, 0x50); // the animations that run, sorted by importance
		std::vector<std::pair<const model::Animation*, float>> animations;
		for (int i = 0; i < Read<int>(model, 0x40); i++)
		{
			// ponytail: left out while one animation passes into another (3), as only players and vehicles do; blend them for those
			const char* sequence = Read<const char*>(threads[i], 0x20);
			const size_t index = (sequence - sequences) / sizeof(Sequence);
			if (sequence && Read<int>(threads[i], 4) != 3 && index < replacement.m_Animations.size() && replacement.m_Animations[index])
			{
				animations.push_back({ replacement.m_Animations[index], Read<float>(threads[i], 0x1C) });
			}
		}

		const XMMATRIX fromPart = XMLoadFloat4x4(&replacement.m_TopPlacement) * fromModel;
		const XMMATRIX toGame = XMMatrixRotationX(XM_PIDIV2); // up is Y in a file, and Z in the game
		for (Object& object : replacement.m_Objects)
		{
			if (object.m_MovesItself)
			{
				const int joint = object.m_Piece->m_Joint;
				const XMMATRIX atRest = GetPlace(*replacement.m_CustomModel, joint, {}) * toGame;
				const XMMATRIX now = GetPlace(*replacement.m_CustomModel, joint, animations) * toGame;
				const XMMATRIX fromCarrier = object.m_Node >= 0 ? XMLoadFloat4x4(&object.m_Placement) : fromPart;
				XMStoreFloat4x4(&object.m_Placement, XMMatrixInverse(nullptr, atRest) * now * fromCarrier);
			}
		}
	}

	// ponytail: a file only shows when the game draws the part it replaces, so a much larger one can vanish at the edge of the
	// screen. If that shows, draw from here instead, which then has to set up fog and the rest of OpenGL's state itself.
	static void __fastcall RenderPartHook(const void* part, void* unused, const void* model, void* renderContext)
	{
		char fileName[64];
		char partName[25];
		if (opengl::showImGuiMenu && ReadNames(part, model, fileName, partName))
		{
			drawnParts[fileName].insert(partName);
		}
		PartReplacement* const replacement = FindReplacement(part, model);
		if (replacement)
		{
			FollowGame(*replacement, part, model);
		}
		currentReplacement = replacement;
		originalRenderPart(part, unused, model, renderContext);
		currentReplacement = nullptr;
	}

	static void __fastcall RenderModelHook(const void* model, void* unused, void* renderContext)
	{
		const bool wereDrawn = areBentDrawn; // in case one model holds another
		areBentDrawn = false;
		originalRenderModel(model, unused, renderContext);
		areBentDrawn = wereDrawn;
	}

	void AttachHook(void)
	{
		// Other versions have different code at this address, so compare the function's first instructions:
		// sub esp, 0C0h; cmp byte ptr [ecx+18h], 0; mov [esp+4Ch], ecx
		static const unsigned char expected[]{ 0x81, 0xEC, 0xC0, 0, 0, 0, 0x80, 0x79, 0x18, 0, 0x89, 0x4C, 0x24, 0x4C };
		void* const address = reinterpret_cast<void*>(0x00595810);

		MEMORY_BASIC_INFORMATION memory{};
		VirtualQuery(address, &memory, sizeof(memory));
		if (memory.Type != MEM_IMAGE || memory.AllocationBase != gameBase || memcmp(address, expected, sizeof(expected)) != 0)
		{
			PLOG_WARNING << "Not Tribes 1.40 or 1.41, so the list of models stays empty";
			return;
		}
		originalRenderPart = reinterpret_cast<RenderPart>(address);
		DetourAttach(&(PVOID&)originalRenderPart, RenderPartHook);
		originalRenderModel = reinterpret_cast<RenderModel>(0x00597640);
		DetourAttach(&(PVOID&)originalRenderModel, RenderModelHook);
	}

	static void DrawInspector()
	{
		static ImGuiTextFilter filter;
		const auto count = std::to_string(drawnParts.size()) + " visible";
		hud::SectionHeader("SCENE","Model inspector",count.c_str());
		ImGui::SetNextItemWidth(-1);
		if (ImGui::InputTextWithHint("##scene","Filter by model, replacement or part",filter.InputBuf,
			sizeof(filter.InputBuf),ImGuiInputTextFlags_EscapeClearsAll))
			filter.Build();
		if (!ImGui::BeginTable("##sceneList",2,ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY)) return;
		ImGui::TableSetupColumn("Game model");
		ImGui::TableSetupColumn("Replacement");
		ImGui::TableSetupScrollFreeze(0,1);
		ImGui::TableHeadersRow();
		bool shown = false;
		for (const auto& [fileName, partNames] : drawnParts)
		{
			const auto custom = FindFile(fileName);
			const char* replacement = custom ? custom->m_FileName.c_str() : "Stock";
			if (!filter.PassFilter(fileName.c_str()) && !filter.PassFilter(replacement) &&
				std::none_of(partNames.begin(),partNames.end(),[](const auto& part) { return filter.PassFilter(part.c_str()); }))
				continue;
			shown = true;
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex(0);
			const bool open = ImGui::TreeNodeEx(fileName.c_str(),ImGuiTreeNodeFlags_SpanAvailWidth |
				ImGuiTreeNodeFlags_FramePadding | ImGuiTreeNodeFlags_NoTreePushOnOpen,"%s",fileName.c_str());
			ImGui::SetItemTooltip("%s (%d parts)",fileName.c_str(),int(partNames.size()));
			ImGui::TableNextColumn();
			if (custom) hud::RowLabel(replacement,ImGui::GetContentRegionAvail().x);
			else ImGui::TextDisabled("Stock");
			if (open)
				for (const auto& part : partNames)
				{
					ImGui::TableNextRow();
					ImGui::TableSetColumnIndex(0);
					ImGui::TextDisabled("      %s",part.c_str());
				}
		}
		if (!shown)
		{
			ImGui::TableNextColumn();
			ImGui::TextDisabled(drawnParts.empty() ? "No visible models" : "No matches");
		}
		ImGui::EndTable();
	}

	void DrawWindow(void)
	{
		static auto page = hud::Page::Replacements;
		const auto screen = ImGui::GetIO().DisplaySize;
		ImGui::SetNextWindowPos(ImVec2(18, 36), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowSize(ImVec2(std::min(448.f, screen.x - 36), std::min(410.f, screen.y - 50)), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowSizeConstraints({ 386, 220 }, { FLT_MAX, FLT_MAX });
		hud::PushMenuStyle();
		if (ImGui::Begin("DiscoBoogie"))
		{
			if (!originalRenderPart)
				ImGui::TextUnformatted("Needs Tribes 1.40 or 1.41.");
			else if (!CanReplace())
				ImGui::TextWrapped("Model swaps require useMultiTexturing = True and singlePassThreshold = 0.");

			page = hud::MenuTabs(page);
			ImGui::PushID(int(page));
			switch (page)
			{
			case hud::Page::Replacements: picker::DrawPicker(); break;
			case hud::Page::Editor: hud::Editor(); break;
			case hud::Page::Scene: DrawInspector(); break;
			}
			ImGui::PopID();
		}
		ImGui::End();
		hud::PopMenuStyle();
		drawnParts.clear();
	}
}
