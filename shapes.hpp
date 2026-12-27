#pragma once

// Lists the models (.dts files) and parts that the game is drawing. Only knows the engine of Tribes 1.40 and 1.41.
namespace shapes
{
	// Call inside a Detours transaction. Does nothing if the game isn't a version we know.
	void AttachHook(void);

	void DrawWindow(void);
}
