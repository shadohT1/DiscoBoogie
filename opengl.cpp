#include "opengl/gl.h"
#include "opengl.hpp"
#include "fingerprint.hpp"
#include <plog/Log.h>
#include <algorithm>
#include <format>
#include "model.hpp"
#include "shapes.hpp"
#include "user32.hpp"

namespace opengl
{

	std::atomic<bool> showImGuiMenu{ false };

	bool vertexArrayEnabled{ false };
	bool textureCoordArrayEnabled{ false };
	bool normalArrayEnabled{ false };

	auto scale = model::Scale{ 0.1, 0.1, 0.1 };
	auto translate = model::Translate{ 0, 3.485,0 };
	auto rotate = model::Rotate{ 81.818, 1, 0, 0};

	//fingerprint::NormalData latestNormalData;

	static bool reloadTextures{ true };
	static thread_local bool inImGuiRender{ false };

	struct ScopedImGuiRender
	{
		ScopedImGuiRender() { inImGuiRender = true; }
		~ScopedImGuiRender() { inImGuiRender = false; }
	};

	// Extensions, so these stay null if the driver doesn't have them.
	static void(__stdcall* activeTexture)(GLenum texture){ nullptr };
	static void(__stdcall* clientActiveTexture)(GLenum texture){ nullptr };
	static void(__stdcall* multiTexCoord2fv)(GLenum target, const GLfloat* v){ nullptr };
	static void(__stdcall* lockArrays)(GLint first, GLsizei count){ nullptr };
	static void(__stdcall* unlockArrays)(void){ nullptr };
	static void(__stdcall* bindBuffer)(GLenum target, GLuint buffer){ nullptr };

	// Another plugin (TangerineTrees does this) can keep models in a buffer on the graphics card. While it draws one,
	// the pointers below are only positions in that buffer, so nothing can be read through them.
	static GLint GetSelectedBuffer(void)
	{
		GLint buffer{ 0 };
		if (bindBuffer)
		{
			originalGlGetIntegerv(GL_ARRAY_BUFFER_BINDING, &buffer);
		}
		return buffer;
	}

	// Before every draw, the game sets a UV pointer for each texture layer: the model's own texture first
	// (fingerprint::latestUVData), then effects such as fog. A draw without any is untextured.
	static std::vector<const GLfloat*> effectUVs;

	static void ForgetUVs(void)
	{
		fingerprint::latestUVData = {};
		effectUVs.clear();
	}

	static void SelectLayer(GLenum layer)
	{
		if (multiTexCoord2fv)
		{
			activeTexture(layer);
			clientActiveTexture(layer);
		}
	}

	// The game remembers the OpenGL state it set and won't notice changes, so put all of it back after drawing.
	struct ScopedGLState
	{
		GLint m_LockedFirst{ 0 }, m_LockedCount{ 0 };
		const GLint m_Buffer{ GetSelectedBuffer() };

		ScopedGLState()
		{
			// The game locks its arrays before drawing, and they can't be switched to ours while locked.
			if (lockArrays && unlockArrays)
			{
				originalGlGetIntegerv(GL_ARRAY_ELEMENT_LOCK_FIRST_EXT, &m_LockedFirst);
				originalGlGetIntegerv(GL_ARRAY_ELEMENT_LOCK_COUNT_EXT, &m_LockedCount);
			}
			if (m_LockedCount > 0)
			{
				unlockArrays();
			}
			originalGlPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
			if (m_Buffer != 0) // what we draw is in memory
			{
				bindBuffer(GL_ARRAY_BUFFER, 0);
			}
			originalGlPushAttrib(GL_CURRENT_BIT | GL_ENABLE_BIT | GL_TEXTURE_BIT | GL_TRANSFORM_BIT);
			originalGlMatrixMode(GL_MODELVIEW);
			originalGlPushMatrix();
		}
		~ScopedGLState()
		{
			originalGlPopMatrix();
			originalGlPopAttrib();
			originalGlPopClientAttrib();
			if (m_Buffer != 0)
			{
				bindBuffer(GL_ARRAY_BUFFER, m_Buffer);
			}
			if (m_LockedCount > 0)
			{
				lockArrays(m_LockedFirst, m_LockedCount);
			}
		}
	};

