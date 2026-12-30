#pragma once

#include <memory>
#include <vector>
#include <DirectXMath.h>
#include "model.hpp"

// Lists the models (.dts files) and parts that the game is drawing, and swaps a whole model for the .glb or .gltf file
// with the same name. Only knows the engine of Tribes 1.40 and 1.41.
namespace shapes
{
	// How the bones of an object bend it. Each goes with a node of the game's model.
	struct Bend
	{
		std::vector<int> m_Nodes;
		std::vector<DirectX::XMFLOAT4X4> m_ToNodes; // from where a corner is stored to the axes of the node
		std::vector<DirectX::XMFLOAT3X4> m_Bones; // from where a corner is stored to where it is now
	};

	struct Object
	{
		const model::ObjectPiece* m_Piece{ nullptr };
		// If it's for one of several pictures of the game that take turns: which one, and the one whose place they all take.
		int m_Picture{ -1 };
		int m_PlaceOf{ -1 };
		bool m_IsShown{ true };
		// If its colour depends on the skin that the game shows: the game's picture that tells which, and what goes with that.
		int m_SkinOf{ -1 };
		size_t m_Colour{ model::Colour };
		// Whether the file moves it, in an animation with the name of one of the game's. Otherwise it moves with the part.
		bool m_MovesItself{ false };
		// The node of the game's model that carries it, if it's named after one instead of a part, and what undoes the
		// place that the node has while nothing moves.
		int m_Node{ -1 };
		DirectX::XMFLOAT4X4 m_ToNode{};
		std::shared_ptr<Bend> m_Bend; // null if it's stiff
		DirectX::XMFLOAT4X4 m_Placement{};
	};

	// What to draw in place of one part of the game's model.
	struct PartReplacement
	{
		std::shared_ptr<model::CustomModel> m_CustomModel; // null if the game keeps its own part
		std::vector<Object> m_Objects;
		std::vector<const model::Animation*> m_Animations; // the file's for each of the game's, or null if it has none
		DirectX::XMFLOAT4X4 m_TopPlacement{}; // undoes the place of the top node
		size_t m_UVMap{ 0 };
	};

	// Set while the game draws a part that a file replaces.
	extern const PartReplacement* currentReplacement;

	// What bends belongs to the whole model instead of one part, and the game leaves out parts that are out of view. So it
	// is drawn with the first part that isn't, whichever that is.
	extern bool areBentDrawn;

	bool IsDue(const Object& object);

	// Call inside a Detours transaction. Does nothing if the game isn't a version we know.
	void AttachHook(void);

	void ForgetShape(const std::string& shape);
	void DrawWindow(void);
}
