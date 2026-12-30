#define NOMINMAX
#include "opengl/gl.h"
#include "opengl.hpp"
#include "fingerprint.hpp"
#include <plog/Log.h>
#include <algorithm>
#include <cstring>
#include <format>
#include "model.hpp"
#include "shapes.hpp"
#include "picker.hpp"
#include "hud.hpp"
#include "user32.hpp"

namespace opengl
{

	std::atomic<bool> showImGuiMenu{ false };

	bool vertexArrayEnabled{ false };
	bool textureCoordArrayEnabled{ false };
	bool normalArrayEnabled{ false };

	static bool isNewContext{ true };
	// Fullscreen Alt-Tab can create a temporary windowed context and then
	// a new fullscreen one. Wait for an actual replacement draw in each.
	static bool lightPending{ false };
	static bool restoringModels{ false }, drewModels{ false };
	static size_t detailBytes{ 0 };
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
	static void(__stdcall* genBuffers)(GLsizei count, GLuint* buffers){ nullptr };
	static void(__stdcall* deleteBuffers)(GLsizei count, const GLuint* buffers){ nullptr };
	static void(__stdcall* bufferData)(GLenum target, ptrdiff_t size, const void* data, GLenum usage){ nullptr };
	static void(__stdcall* compressedTexImage2D)(GLenum target, GLint level, GLenum format, GLsizei width, GLsizei height, GLint border, GLsizei size, const void* data){ nullptr };
	static GLuint(__stdcall* createShader)(GLenum type){ nullptr };
	static void(__stdcall* shaderSource)(GLuint shader, GLsizei count, const char* const* sources, const GLint* lengths){ nullptr };
	static void(__stdcall* compileShader)(GLuint shader){ nullptr };
	static void(__stdcall* attachShader)(GLuint program, GLuint shader){ nullptr };
	static void(__stdcall* deleteShader)(GLuint shader){ nullptr };
	static GLuint(__stdcall* createProgram)(void){ nullptr };
	static void(__stdcall* linkProgram)(GLuint program){ nullptr };
	static void(__stdcall* getProgramiv)(GLuint program, GLenum name, GLint* value){ nullptr };
	static void(__stdcall* getProgramInfoLog)(GLuint program, GLsizei size, GLsizei* length, char* log){ nullptr };
	static void(__stdcall* deleteProgram)(GLuint program){ nullptr };
	static void(__stdcall* useProgram)(GLuint program){ nullptr };
	static GLint(__stdcall* getUniformLocation)(GLuint program, const char* name){ nullptr };
	static void(__stdcall* uniform1f)(GLint location, GLfloat value){ nullptr };
	static void(__stdcall* uniform1i)(GLint location, GLint value){ nullptr };
	static void(__stdcall* uniform1iv)(GLint location, GLsizei count, const GLint* values){ nullptr };
	static void(__stdcall* uniform4fv)(GLint location, GLsizei count, const GLfloat* values){ nullptr };

	static bool HasExtension(const char* name)
	{
		const auto* extensions = reinterpret_cast<const char*>(originalGlGetString(GL_EXTENSIONS));
		return extensions && strstr(extensions, name);
	}

	static void FindExtensions(void)
	{
		const auto find = [](auto& function, const char* name)
		{
			function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(wglGetProcAddress(name));
		};
		find(activeTexture, "glActiveTextureARB");
		find(clientActiveTexture, "glClientActiveTextureARB");
		find(multiTexCoord2fv, "glMultiTexCoord2fvARB");
		find(lockArrays, "glLockArraysEXT");
		find(unlockArrays, "glUnlockArraysEXT");
		find(bindBuffer, "glBindBufferARB");
		find(genBuffers, "glGenBuffersARB");
		find(deleteBuffers, "glDeleteBuffersARB");
		find(bufferData, "glBufferDataARB");
		find(compressedTexImage2D, "glCompressedTexImage2DARB");
		find(createShader, "glCreateShader");
		find(shaderSource, "glShaderSource");
		find(compileShader, "glCompileShader");
		find(attachShader, "glAttachShader");
		find(deleteShader, "glDeleteShader");
		find(createProgram, "glCreateProgram");
		find(linkProgram, "glLinkProgram");
		find(getProgramiv, "glGetProgramiv");
		find(getProgramInfoLog, "glGetProgramInfoLog");
		find(deleteProgram, "glDeleteProgram");
		find(useProgram, "glUseProgram");
		find(getUniformLocation, "glGetUniformLocation");
		find(uniform1f, "glUniform1f");
		find(uniform1i, "glUniform1i");
		find(uniform1iv, "glUniform1iv");
		find(uniform4fv, "glUniform4fv");
		if (!HasExtension("GL_EXT_texture_compression_s3tc") || !bindBuffer || !genBuffers || !deleteBuffers || !bufferData)
		{
			compressedTexImage2D = nullptr; // our models can't show, so the game keeps its own
		}
	}