	wglMakeCurrent originalWglMakeCurrent{ nullptr };
	BOOL __stdcall wglMakeCurrentHook(HDC hdc, HGLRC hglrc) {
		HGLRC prevHglrc = wglGetCurrentContext();
		if (hglrc != prevHglrc)
		{
			if (ImGui::GetCurrentContext() && ImGui::GetIO().BackendRendererUserData != nullptr)
			{
				ImGui_ImplOpenGL2_Shutdown();
			}
			if (prevHglrc != nullptr)
			{
				for (auto& customModel : model::customModels)
				{
					for (auto& piece : customModel->m_Pieces)
					{
						if (originalGlDeleteTextures && piece.m_Texture.m_TextureName != 0)
						{
							originalGlDeleteTextures(1, &piece.m_Texture.m_TextureName);
						}
						piece.m_Texture.m_TextureName = 0;
					}
				}
			}
		}

		BOOL res = originalWglMakeCurrent(hdc, hglrc);
		if (res && hglrc != nullptr && hglrc != prevHglrc)
		{
			reloadTextures = true;
		}
		return res;
	}

	static void DrawMenu(void)
	{
		if (ImGui::GetIO().BackendRendererUserData == nullptr)
		{
			ImGui_ImplOpenGL2_Init();
		}
		ScopedImGuiRender imguiGuard;
		ImGui_ImplOpenGL2_NewFrame();
		ImGui_ImplWin32_NewFrame();
		ImGui::NewFrame();

		//ImGui::ShowDemoWindow();
#ifdef _DEBUG
		//fingerprint::drawarrays::DrawWindow();
#endif
		{
			ImGui::Begin("Fingerprint replacements");
			std::vector<const char*> customModelNames;
			for (const auto& customModel : model::customModels)
			{
				customModelNames.push_back(customModel->m_FileName.c_str());
			}
			static std::vector<int> customModelIndexs;
			customModelIndexs.resize(fingerprint::drawarrays::fingerprintReplacements.size(), -1);

			// const auto& fingerprintReplacement : fingerprint::drawarrays::fingerprintReplacements
			for (int i = 0; i < fingerprint::drawarrays::fingerprintReplacements.size(); i++)
			{
				int& customModelIndex = customModelIndexs[i];
				auto& fingerprintReplacement = fingerprint::drawarrays::fingerprintReplacements[i];
				//ImGui::CollapsingHeader(fingerprintReplacement->m_FingerprintIdentifier.m_IdentifierName.c_str());
				if (ImGui::CollapsingHeader(fingerprintReplacement->m_FingerprintIdentifier.m_IdentifierName.c_str()))
				{
					if (ImGui::Combo(std::string{ "CustomModel" }.
									 append("##").append(fingerprintReplacement->m_FingerprintIdentifier.m_IdentifierName)
									 .c_str(),
									 &customModelIndex, customModelNames.data(), customModelNames.size()))
					{
						fingerprintReplacement->m_CustomModel = model::customModels[customModelIndex];
					}
				}
			}
			ImGui::End();
		}

		{
			ImGui::SetNextWindowPos(ImVec2(320, 60), ImGuiCond_FirstUseEver); // beside the other window, not on top of it
			ImGui::Begin("Custom models");
			for (const auto& customModel : model::customModels)
			{
				if (ImGui::CollapsingHeader(customModel->m_FileName.c_str()))
				{
					ImGui::SliderFloat3(std::string{ "Scale" }.append("##").append(customModel->m_FileName).c_str(),
										&customModel->m_Scale.x, -10, 10);
					ImGui::SliderFloat3(std::string{ "Translate" }.append("##").append(customModel->m_FileName).c_str(),
										&customModel->m_Translate.x, -10, 10);
					ImGui::SliderFloat4(std::string{ "Rotate" }.append("##").append(customModel->m_FileName).c_str(),
										&customModel->m_Rotate.a, -360, 360);
				}
			}
			ImGui::End();
		}

		shapes::DrawWindow();

		ImGui::EndFrame();
		ImGui::Render();

		// ImGui draws with whichever texture layer is selected, and the game can leave others on.
		ScopedGLState state;
		GLint layerCount{ 1 };
		if (multiTexCoord2fv)
		{
			originalGlGetIntegerv(GL_MAX_TEXTURE_UNITS, &layerCount);
		}
		for (GLint layer = layerCount - 1; layer > 0; --layer)
		{
			SelectLayer(GL_TEXTURE0 + layer);
			originalGlDisable(GL_TEXTURE_2D);
			originalGlDisableClientState(GL_TEXTURE_COORD_ARRAY);
		}
		SelectLayer(GL_TEXTURE0);
		ImGui_ImplOpenGL2_RenderDrawData(ImGui::GetDrawData());
	}

