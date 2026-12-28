#pragma once
#include <Windows.h>
#include "opengl.hpp"
#include <vector>
#include <memory>
#include <string>
#include <filesystem>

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

	class Texture
	{
	public:

		int m_X{ 0 };
		int m_Y{ 0 };
		unsigned int m_TextureName{ 0 };

		// The picture is either a file or, if it came inside a model, the contents of one. Without either it's white.
		std::string m_FileName;
		std::vector<unsigned char> m_FileData;
		float m_Tint[3]{ 1, 1, 1 };
		bool m_IgnoreAlpha{ true };
		bool m_IsBumpMap{ false };

		// The picture in a form that graphics cards use themselves, and smaller and smaller copies of it for farther away.
		// The game asks for all of its pictures again whenever you leave the full screen or come back. These only have to
		// be handed over then, while reading them from their files takes about a second.
		int m_Format{ 0 };
		std::vector<std::vector<unsigned char>> m_Levels;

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
		Texture m_Textures[TextureCount]{
			{ .m_IgnoreAlpha = false },
			{ .m_IsBumpMap = true },
			{ .m_Tint{ 1, 1, 0 } }, // as rough as can be, and no metal
			{ .m_Tint{ 0, 0, 0 } }, // dark by itself
		};
	};

	// The triangles of a piece that come from one object of a .glb or .gltf file.
	struct ObjectPiece
	{
		int m_First{ 0 };
		int m_Count{ 0 };
		size_t m_Piece{ 0 };
		std::vector<std::string> m_Names; // the object's own, then those of the objects it is attached to
	};

	class CustomModel
	{
	public:
		std::vector<Piece> m_Pieces;
		std::vector<ObjectPiece> m_ObjectPieces; // empty for .obj files
		bool m_HasBounds{ false }; // TribesToBlender attaches what it imports to an object with this name
		std::shared_ptr<std::vector<float>> m_Vertices;
		std::vector<std::vector<float>> m_UVs; // one list for each UV map
		std::shared_ptr<std::vector<float>> m_Normals;
		Scale m_Scale{ 0.1, 0.1, 0.1 };
		Rotate m_Rotate{ -3.896, 1, 0, 0 };
		Translate m_Translate = { 0, 0.476,0 };
		bool m_SucessfullyLoadedModel{ false };
		std::string m_FileName;
		std::atomic<int> m_TexturesLeft{ 0 }; // still to be compressed; until then the game keeps its own model

		CustomModel(std::string name);
	private:
		bool LoadObj(std::string name, bool invertUVs = true);
		bool LoadGltf(std::string name);
	};

	extern std::vector<std::shared_ptr<CustomModel>> customModels;

	void Initialise(void);
}