	// Lights our models with the game's own lights, but for every pixel, and with the bumps, shine and glow from the
	// pictures of a surface. How much light a surface gives back is worked out like Unity's standard material does it.
	static constexpr char vertexShader[]{ R"(#version 120
uniform bool bends;
uniform vec4 bones[240]; // three for each of model::mostBones
varying vec3 place, direction;
varying vec2 uv, fogUV;
varying float opacity;

void main()
{
	vec4 corner = gl_Vertex;
	vec3 normal = gl_Normal;
	if (bends)
	{
		vec4 x = vec4(0.0), y = vec4(0.0), z = vec4(0.0);
		for (int i = 0; i < 4; i++) // the bones that this corner is attached to, and how much it follows each
		{
			int bone = int(gl_MultiTexCoord6[i]) * 3;
			x += bones[bone] * gl_MultiTexCoord7[i];
			y += bones[bone + 1] * gl_MultiTexCoord7[i];
			z += bones[bone + 2] * gl_MultiTexCoord7[i];
		}
		corner.xyz = vec3(dot(x, gl_Vertex), dot(y, gl_Vertex), dot(z, gl_Vertex));
		normal = vec3(dot(x.xyz, gl_Normal), dot(y.xyz, gl_Normal), dot(z.xyz, gl_Normal));
	}
	place = vec3(gl_ModelViewMatrix * corner);
	direction = gl_NormalMatrix * normal;
	uv = gl_MultiTexCoord0.st;
	fogUV = gl_MultiTexCoord1.st;
	opacity = gl_Color.a;
	gl_Position = bends ? gl_ModelViewProjectionMatrix * corner : ftransform();
})" };
	static constexpr char fragmentShader[]{ R"(#version 120
uniform sampler2D colour, bumps, shine, glow, fogColours;
uniform bool lights[8];
uniform bool fog;
uniform float cutoff;
varying vec3 place, direction;
varying vec2 uv, fogUV;
varying float opacity;

// The game's pictures and lights are numbers for the screen. Adding up light only works without the screen's curve.
vec3 fromScreen(vec3 value)
{
	return pow(value, vec3(2.2));
}

void main()
{
	vec4 eye = gl_ProjectionMatrixInverse[2]; // also right for the game's views without perspective
	vec3 toEye = normalize(place * eye.w - eye.xyz);

	// Both sides of a triangle show, so use the one that we look at.
	vec3 stepX = dFdx(place), stepY = dFdy(place);
	vec3 front = cross(stepX, stepY);
	float side = dot(front, toEye) < 0.0 ? -1.0 : 1.0;
	vec3 normal = dot(direction, direction) > 0.0 ? normalize(direction) : normalize(front) * side;
	normal *= dot(normal, front) * side < 0.0 ? -1.0 : 1.0;

	// Tilt it by the bumps, whichever way the picture lies on the surface.
	vec2 uvX = dFdx(uv), uvY = dFdy(uv);
	vec3 alongX = cross(stepY, normal) * side, alongY = cross(normal, stepX) * side;
	vec3 right = alongX * uvX.x + alongY * uvY.x;
	vec3 down = alongX * uvX.y + alongY * uvY.y;
	float size = max(dot(right, right), dot(down, down));
	vec2 tilt = texture2D(bumps, uv).rg * 2.0 - 1.0;
	if (size > 0.0)
	{
		normal = normalize((right * tilt.x - down * tilt.y) * inversesqrt(size) + normal * sqrt(max(1.0 - dot(tilt, tilt), 0.0)));
	}

	vec4 picture = texture2D(colour, uv);
	vec3 base = fromScreen(picture.rgb);
	vec3 surface = texture2D(shine, uv).rgb;
	float metal = surface.b;
	float blur = max(surface.g * surface.g, 0.008);
	vec3 ambient = clamp(gl_LightModel.ambient.rgb, 0.0, 1.0);
	vec3 light = ambient;
	vec3 highlights = vec3(0.0);
	for (int i = 0; i < 8; i++)
	{
		if (!lights[i])
		{
			continue;
		}
		vec3 toLight = gl_LightSource[i].position.xyz - place * gl_LightSource[i].position.w;
		float far = length(toLight);
		toLight /= far;
		float strength = gl_LightSource[i].position.w == 0.0 ? 1.0 : 1.0 / (gl_LightSource[i].constantAttenuation +
			(gl_LightSource[i].linearAttenuation + gl_LightSource[i].quadraticAttenuation * far) * far);
		float facing = max(dot(normal, toLight), 0.0);
		light += (gl_LightSource[i].ambient.rgb + gl_LightSource[i].diffuse.rgb * facing) * strength;

		vec3 middle = normalize(toLight + toEye);
		float centre = max(dot(normal, middle), 0.0);
		float angle = max(dot(toLight, middle), 0.0);
		float falloff = centre * centre * (blur * blur - 1.0) + 1.00001;
		vec3 added = fromScreen(clamp(ambient + gl_LightSource[i].diffuse.rgb * strength, 0.0, 1.0)) - fromScreen(ambient);
		highlights += added * facing * blur * blur / (falloff * falloff * max(angle * angle, 0.1) * (blur * 4.0 + 2.0));
	}
	// Metal only reflects. What comes from all around, it gives back in its own colour.
	vec3 plain = mix(0.96 * fromScreen(clamp(light, 0.0, 1.0)), fromScreen(ambient), metal);
	vec3 result = base * plain + mix(vec3(0.04), base, metal) * highlights + fromScreen(texture2D(glow, uv).rgb);

	if (picture.a < cutoff)
	{
		discard;
	}
	vec4 haze = fog ? texture2D(fogColours, fogUV) : vec4(0.0);
	gl_FragColor = vec4(mix(pow(clamp(result, 0.0, 1.0), vec3(1.0 / 2.2)), haze.rgb, haze.a), picture.a * opacity);
})" };