	wglSwapBuffers originalWglSwapBuffers{ reinterpret_cast<wglSwapBuffers>(0) };
	BOOL __stdcall wglSwapBuffersHook(int* arg1) {
		if (!user32::gameHWND)
		{
			user32::AttachToGameWindow();
		}
		if (showImGuiMenu && wglGetCurrentContext() != nullptr)
		{
			DrawMenu();
		}

#ifdef _DEBUG
		/*fingerprint::reset();*/
		fingerprint::drawarrays::foundFingerprints.clear();
#endif

		return originalWglSwapBuffers(arg1);
	}

	// Draws a whole model or, given a part, the objects that take the place of that part.
	static void DrawReplacement(const model::CustomModel& customModel, int first, const shapes::PartReplacement* part = nullptr)
	{
		ScopedGLState state;

		// Effects such as fog have a value for each vertex of the original, so give the whole model the first one.
		for (size_t i = 0; i < effectUVs.size(); i++)
		{
			SelectLayer(GL_TEXTURE1 + i);
			originalGlDisableClientState(GL_TEXTURE_COORD_ARRAY);
			if (state.m_Buffer == 0)
			{
				multiTexCoord2fv(GL_TEXTURE1 + i, effectUVs[i] + first * TEXCOORD_POINTER_SIZE);
			}
		}
		SelectLayer(GL_TEXTURE0);

		// The game leaves out faces that are turned away by itself. TangerineTrees lets OpenGL do it, for the original's.
		originalGlDisable(GL_CULL_FACE);
		originalGlDisableClientState(GL_COLOR_ARRAY);
		originalGlEnableClientState(GL_VERTEX_ARRAY);
		originalGlVertexPointer(3, GL_FLOAT, VERTEX_POINTER_STRIDE, customModel.m_Vertices->data());
		originalGlEnableClientState(GL_TEXTURE_COORD_ARRAY);
		originalGlTexCoordPointer(2, GL_FLOAT, 0, customModel.m_UVs->data());
		originalGlEnableClientState(GL_NORMAL_ARRAY);
		originalGlNormalPointer(GL_FLOAT, 0, customModel.m_Normals->data());

		if (part)
		{
			originalGlMultMatrixf(&part->m_Placement._11);
		}
		originalGlScalef(customModel.m_Scale.x, customModel.m_Scale.y, customModel.m_Scale.z);
		originalGlTranslatef(customModel.m_Translate.x, customModel.m_Translate.y, customModel.m_Translate.z);
		originalGlRotatef(customModel.m_Rotate.a, customModel.m_Rotate.b, customModel.m_Rotate.c, customModel.m_Rotate.d);

		originalGlEnable(GL_TEXTURE_2D);
		originalGlTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
		const auto drawTriangles = [](const model::Texture& texture, int firstCorner, int cornerCount)
		{
			originalGlBindTexture(GL_TEXTURE_2D, texture.m_TextureName);
			originalGlTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			originalGlTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

			originalGlDrawArrays(GL_TRIANGLES, firstCorner, cornerCount);
		};
		if (part)
		{
			for (const auto* object : part->m_Objects)
			{
				drawTriangles(customModel.m_Pieces[object->m_Piece].m_Texture, object->m_First, object->m_Count);
			}
			return;
		}
		for (const auto& piece : customModel.m_Pieces)
		{
			drawTriangles(piece.m_Texture, piece.m_First, piece.m_Count);
		}
	}

