#pragma once
#include "model.hpp"

namespace picker
{
	// A present but empty override requests the stock DTS.
	const std::shared_ptr<model::CustomModel>* Override(const std::string& stem);
	void Update();
	void ReleaseBuffers();
	void DrawPicker();
}