	static GLuint lightProgram{ 0 }; // stays 0 if the driver can't do this
	static GLint lightsLocation{ 0 };
	static GLint fogLocation{ 0 };
	static GLint cutoffLocation{ 0 };
	static GLint bendsLocation{ 0 };
	static GLint bonesLocation{ 0 };

	// The texture layers for the pictures of a surface. The game has its own on the first, and effects such as fog after it.
	static constexpr int textureLayers[model::TextureCount]{ 0, 3, 4, 5 };
	// The layers whose UVs are the numbers of the bones that a corner is attached to, and how much it follows each.
	static constexpr int shareLayers[]{ 6, 7 };

	static void PrepareLight(void)
	{
		// The compressed form of our bumps came with OpenGL 3.0.
		if (!activeTexture || !createShader || !createProgram || !useProgram || *originalGlGetString(GL_VERSION) < '3')
		{
			return;
		}
		const GLuint program = createProgram();
		const auto addShader = [&](GLenum type, const char* source)
		{
			const GLuint shader = createShader(type);
			shaderSource(shader, 1, &source, nullptr);
			compileShader(shader);
			attachShader(program, shader);
			deleteShader(shader); // once the program goes
		};
		addShader(GL_VERTEX_SHADER, vertexShader);
		addShader(GL_FRAGMENT_SHADER, fragmentShader);
		linkProgram(program);
		GLint isLinked{ 0 };
		getProgramiv(program, GL_LINK_STATUS, &isLinked);
		if (!isLinked)
		{
			char log[1024]{};
			getProgramInfoLog(program, sizeof(log), nullptr, log);
			PLOG_ERROR << "Our models stay unlit: " << log;
			deleteProgram(program);
			return;
		}

		GLint previousProgram{ 0 };
		originalGlGetIntegerv(GL_CURRENT_PROGRAM, &previousProgram);
		useProgram(program);
		static constexpr const char* names[model::TextureCount]{ "colour", "bumps", "shine", "glow" };
		for (int i = 0; i < model::TextureCount; i++)
		{
			uniform1i(getUniformLocation(program, names[i]), textureLayers[i]);
		}
		uniform1i(getUniformLocation(program, "fogColours"), 1);
		useProgram(previousProgram);
		lightsLocation = getUniformLocation(program, "lights");
		fogLocation = getUniformLocation(program, "fog");
		cutoffLocation = getUniformLocation(program, "cutoff");
		bendsLocation = getUniformLocation(program, "bends");
		bonesLocation = getUniformLocation(program, "bones");
		lightProgram = program;
	}