	glDrawArrays originalGlDrawArrays{ reinterpret_cast<glDrawArrays>(0) };
	void __stdcall glDrawArraysHook(int mode, int first, int count)
	{
		PLOG_VERBOSE << std::format("Mode: {0}, First: {1}, Count: {2}",
									mode, first, count);
		if (const auto* part = shapes::currentReplacement)
		{
			// The game draws a part once for each of its textures. Everything of ours takes the place of the first time.
			static const shapes::PartReplacement nothing;
			shapes::currentReplacement = &nothing;
			if (!part->m_Objects.empty())
			{
				DrawReplacement(*part->m_CustomModel, first, part);
			}
			ForgetUVs();
			return;
		}

		bool drawOriginal{ true };
#ifdef _DEBUG
		if (first >= 0 && count > 0 &&
			static_cast<unsigned int>(count) >= fingerprint::drawarrays::Fingerprint::CountLowerBound &&
			static_cast<unsigned int>(count) <= fingerprint::drawarrays::Fingerprint::CountUpperBound &&
			static_cast<unsigned int>(mode) == fingerprint::drawarrays::Fingerprint::Mode &&
			GetSelectedBuffer() == 0)
		{
			PLOG_DEBUG << std::format("Fingerprint found. Mode: {0}, First: {1}, Count: {2}",
									  mode, first, count);

			fingerprint::drawarrays::Fingerprint fingerprint;
			fingerprint.m_Mode = static_cast<unsigned int>(mode);
			fingerprint.m_First = static_cast<unsigned int>(first);
			fingerprint.m_Count = static_cast<unsigned int>(count);
			fingerprint.m_VertexData = fingerprint::latestVertexData;
			fingerprint.m_UVData = fingerprint::latestUVData;

			const bool vertexEnabled = originalGlIsEnabled
				? (originalGlIsEnabled(GL_VERTEX_ARRAY) == GL_TRUE)
				: vertexArrayEnabled;
			if (vertexEnabled &&
				fingerprint::latestVertexData.m_VertexBuffer != nullptr &&
				fingerprint::latestVertexData.m_Type == GL_FLOAT &&
				fingerprint::latestVertexData.m_Size >= 3)
			{
				fingerprint.m_VertexData.m_Enabled = true;
				fingerprint.m_VerticesPtr = std::make_shared<fingerprint::Vertex[]>(static_cast<size_t>(count));
				const size_t strideBytes = fingerprint::latestVertexData.m_Stride != 0
					? static_cast<size_t>(fingerprint::latestVertexData.m_Stride)
					: static_cast<size_t>(fingerprint::latestVertexData.m_Size) * sizeof(float);
				const auto* basePtr = static_cast<const unsigned char*>(fingerprint::latestVertexData.m_VertexBuffer);
				for (int k = 0; k < count; ++k)
				{
					const auto* elem = reinterpret_cast<const float*>(
						basePtr + (static_cast<size_t>(first) + static_cast<size_t>(k)) * strideBytes);
					fingerprint.m_VerticesPtr[k].m_X = elem[0];
					fingerprint.m_VerticesPtr[k].m_Y = elem[1];
					fingerprint.m_VerticesPtr[k].m_Z = elem[2];
					fingerprint.m_VerticesPtr[k].m_Unused = 0.0f;
				}
			}
			else
			{
				fingerprint.m_VertexData.m_Enabled = false;
			}

			if (fingerprint::latestUVData.m_UVBuffer != nullptr &&
				fingerprint::latestUVData.m_Type == GL_FLOAT &&
				fingerprint::latestUVData.m_Size >= 2)
			{
				fingerprint.m_UVData.m_Enabled = true;
				fingerprint.m_UVsPtr = std::make_shared<fingerprint::UV[]>(static_cast<size_t>(count));
				const size_t strideBytes = fingerprint::latestUVData.m_Stride != 0
					? static_cast<size_t>(fingerprint::latestUVData.m_Stride)
					: static_cast<size_t>(fingerprint::latestUVData.m_Size) * sizeof(float);
				const auto* basePtr = static_cast<const unsigned char*>(fingerprint::latestUVData.m_UVBuffer);
				for (int k = 0; k < count; ++k)
				{
					const auto* elem = reinterpret_cast<const float*>(
						basePtr + (static_cast<size_t>(first) + static_cast<size_t>(k)) * strideBytes);
					fingerprint.m_UVsPtr[k].m_X = elem[0];
					fingerprint.m_UVsPtr[k].m_Y = elem[1];
				}
			}
			else
			{
				fingerprint.m_UVData.m_Enabled = false;
			}

			fingerprint::drawarrays::foundFingerprints.push_back(std::move(fingerprint));
			drawOriginal = false;
		}
#endif

		std::shared_ptr<model::CustomModel> customModel;
		const auto& replacements = fingerprint::drawarrays::fingerprintReplacements;
		const auto hasModel = [](const auto& replacement) { return replacement->m_CustomModel != nullptr; };
		if (std::any_of(replacements.begin(), replacements.end(), hasModel) && GetSelectedBuffer() == 0)
		{
			auto foundFingerprint{ fingerprint::drawarrays::CheckFingerprintFound(static_cast<unsigned int>(mode), first, count) };
			customModel = foundFingerprint ? foundFingerprint->m_CustomModel : nullptr;
		}

		if (customModel && customModel->m_SucessfullyLoadedModel)
		{
			DrawReplacement(*customModel, first);
		}
		else if (drawOriginal)
		{
			originalGlDrawArrays(mode, first, count);
		}
		ForgetUVs();
	}

