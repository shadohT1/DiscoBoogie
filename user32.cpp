#include "user32.hpp"
#include "opengl.hpp"
#include "imgui/imgui.h"
#include "imgui/backends/imgui_impl_win32.h"
#include <plog/Log.h>
#include <atomic>
#include "Detours/src/detours.h"

namespace user32
{
	HWND gameHWND{ nullptr };
	static std::atomic<HOOKPROC> originalMouseLLHook{ nullptr };

	WNDPROC originalWNDPROCCallBack{ nullptr };
	static RECT previousClip{};
	static bool restoreClip{ false };
	static bool menuCaptured{ false };
	static auto setPosition = &::SetCursorPos;

	static BOOL WINAPI SetPosition(int x, int y)
	{
		// Ignore recentering by the game thread during menu navigation.
		if (opengl::showImGuiMenu && GetActiveWindow() == gameHWND && gameHWND)
			return TRUE;
		return setPosition(x, y);
	}

	void UpdateMenuCursor()
	{
		if (opengl::showImGuiMenu && gameHWND && GetForegroundWindow() == gameHWND)
			ClipCursor(nullptr);
	}

	static void SetMenu(HWND window, bool open, bool losingFocus = false)
	{
		auto& io = ImGui::GetIO();
		if (open)
			BeginMenuMouse(window);
		io.MouseDrawCursor = open;
		opengl::showImGuiMenu.store(open, std::memory_order_release);
		if (open)
		{
			restoreClip = GetForegroundWindow() == window && GetClipCursor(&previousClip);
			UpdateMenuCursor();
			io.AddFocusEvent(true);
		}
		else
		{
			EndMenuMouse(window);
			// A drag can end after the overlay has stopped receiving messages.
			if (menuCaptured)
			{
				for (UINT up : { WM_LBUTTONUP, WM_RBUTTONUP, WM_MBUTTONUP })
					ImGui_ImplWin32_WndProcHandler(window, up, 0, 0);
				for (WORD button : { XBUTTON1, XBUTTON2 })
					ImGui_ImplWin32_WndProcHandler(window, WM_XBUTTONUP, MAKEWPARAM(0, button), 0);
				menuCaptured = false;
			}
			io.ClearEventsQueue();
			io.ClearInputKeys();
			io.ClearInputMouse();
			if (restoreClip && !losingFocus && GetForegroundWindow() == window)
				ClipCursor(&previousClip);
			restoreClip = false;
		}
	}

	static bool IsButtonUp(WPARAM msg)
	{
		return msg == WM_LBUTTONUP || msg == WM_RBUTTONUP || msg == WM_MBUTTONUP || msg == WM_XBUTTONUP;
	}

	static LRESULT CALLBACK MouseLLHookProxy(int nCode, WPARAM wParam, LPARAM lParam)
	{
		const HOOKPROC orig = originalMouseLLHook.load(std::memory_order_acquire);
		if (orig && (nCode < 0 || !opengl::showImGuiMenu.load(std::memory_order_acquire)))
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
		if (msg == WM_KEYDOWN && wParam == VK_INSERT)
		{
			if (!(HIWORD(lParam) & KF_REPEAT))
				SetMenu(hWnd, !opengl::showImGuiMenu);
			return 0;
		}
		if (msg == WM_KEYUP && wParam == VK_INSERT)
			return 0;
		if (opengl::showImGuiMenu && (msg == WM_KILLFOCUS || msg == WM_DESTROY))
			SetMenu(hWnd, false, true);

		if (opengl::showImGuiMenu.load(std::memory_order_acquire))
		{
			if (FilterMenuMouse(msg, wParam, lParam))
				return 0;
			const bool free = GetCapture() == nullptr;
			const auto handled = ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam);
			if (free && GetCapture() == hWnd)
				menuCaptured = true;
			if (handled)
			{
				return 1;
			}

			// Keep input meant for the menu away from the game, except releases of what was pressed before.
			const bool isMouse = msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST && !IsButtonUp(msg);
			const bool isKey = msg == WM_KEYDOWN || msg == WM_CHAR;
			if (isMouse || (isKey && io.WantCaptureKeyboard))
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
	static auto installA = &::SetWindowsHookExA;
	static HHOOK RegisterHook(SetWindowsHookExW install, int idHook, HOOKPROC lpfn, HINSTANCE hmod, DWORD dwThreadId)
	{
		if (idHook == WH_MOUSE_LL && lpfn != nullptr && lpfn != MouseLLHookProxy)
		{
			PLOG_INFO << "New WH_MOUSE_LL hook function found; wrapping with proxy";
			HOOKPROC prev = originalMouseLLHook.exchange(lpfn, std::memory_order_acq_rel);
			HHOOK hhook = install(idHook, MouseLLHookProxy, hmod, dwThreadId);
			if (!hhook)
			{
				originalMouseLLHook.store(prev, std::memory_order_release);
			}
			return hhook;
		}

		return install(idHook, lpfn, hmod, dwThreadId);
	}

	HHOOK WINAPI SetWindowsHookExWHook(int id, HOOKPROC fn, HINSTANCE module, DWORD thread)
	{
		return RegisterHook(originalSetWindowsHookExW, id, fn, module, thread);
	}

	static HHOOK WINAPI InstallA(int id, HOOKPROC fn, HINSTANCE module, DWORD thread)
	{
		return RegisterHook(installA, id, fn, module, thread);
	}

	void AttachMouseHooks()
	{
		originalSetWindowsHookExW = &::SetWindowsHookExW;
		DetourTransactionBegin();
		DetourUpdateThread(GetCurrentThread());
		DetourAttach(&(PVOID&)originalSetWindowsHookExW, SetWindowsHookExWHook);
		DetourAttach(&(PVOID&)installA, InstallA);
		DetourAttach(&(PVOID&)setPosition, SetPosition);
		if (DetourTransactionCommit() != NO_ERROR)
		{
			PLOG_ERROR << "Could not install menu mouse hooks";
		}
	}
}
