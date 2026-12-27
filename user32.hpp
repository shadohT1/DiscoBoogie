#pragma once

#include <Windows.h>

namespace user32
{
	extern HWND gameHWND;

	LRESULT WINAPI CustomWindowProcCallback(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
	extern WNDPROC originalWNDPROCCallBack;

	void AttachToGameWindow(void);

	typedef HHOOK(__stdcall* SetWindowsHookExW)(int idHook, HOOKPROC lpfn, HINSTANCE hmod, DWORD dwThreadId);
	extern SetWindowsHookExW originalSetWindowsHookExW;
	HHOOK __stdcall SetWindowsHookExWHook(int idHook, HOOKPROC lpfn, HINSTANCE hmod, DWORD dwThreadId);
}