	glDrawElements originalGlDrawElements{ nullptr };
	void __stdcall glDrawElementsHook(unsigned int mode, int count, unsigned int type, const void* indices)
	{
		originalGlDrawElements(mode, count, type, indices);
		ForgetUVs();
	}

	glEnableClientState originalGlEnableClientState{ reinterpret_cast<glEnableClientState>(0) };
	void __stdcall glEnableClientStateHook(unsigned int array)
	{
		if (inImGuiRender)
		{
			return originalGlEnableClientState(array);
		}
		switch (array)
		{
			case GL_VERTEX_ARRAY:
			{
				PLOG_VERBOSE << "Enabling GL_VERTEX_ARRAY";
				vertexArrayEnabled = true;
				break;
			}
			case GL_TEXTURE_COORD_ARRAY:
			{
				PLOG_VERBOSE << "Enabling GL_TEXTURE_COORD_ARRAY";
				textureCoordArrayEnabled = true;
				break;
			}
			case GL_NORMAL_ARRAY:
			{
				PLOG_VERBOSE << "Enabling GL_NORMAL_ARRAY";
				normalArrayEnabled = true;
				break;
			}
		}
		return originalGlEnableClientState(array);
	}

	glDisableClientState originalGlDisableClientState{ reinterpret_cast<glDisableClientState>(0) };
	void __stdcall glDisableClientStateHook(unsigned int array)
	{
		if (inImGuiRender)
		{
			return originalGlDisableClientState(array);
		}
		switch (array)
		{
			case GL_VERTEX_ARRAY:
			{
				PLOG_VERBOSE << "Disabling GL_VERTEX_ARRAY";
				vertexArrayEnabled = false;
				break;
			}
			case GL_TEXTURE_COORD_ARRAY:
			{
				PLOG_VERBOSE << "Disabling GL_TEXTURE_COORD_ARRAY";
				textureCoordArrayEnabled = false;
				break;
			}
			case GL_NORMAL_ARRAY:
			{
				PLOG_VERBOSE << "Disabling GL_NORMAL_ARRAY";
				normalArrayEnabled = false;
				break;
			}
		}
		return originalGlDisableClientState(array);
	}

	glVertexPointer originalGlVertexPointer{ reinterpret_cast<glVertexPointer>(0) };
	void __stdcall glVertexPointerHook(unsigned int size, unsigned int type, unsigned int stride, void* data)
	{
		if (inImGuiRender)
		{
			return originalGlVertexPointer(size, type, stride, data);
		}
		PLOG_VERBOSE << std::format("Size: {0}, Type: {1}, Stride: {2}, Data: {3}",
									size, type, stride, data);
		fingerprint::latestVertexData = fingerprint::VertexData{ vertexArrayEnabled, size, type, stride, data };
		return originalGlVertexPointer(size, type, stride, data);
	}

