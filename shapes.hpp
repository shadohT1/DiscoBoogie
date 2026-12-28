#pragma once

#include <memory>
#include <vector>
#include <DirectXMath.h>
#include "model.hpp"

// Lists the models (.dts files) and parts that the game is drawing, and swaps a whole model for the .glb or .gltf file
// with the same name. Only knows the engine of Tribes 1.40 and 1.41.
namespace shapes
{
	struct Object
	{
		const model::ObjectPiece* m_Piece{ nullptr };
		// If it's for one of several pictures of the game that take turns: which one, and the one whose place they all take.
		int m_Picture{ -1 };
		int m_PlaceOf{ -1 };
		bool m_IsShown{ true };
		// Whether the file moves it, in an animation with the name of one of the game's. Otherwise it moves with the part.
		bool m_MovesItself{ false };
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

	// Call inside a Detours transaction. Does nothing if the game isn't a version we know.
	void AttachHook(void);

	void DrawWindow(void);
}
