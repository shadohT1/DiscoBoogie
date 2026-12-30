#pragma once
#include <Windows.h>
#include "opengl.hpp"
#include <vector>
#include <memory>
#include <string>
#include <filesystem>
#include <DirectXMath.h>

namespace model
{
	struct Translate
	{
		float x, y, z;
	};

	struct Scale
	{
		float x{ 0.5 }, y{ 0.5 }, z{ 0.5 };
	};

	struct Rotate
	{
		float a, b, c, d;
	};

	// Data that waits outside of the game's 2 GB of memory until it's needed.
	class Stored
	{
	public:
		size_t m_Size{ 0 };

		void Put(const void* data, size_t size);
		std::shared_ptr<const char> Look(void) const; // empty if there's no room for it just now
	private:
		std::shared_ptr<void> m_Section;
	};

	class Texture
	{
	public:

		int m_X{ 0 };
		int m_Y{ 0 };
		unsigned int m_TextureName{ 0 };
		int m_BaseLevel{ 0 }; // finest level uploaded in the current GL context

		// The picture is either a file or, if it came inside a model, the contents of one. Without either it's white.
		std::string m_FileName;
		Stored m_FileData;
		float m_Tint[3]{ 1, 1, 1 };
		bool m_IgnoreAlpha{ true };
		bool m_IsBumpMap{ false };
		std::string m_Skin; // the game's name for a skin, such as blue.marmor, if this is only for that one

		// The picture in a form that graphics cards use themselves, and smaller and smaller copies of it for farther away.
		// The game asks for all of its pictures again whenever you leave the full screen or come back. These only have to
		// be handed over then, while reading them from their files takes about a second.
		int m_Format{ 0 };
		std::vector<int> m_LevelSizes;
		Stored m_Levels; // one after the other

		void Compress(void);
	};

	// What the pictures of a surface tell: its colour, which way its bumps face, how rough (in green) and metallic (in
	// blue) it is, and the light that it gives off by itself.
	enum { Colour, Bumps, Shine, Glow, TextureCount };

	// The triangles of a model that share a material.
	struct Piece
	{
		int m_First{ 0 };
		int m_Count{ 0 };
		std::string m_Material;
		float m_Cutoff{ 0 }; // a spot whose alpha is less than this doesn't show at all, such as between hairs
		std::vector<Texture> m_Textures{
			{ .m_IgnoreAlpha = false },
			{ .m_IsBumpMap = true },
			{ .m_Tint{ 1, 1, 0 } }, // as rough as can be, and no metal
			{ .m_Tint{ 0, 0, 0 } }, // dark by itself
		}; // then its colours for other skins, if there are any
	};

	// A bone of a .glb or .gltf file, which bends the objects that are attached to it.
	struct Bone
	{
		std::vector<std::string> m_Names; // its own, then those of what it is attached to
		DirectX::XMFLOAT4X4 m_Placement{}; // takes a corner from where it is stored to where it is while nothing moves
	};
	constexpr size_t mostBones{ 80 }; // of one object, as the graphics card has little room for them

	// The triangles of a piece that come from one object of a .glb or .gltf file.
	struct ObjectPiece
	{
		int m_First{ 0 };
		int m_Count{ 0 };
		size_t m_Piece{ 0 };
		std::vector<std::string> m_Names; // the object's own, then those of the objects it is attached to
		int m_Joint{ -1 }; // which one of m_Joints it is, or -1 if it is attached to bones
		std::vector<Bone> m_Bones; // what it bends with, or empty
	};

	// Where an object of a .glb or .gltf file is, which way it is turned (a quaternion) and how large it is.
	enum { Shift, Turn, Size, FormCount };

	// An object as something that can move, with where it is while nothing does. That's in what it is attached to.
	struct Joint
	{
		int m_Parent{ -1 };
		DirectX::XMFLOAT4 m_Form[FormCount]{};
	};

	// How an animation moves one object. Moments go from 0 to 1, the end of the animation.
	struct Track
	{
		int m_Joint{ 0 };
		int m_Form{ Shift };
		bool m_IsStep{ false }; // jumps from one value to the next
		std::vector<float> m_Moments;
		std::vector<DirectX::XMFLOAT4> m_Values;
	};

	struct Animation
	{
		std::string m_Name;
		std::vector<Track> m_Tracks;
	};

	class CustomModel
	{
	public:
		std::vector<Piece> m_Pieces;
		std::vector<ObjectPiece> m_ObjectPieces; // empty for .obj files
		std::vector<Joint> m_Joints;
		std::vector<Animation> m_Animations;
		std::vector<std::string> m_Kept; // parts that the game goes on drawing: the file has an object with their name after "keep "
		bool m_HasBounds{ false }; // TribesToBlender attaches what it imports to an object with this name
		std::shared_ptr<std::vector<float>> m_Vertices;
		std::vector<std::vector<float>> m_UVs; // one list for each UV map
		std::shared_ptr<std::vector<float>> m_Normals;
		std::vector<float> m_Shares; // if anything bends: the numbers of four bones for each corner, then how much it follows each
		bool m_Bends{ false };
		Stored m_Corners; // what was in the four above: all places, then all normals, then each UV map, then all shares
		size_t m_CornerCount{ 0 };
		unsigned int m_Buffer{ 0 }; // the graphics card's copy of the corners
		Scale m_Scale{ 0.1f, 0.1f, 0.1f };
		Rotate m_Rotate{ -3.896f, 1, 0, 0 };
		Translate m_Translate{ 0, 0.476f, 0 };
		bool m_SucessfullyLoadedModel{ false };
		std::string m_FileName;
		std::atomic<int> m_TexturesLeft{ 0 }; // still to be compressed; until then the game keeps its own model

		CustomModel(std::string name);
	private:
		bool LoadObj(std::string name, bool invertUVs = true);
		bool LoadGltf(std::string name);
		void StoreCorners(void);
	};

	extern std::vector<std::shared_ptr<CustomModel>> customModels;
	std::filesystem::path GetReplacementsFolder();

	// The game puts a skin on by showing blue.marmor in place of base.marmor, and so on. Pictures with such names do the
	// same for a surface whose material has the name of the base one.
	bool IsSkinOf(const std::string& picture, const std::string& material);
	void AddSkins(CustomModel& file, const std::vector<std::string>& pictures);

	void Initialise(void);
}