	glTexCoordPointer originalGlTexCoordPointer{ reinterpret_cast<glTexCoordPointer>(0) };
	void __stdcall glTexCoordPointerHook(unsigned int size, unsigned int type, unsigned int stride, void* data)
	{
		if (inImGuiRender)
		{
			return originalGlTexCoordPointer(size, type, stride, data);
		}
		PLOG_VERBOSE << std::format("Size: {0}, Type: {1}, Stride: {2}, Data: {3}",
									size, type, stride, data);
		if (fingerprint::latestUVData.m_UVBuffer == nullptr || !multiTexCoord2fv)
		{
			fingerprint::latestUVData = fingerprint::UVData{ textureCoordArrayEnabled, size, type, stride, data };
		}
		else
		{
			effectUVs.push_back(static_cast<const GLfloat*>(data));
		}
		return originalGlTexCoordPointer(size, type, stride, data);
	}

	glNormalPointer originalGlNormalPointer{ reinterpret_cast<glNormalPointer>(0) };
	void __stdcall glNormalPointerHook(unsigned int type, unsigned int stride, void* data)
	{
		if (inImGuiRender)
		{
			return originalGlNormalPointer(type, stride, data);
		}
		PLOG_VERBOSE << std::format("Type: {0}, Stride: {1}, Data: {2}",
									type, stride, data);
		//latestNormalData = fingerprint::NormalData{ false, type, stride, data };
		return originalGlNormalPointer(type, stride, data);
	}

	glRotatef originalGlRotatef{ reinterpret_cast<glRotatef>(0) };
	glTranslatef originalGlTranslatef{ reinterpret_cast<glTranslatef>(0) };
	glScalef originalGlScalef{ reinterpret_cast<glScalef>(0) };

	glGenTextures originalGlGenTextures{ reinterpret_cast<glGenTextures>(0) };
	glBindTexture originalGlBindTexture{ reinterpret_cast<glBindTexture>(0) };
	glTexImage2D originalGlTexImage2D{ reinterpret_cast<glTexImage2D>(0) };

	void __stdcall glBindTextureHook(int target, int texture)
	{
		if (target == GL_TEXTURE_2D && !inImGuiRender && reloadTextures)
		{
			reloadTextures = false;
			activeTexture = reinterpret_cast<decltype(activeTexture)>(wglGetProcAddress("glActiveTextureARB"));
			clientActiveTexture = reinterpret_cast<decltype(clientActiveTexture)>(wglGetProcAddress("glClientActiveTextureARB"));
			multiTexCoord2fv = reinterpret_cast<decltype(multiTexCoord2fv)>(wglGetProcAddress("glMultiTexCoord2fvARB"));
			lockArrays = reinterpret_cast<decltype(lockArrays)>(wglGetProcAddress("glLockArraysEXT"));
			unlockArrays = reinterpret_cast<decltype(unlockArrays)>(wglGetProcAddress("glUnlockArraysEXT"));
			bindBuffer = reinterpret_cast<decltype(bindBuffer)>(wglGetProcAddress("glBindBufferARB"));
			for (auto& customModel : model::customModels)
			{
				for (auto& piece : customModel->m_Pieces)
				{
					piece.m_Texture.LoadTexture();
				}
			}
		}
		return originalGlBindTexture(target, texture);
	}

	glTexParameteri originalGlTexParameteri{ reinterpret_cast<glTexParameteri>(0) };
	glTexEnvi originalGlTexEnvi{ reinterpret_cast<glTexEnvi>(0) };
	glEnable originalGlEnable{ reinterpret_cast<glEnable>(0) };
	glDeleteTextures originalGlDeleteTextures{ nullptr };
	glGetIntegerv originalGlGetIntegerv{ nullptr };
	glIsEnabled originalGlIsEnabled{ nullptr };
	glPushClientAttrib originalGlPushClientAttrib{ nullptr };
	glPopClientAttrib originalGlPopClientAttrib{ nullptr };
	glPushAttrib originalGlPushAttrib{ nullptr };
	glPopAttrib originalGlPopAttrib{ nullptr };
	glMatrixMode originalGlMatrixMode{ nullptr };
	glPushMatrix originalGlPushMatrix{ nullptr };
	glPopMatrix originalGlPopMatrix{ nullptr };
	glMultMatrixf originalGlMultMatrixf{ nullptr };
	glDisable originalGlDisable{ nullptr };

}