// dllmain.cpp : Defines the entry point for the DLL application.

#include <Windows.h>
#include <cstdio>

#include <plog/Log.h>
#include <plog/Init.h>
#include <plog/Formatters/TxtFormatter.h>
#include <plog/Appenders/ColorConsoleAppender.h>

#include "Detours/src/detours.h"
//#include "stb/stb_image.h"
#include "imgui/imgui.h"
#include "imgui/backends/imgui_impl_opengl2.h"
#include "imgui/backends/imgui_impl_win32.h"

#include "user32.hpp"
#include "opengl.hpp"

#include "fingerprint.hpp"
#include "model.hpp"
#include "shapes.hpp"

DWORD WINAPI OnDLLProcessAttach(LPVOID)
{
#ifdef _DEBUG
	AllocConsole();
	freopen("CONOUT$", "w", stdout);
	static plog::ColorConsoleAppender<plog::TxtFormatter> consoleAppender;
	plog::init(plog::debug, &consoleAppender);
#endif
	PLOG_INFO << "Successfully Injected DLL.";

	// The game keeps running on its own thread, so prepare everything that a hook uses before installing it.
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();

	ImGuiIO& io = ImGui::GetIO();
	io.IniFilename = NULL;  // disable ini loading

	fingerprint::drawarrays::Initialise();
	model::Initialise();

	DetourTransactionBegin();
	DetourUpdateThread(GetCurrentThread());

	auto moduleUser32 = GetModuleHandle("User32.dll");
	if (moduleUser32)
	{
		PLOG_INFO << "Successfully found User32.dll module";

		user32::originalSetWindowsHookExW = reinterpret_cast<user32::SetWindowsHookExW>(GetProcAddress(moduleUser32, "SetWindowsHookExW"));
		DetourAttach(&(PVOID&)user32::originalSetWindowsHookExW, user32::SetWindowsHookExWHook);
	}
	else
	{
		PLOG_ERROR << "Failed to find User32.dll module";
	}

	auto moduleOpenGL32 = GetModuleHandle("opengl32.dll");

	if (moduleOpenGL32)
	{
		PLOG_INFO << "Successfully found OpenGL32.dll module";

		opengl::originalWglSwapBuffers = reinterpret_cast<opengl::wglSwapBuffers>(GetProcAddress(moduleOpenGL32, "wglSwapBuffers"));
		DetourAttach(&(PVOID&)opengl::originalWglSwapBuffers, opengl::wglSwapBuffersHook);

		opengl::originalWglMakeCurrent = reinterpret_cast<opengl::wglMakeCurrent>(GetProcAddress(moduleOpenGL32, "wglMakeCurrent"));
		DetourAttach(&(PVOID&)opengl::originalWglMakeCurrent, opengl::wglMakeCurrentHook);

		opengl::originalGlDrawArrays = reinterpret_cast<opengl::glDrawArrays>(GetProcAddress(moduleOpenGL32, "glDrawArrays"));
		DetourAttach(&(PVOID&)opengl::originalGlDrawArrays, opengl::glDrawArraysHook);

		opengl::originalGlDrawElements = reinterpret_cast<opengl::glDrawElements>(GetProcAddress(moduleOpenGL32, "glDrawElements"));
		DetourAttach(&(PVOID&)opengl::originalGlDrawElements, opengl::glDrawElementsHook);

		opengl::originalGlEnableClientState = reinterpret_cast<opengl::glEnableClientState>(GetProcAddress(moduleOpenGL32, "glEnableClientState"));
		DetourAttach(&(PVOID&)opengl::originalGlEnableClientState, opengl::glEnableClientStateHook);

		opengl::originalGlDisableClientState = reinterpret_cast<opengl::glDisableClientState>(GetProcAddress(moduleOpenGL32, "glDisableClientState"));
		DetourAttach(&(PVOID&)opengl::originalGlDisableClientState, opengl::glDisableClientStateHook);

		opengl::originalGlVertexPointer = reinterpret_cast<opengl::glVertexPointer>(GetProcAddress(moduleOpenGL32, "glVertexPointer"));
		DetourAttach(&(PVOID&)opengl::originalGlVertexPointer, opengl::glVertexPointerHook);

		opengl::originalGlTexCoordPointer = reinterpret_cast<opengl::glTexCoordPointer>(GetProcAddress(moduleOpenGL32, "glTexCoordPointer"));
		DetourAttach(&(PVOID&)opengl::originalGlTexCoordPointer, opengl::glTexCoordPointerHook);

		opengl::originalGlNormalPointer = reinterpret_cast<opengl::glNormalPointer>(GetProcAddress(moduleOpenGL32, "glNormalPointer"));
		DetourAttach(&(PVOID&)opengl::originalGlNormalPointer, opengl::glNormalPointerHook);

		opengl::originalGlRotatef = reinterpret_cast<opengl::glRotatef>(GetProcAddress(moduleOpenGL32, "glRotatef"));
		opengl::originalGlTranslatef = reinterpret_cast<opengl::glTranslatef>(GetProcAddress(moduleOpenGL32, "glTranslatef"));
		opengl::originalGlScalef = reinterpret_cast<opengl::glScalef>(GetProcAddress(moduleOpenGL32, "glScalef"));

		opengl::originalGlGenTextures = reinterpret_cast<opengl::glGenTextures>(GetProcAddress(moduleOpenGL32, "glGenTextures"));
		opengl::originalGlBindTexture = reinterpret_cast<opengl::glBindTexture>(GetProcAddress(moduleOpenGL32, "glBindTexture"));
		DetourAttach(&(PVOID&)opengl::originalGlBindTexture, opengl::glBindTextureHook);
		opengl::originalGlTexImage2D = reinterpret_cast<opengl::glTexImage2D>(GetProcAddress(moduleOpenGL32, "glTexImage2D"));

		opengl::originalGlTexParameteri = reinterpret_cast<opengl::glTexParameteri>(GetProcAddress(moduleOpenGL32, "glTexParameteri"));
		opengl::originalGlTexEnvi = reinterpret_cast<opengl::glTexEnvi>(GetProcAddress(moduleOpenGL32, "glTexEnvi"));
		opengl::originalGlEnable = reinterpret_cast<opengl::glEnable>(GetProcAddress(moduleOpenGL32, "glEnable"));
		opengl::originalGlDeleteTextures = reinterpret_cast<opengl::glDeleteTextures>(GetProcAddress(moduleOpenGL32, "glDeleteTextures"));
		opengl::originalGlGetIntegerv = reinterpret_cast<opengl::glGetIntegerv>(GetProcAddress(moduleOpenGL32, "glGetIntegerv"));
		opengl::originalGlIsEnabled = reinterpret_cast<opengl::glIsEnabled>(GetProcAddress(moduleOpenGL32, "glIsEnabled"));
		opengl::originalGlPushClientAttrib = reinterpret_cast<opengl::glPushClientAttrib>(GetProcAddress(moduleOpenGL32, "glPushClientAttrib"));
		opengl::originalGlPopClientAttrib = reinterpret_cast<opengl::glPopClientAttrib>(GetProcAddress(moduleOpenGL32, "glPopClientAttrib"));
		opengl::originalGlPushAttrib = reinterpret_cast<opengl::glPushAttrib>(GetProcAddress(moduleOpenGL32, "glPushAttrib"));
		opengl::originalGlPopAttrib = reinterpret_cast<opengl::glPopAttrib>(GetProcAddress(moduleOpenGL32, "glPopAttrib"));
		opengl::originalGlMatrixMode = reinterpret_cast<opengl::glMatrixMode>(GetProcAddress(moduleOpenGL32, "glMatrixMode"));
		opengl::originalGlPushMatrix = reinterpret_cast<opengl::glPushMatrix>(GetProcAddress(moduleOpenGL32, "glPushMatrix"));
		opengl::originalGlPopMatrix = reinterpret_cast<opengl::glPopMatrix>(GetProcAddress(moduleOpenGL32, "glPopMatrix"));
		opengl::originalGlMultMatrixf = reinterpret_cast<opengl::glMultMatrixf>(GetProcAddress(moduleOpenGL32, "glMultMatrixf"));
		opengl::originalGlDisable = reinterpret_cast<opengl::glDisable>(GetProcAddress(moduleOpenGL32, "glDisable"));
	}
	else
	{
		PLOG_ERROR << "Failed to find OpenGL32.dll module";
	}

	shapes::AttachHook();

	const LONG error = DetourTransactionCommit();
	if (error != NO_ERROR)
	{
		PLOG_ERROR << "Failed to install the hooks, error " << error;
	}
	return 0;
}

BOOL APIENTRY DllMain( HMODULE hModule,
                       DWORD  ul_reason_for_call,
                       LPVOID lpReserved
                     )
{
    switch (ul_reason_for_call)
    {
    case DLL_PROCESS_ATTACH:
	{
		// The game calls our hooks until it exits, so never let the DLL be unloaded.
		HMODULE pinned;
		GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCSTR)hModule, &pinned);

		HANDLE thread = CreateThread(NULL, 0, OnDLLProcessAttach, NULL, 0, NULL);
		if (thread)
		{
			CloseHandle(thread);
		}
		break;
	}
    case DLL_THREAD_ATTACH:
    case DLL_THREAD_DETACH:
    case DLL_PROCESS_DETACH:
        break;
    }
    return TRUE;
}

