#include "user32.hpp"
#include "opengl.hpp"
#include "imgui/imgui.h"
#include "imgui/backends/imgui_impl_win32.h"
#include <plog/Log.h>
#include <atomic>

namespace user32
{
	HWND gameHWND{ nullptr };
	static std::atomic<HOOKPROC> originalMouseLLHook{ nullptr };

	WNDPROC originalWNDPROCCallBack{ nullptr };

	static bool IsButtonUp(WPARAM msg)
	{
		return msg == WM_LBUTTONUP || msg == WM_RBUTTONUP || msg == WM_MBUTTONUP || msg == WM_XBUTTONUP;
	}

	static LRESULT CALLBACK MouseLLHookProxy(int nCode, WPARAM wParam, LPARAM lParam)
	{
		const HOOKPROC orig = originalMouseLLHook.load(std::memory_order_acquire);
		if (orig && !opengl::showImGuiMenu.load(std::memory_order_acquire))
		{
			return orig(nCode, wParam, lParam);
		}
		if (orig && IsButtonUp(wParam))
		{
			// Without this, a button held while the menu opens would stay pressed in the game.
			orig(nCode, wParam, lParam);
			return 0;
		}
		return CallNextHookEx(nullptr, nCode, wParam, lParam);
	}

	LRESULT WINAPI CustomWindowProcCallback(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		PLOG_VERBOSE << "CustomWindowProcCallback called";
		ImGuiIO& io = ImGui::GetIO();
		if (msg == WM_KEYDOWN)
		{
			PLOG_DEBUG << "Key down: " << wParam;
			const bool isRepeat = (HIWORD(lParam) & KF_REPEAT) != 0;
			if (wParam == VK_INSERT && !isRepeat)
			{
				PLOG_INFO << "Toggling ImGui menu";
				const bool next = !opengl::showImGuiMenu.load(std::memory_order_relaxed);
				io.MouseDrawCursor = next;
				if (!next)
				{
					io.AddFocusEvent(false); // ImGui won't see held keys and buttons being released, so clear them
				}
				opengl::showImGuiMenu.store(next, std::memory_order_release);
			}
		}

		if (opengl::showImGuiMenu.load(std::memory_order_acquire))
		{
			if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
			{
				return 1;
			}

			// Keep input meant for the menu away from the game, except releases of what was pressed before.
			const bool isMouse = msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST && !IsButtonUp(msg);
			const bool isKey = msg == WM_KEYDOWN || msg == WM_CHAR;
			if ((isMouse && io.WantCaptureMouse) || (isKey && io.WantCaptureKeyboard))
			{
				return 0;
			}
		}

		if (originalWNDPROCCallBack == nullptr)
		{
			return ::DefWindowProcW(hWnd, msg, wParam, lParam);
		}
		return ::CallWindowProcW(originalWNDPROCCallBack, hWnd, msg, wParam, lParam);
	}

	// Call this from the game's own thread. OpenGL replaces the window's message handler as well, and if both did so
	// at the same moment on different threads, one of the two would be lost.
	void AttachToGameWindow(void)
	{
		HWND window = nullptr;
		DWORD processId = 0;
		do // another program can have a window with the same title
		{
			window = FindWindowExA(NULL, window, NULL, "Tribes");
			GetWindowThreadProcessId(window, &processId);
		} while (window && processId != GetCurrentProcessId());

		if (window)
		{
			ImGui_ImplWin32_Init(window);
			originalWNDPROCCallBack = (WNDPROC)GetWindowLongW(window, GWL_WNDPROC);
			SetWindowLongW(window, GWL_WNDPROC, (LONG_PTR)CustomWindowProcCallback);
			gameHWND = window;
		}
	}

	SetWindowsHookExW originalSetWindowsHookExW{ nullptr };
	HHOOK __stdcall SetWindowsHookExWHook(int idHook, HOOKPROC lpfn, HINSTANCE hmod, DWORD dwThreadId) {
		PLOG_DEBUG << "SetWindowsHookExWHook called";

		if (idHook == WH_MOUSE_LL && lpfn != nullptr && lpfn != MouseLLHookProxy)
		{
			PLOG_INFO << "New WH_MOUSE_LL hook function found; wrapping with proxy";
			HOOKPROC prev = originalMouseLLHook.exchange(lpfn, std::memory_order_acq_rel);
			HHOOK hhook = originalSetWindowsHookExW(idHook, MouseLLHookProxy, hmod, dwThreadId);
			if (!hhook)
			{
				originalMouseLLHook.store(prev, std::memory_order_release);
			}
			return hhook;
		}

		return originalSetWindowsHookExW(idHook, lpfn, hmod, dwThreadId);
	}
}