	bool CanBend(void)
	{
		if (lightPending)
		{
			lightPending = false;
			PrepareLight();
		}
		return lightProgram != 0;
	}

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
		GLint m_Program{ 0 };
		const GLint m_Buffer{ GetSelectedBuffer() };

		ScopedGLState()
		{
			if (useProgram) // such as TangerineTrees's for lighting players and turrets
			{
				originalGlGetIntegerv(GL_CURRENT_PROGRAM, &m_Program);
				useProgram(0);
			}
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
			if (m_Buffer != 0) // what the menu draws is in memory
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
			if (useProgram)
			{
				useProgram(m_Program);
			}
		}
	};

	void ReleaseBuffers(model::CustomModel& model)
	{
		if (model.m_Buffer != 0)
		{
			deleteBuffers(1, &model.m_Buffer);
			model.m_Buffer = 0;
		}
		for (auto& piece : model.m_Pieces)
		{
			for (auto& texture : piece.m_Textures)
			{
				if (originalGlDeleteTextures && texture.m_TextureName != 0)
					originalGlDeleteTextures(1, &texture.m_TextureName);
				texture.m_TextureName = 0;
				texture.m_BaseLevel = 0;
			}
		}
	}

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
				restoringModels = restoringModels || drewModels || lightProgram != 0;
				drewModels = lightPending = false;
				detailBytes = 0;
				hud::Release();
				for (auto& customModel : model::customModels)
					ReleaseBuffers(*customModel);
				picker::ReleaseBuffers();
				if (lightProgram != 0)
				{
					deleteProgram(lightProgram);
					lightProgram = 0;
				}
			}
		}

		BOOL res = originalWglMakeCurrent(hdc, hglrc);
		if (res && hglrc != nullptr && hglrc != prevHglrc)
		{
			isNewContext = true;
		}
		return res;
	}

	static void DrawOverlay(bool menu)
	{
		if (ImGui::GetIO().BackendRendererUserData == nullptr)
		{
			hud::LoadFonts();
			ImGui_ImplOpenGL2_Init();
		}
		ImGui_ImplOpenGL2_NewFrame();
		if (menu)
		{
			user32::UpdateMenuCursor();
			ImGui_ImplWin32_NewFrame();
			user32::SubmitMenuPosition();
		}
		else
		{
			// A passive HUD must never poll or reposition the Windows mouse.
			RECT area{};
			GetClientRect(user32::gameHWND, &area);
			ImGui::GetIO().DisplaySize = { float(area.right),float(area.bottom) };
		}
		ImGui::NewFrame();

		if (menu)
			shapes::DrawWindow();
		hud::Draw();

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
		if (wglGetCurrentContext() != nullptr)
		{
			if (drewModels) restoringModels = false;
			drewModels = false;
			detailBytes = 0;
			picker::Update();
			ScopedImGuiRender imguiGuard;
			const bool menu = showImGuiMenu;
			if (user32::gameHWND && (hud::BeginFrame(menu) || menu))
				DrawOverlay(menu);
		}

#ifdef _DEBUG
		fingerprint::drawarrays::foundFingerprints.clear();
#endif

		return originalWglSwapBuffers(arg1);
	}

	// Keep the original mip numbers so each compressed level is sent only
	// once. Both the tail and each subsequent extension form a complete chain.
	static void UploadLevels(model::Texture& texture, const char* blocks, int first, int end)
	{
		constexpr GLenum baseLevel = 0x813C; // GL_TEXTURE_BASE_LEVEL
		for (int level = 0; level < first; ++level)
			blocks += texture.m_LevelSizes[level];
		for (int level = first; level < end; ++level)
		{
			compressedTexImage2D(GL_TEXTURE_2D, level, texture.m_Format, std::max(texture.m_X >> level, 1),
								 std::max(texture.m_Y >> level, 1), 0, texture.m_LevelSizes[level], blocks);
			blocks += texture.m_LevelSizes[level];
		}
		if (first != texture.m_BaseLevel)
			originalGlTexParameteri(GL_TEXTURE_2D, baseLevel, first);
		texture.m_BaseLevel = first;
	}

	static void BindTexture(model::Texture& texture, bool cutout)
	{
		if (texture.m_TextureName != 0)
		{
			originalGlBindTexture(GL_TEXTURE_2D, texture.m_TextureName);
			if (!texture.m_BaseLevel || restoringModels) return;

			// Only promote visible textures. No queued pointers can outlive a
			// picker change or a second Alt-Tab. Allow one oversized level to
			// make progress even when it exceeds the whole frame's allowance.
			constexpr size_t budget = 4 * 1024 * 1024;
			int first = texture.m_BaseLevel;
			size_t bytes = detailBytes;
			while (first && (!bytes || bytes + texture.m_LevelSizes[first-1] <= budget))
				bytes += texture.m_LevelSizes[--first];
			if (first == texture.m_BaseLevel) return;
			if (const auto levels = texture.m_Levels.Look())
			{
				UploadLevels(texture,levels.get(),first,texture.m_BaseLevel);
				detailBytes = bytes;
			}
			return;
		}
		const auto levels = texture.m_Levels.Look();
		if (!levels)
		{
			originalGlBindTexture(GL_TEXTURE_2D, 0); // no room just now, so try again next time
			return;
		}
		originalGlGenTextures(1, &texture.m_TextureName);
		originalGlBindTexture(GL_TEXTURE_2D, texture.m_TextureName);
		originalGlTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		if (HasExtension("GL_EXT_texture_filter_anisotropic"))
		{
			originalGlTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, 8); // or a gun's barrel turns to mush
		}
		// Keep alpha-tested silhouettes exact. Initial loading, the fallback
		// renderer and normal play still start at the original resolution.
		int first = 0;
		if (restoringModels && !cutout && lightProgram)
			while ((std::max(texture.m_X,texture.m_Y) >> first) > 512)
				++first;
		UploadLevels(texture,levels.get(),first,int(texture.m_LevelSizes.size()));
	}

	// Selects the corners of a model, with one of its UV maps, and likewise hands them over first if needed.
	static bool BindCorners(model::CustomModel& customModel, size_t uvMap)
	{
		if (customModel.m_Buffer != 0)
		{
			bindBuffer(GL_ARRAY_BUFFER, customModel.m_Buffer);
		}
		else
		{
			const auto corners = customModel.m_Corners.Look();
			if (!corners)
			{
				return false;
			}
			genBuffers(1, &customModel.m_Buffer);
			bindBuffer(GL_ARRAY_BUFFER, customModel.m_Buffer);
			bufferData(GL_ARRAY_BUFFER, customModel.m_Corners.m_Size, corners.get(), GL_STATIC_DRAW);
		}
		const auto after = [&](size_t floats) { return reinterpret_cast<void*>(customModel.m_CornerCount * floats * sizeof(float)); };
		originalGlVertexPointer(3, GL_FLOAT, VERTEX_POINTER_STRIDE, after(0));
		originalGlNormalPointer(GL_FLOAT, 0, after(4));
		originalGlTexCoordPointer(2, GL_FLOAT, 0, after(7 + uvMap * 2));
		for (int i = 0; customModel.m_Bends && i < 2; i++)
		{
			SelectLayer(GL_TEXTURE0 + shareLayers[i]);
			originalGlEnableClientState(GL_TEXTURE_COORD_ARRAY);
			originalGlTexCoordPointer(4, GL_FLOAT, 8 * sizeof(float),
									  static_cast<char*>(after(7 + customModel.m_UVs.size() * 2)) + i * 4 * sizeof(float));
		}
		SelectLayer(GL_TEXTURE0);
		bindBuffer(GL_ARRAY_BUFFER, 0);
		return true;
	}

	// Draws a whole model or, given a part, the objects that take the place of that part.
	static void DrawReplacement(model::CustomModel& customModel, int first, const shapes::PartReplacement* part = nullptr)
	{
		CanBend();
		drewModels = true;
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
		originalGlEnableClientState(GL_TEXTURE_COORD_ARRAY);
		originalGlEnableClientState(GL_NORMAL_ARRAY);
		if (!BindCorners(customModel, part && part->m_UVMap < customModel.m_UVs.size() ? part->m_UVMap : 0))
		{
			return;
		}

		originalGlEnable(GL_TEXTURE_2D);
		if (lightProgram != 0)
		{
			GLint lights[8]{};
			for (int i = 0; i < 8; i++)
			{
				lights[i] = originalGlIsEnabled(GL_LIGHT0 + i);
			}
			useProgram(lightProgram);
			uniform1iv(lightsLocation, 8, lights);
			uniform1i(fogLocation, !effectUVs.empty() && state.m_Buffer == 0);
			uniform1i(bendsLocation, false);
		}
		else
		{
			originalGlTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
		}

		const auto drawTriangles = [&](size_t pieceIndex, int firstCorner, int cornerCount, size_t colour)
		{
			auto& piece = customModel.m_Pieces[pieceIndex];
			for (int i = lightProgram != 0 ? model::TextureCount : 1; i-- > 0;)
			{
				SelectLayer(GL_TEXTURE0 + textureLayers[i]);
				BindTexture(piece.m_Textures[i == model::Colour ? colour : i],i == model::Colour && piece.m_Cutoff > 0);
			}
			if (lightProgram != 0)
			{
				uniform1f(cutoffLocation, piece.m_Cutoff);
			}
			originalGlDrawArrays(GL_TRIANGLES, firstCorner, cornerCount);
		};
		const auto applySliders = [&]
		{
			originalGlScalef(customModel.m_Scale.x, customModel.m_Scale.y, customModel.m_Scale.z);
			originalGlTranslatef(customModel.m_Translate.x, customModel.m_Translate.y, customModel.m_Translate.z);
			originalGlRotatef(customModel.m_Rotate.a, customModel.m_Rotate.b, customModel.m_Rotate.c, customModel.m_Rotate.d);
		};
		if (part)
		{
			bool isBentDrawn{ false };
			for (const auto& object : part->m_Objects)
			{
				if (shapes::IsDue(object))
				{
					if (object.m_Bend) // then CanBend said yes
					{
						const auto& bones = object.m_Bend->m_Bones;
						uniform1i(bendsLocation, true);
						uniform4fv(bonesLocation, bones.size() * 3, &bones[0]._11);
						isBentDrawn = true;
					}
					originalGlPushMatrix();
					originalGlMultMatrixf(&object.m_Placement._11);
					applySliders();
					drawTriangles(object.m_Piece->m_Piece, object.m_Piece->m_First, object.m_Piece->m_Count, object.m_Colour);
					originalGlPopMatrix();
					if (object.m_Bend)
					{
						uniform1i(bendsLocation, false);
					}
				}
			}
			shapes::areBentDrawn |= isBentDrawn;
			return;
		}
		applySliders();
		for (size_t i = 0; i < customModel.m_Pieces.size(); i++)
		{
			drawTriangles(i, customModel.m_Pieces[i].m_First, customModel.m_Pieces[i].m_Count, model::Colour);
		}
	}

	glDrawArrays originalGlDrawArrays{ reinterpret_cast<glDrawArrays>(0) };
	void __stdcall glDrawArraysHook(int mode, int first, int count)
	{
		PLOG_VERBOSE << std::format("Mode: {0}, First: {1}, Count: {2}",
									mode, first, count);
		if (const auto* part = compressedTexImage2D ? shapes::currentReplacement : nullptr)
		{
			// The game draws a part once for each of its textures. Everything of ours takes the place of the first time.
			static const shapes::PartReplacement nothing;
			shapes::currentReplacement = &nothing;
			if (std::any_of(part->m_Objects.begin(), part->m_Objects.end(), shapes::IsDue))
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

		if (customModel && compressedTexImage2D && customModel->m_SucessfullyLoadedModel && customModel->m_TexturesLeft == 0)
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

	void __stdcall glBindTextureHook(int target, int texture)
	{
		if (target == GL_TEXTURE_2D && !inImGuiRender && isNewContext)
		{
			isNewContext = false;
			FindExtensions();
			lightPending = true;
		}
		return originalGlBindTexture(target, texture);
	}

	glTexParameteri originalGlTexParameteri{ reinterpret_cast<glTexParameteri>(0) };
	glTexEnvi originalGlTexEnvi{ reinterpret_cast<glTexEnvi>(0) };
	glEnable originalGlEnable{ reinterpret_cast<glEnable>(0) };
	glDeleteTextures originalGlDeleteTextures{ nullptr };
	glGetIntegerv originalGlGetIntegerv{ nullptr };
	glGetString originalGlGetString{ nullptr };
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
