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
		int m_Channels{ 0 };
		unsigned int m_TextureName{ 0 };

		// The picture is either a file or, if it came inside a model, the contents of one.
		std::string m_FileName;
		std::vector<unsigned char> m_FileData;
		float m_Tint[3]{ 1, 1, 1 };
		bool m_IgnoreAlpha{ false };

		void LoadTexture(void);
	};

	// The triangles of a model that share a texture.
	struct Piece
	{
		int m_First{ 0 };
		int m_Count{ 0 };
		Texture m_Texture;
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
		std::shared_ptr<std::vector<float>> m_UVs;
		std::shared_ptr<std::vector<float>> m_Normals;
		Scale m_Scale{ 0.1, 0.1, 0.1 };
		Rotate m_Rotate{ -3.896, 1, 0, 0 };
		Translate m_Translate = { 0, 0.476,0 };
		bool m_SucessfullyLoadedModel{ false };
		std::string m_FileName;

		CustomModel(std::string name);
	private:
		bool LoadObj(std::string name, bool invertUVs = true);
		bool LoadGltf(std::string name);
	};

	extern std::vector<std::shared_ptr<CustomModel>> customModels;

	void Initialise(void);
}