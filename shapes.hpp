#pragma once

#include <memory>
#include <vector>
#include <DirectXMath.h>
#include "model.hpp"

// Lists the models (.dts files) and parts that the game is drawing, and swaps a whole model for the .glb or .gltf file
// with the same name. Only knows the engine of Tribes 1.40 and 1.41.
namespace shapes
{
	// What to draw in place of one part of the game's model.
	struct PartReplacement
	{
		std::shared_ptr<model::CustomModel> m_CustomModel; // null if the game keeps its own part
		std::vector<const model::ObjectPiece*> m_Objects;
		DirectX::XMFLOAT4X4 m_Placement{};
	};

	// Set while the game draws a part that a file replaces.
	extern const PartReplacement* currentReplacement;

	// Call inside a Detours transaction. Does nothing if the game isn't a version we know.
	void AttachHook(void);

	void DrawWindow(void);
}
