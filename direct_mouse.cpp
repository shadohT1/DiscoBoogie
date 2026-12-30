#define NOMINMAX
#define DIRECTINPUT_VERSION 0x0500
#define CINTERFACE
#include <Windows.h>
#include <windowsx.h>
#include <dinput.h>
#include <algorithm>
#include "Detours/src/detours.h"
#include "user32.hpp"
#include "opengl.hpp"
#pragma comment(lib, "dxguid.lib")

namespace user32
{
	// Tribes reads buffered relative mouse data. If DirectInput already owns the mouse
	// when the plugin starts, the OS pointer can stay fixed and WM_MOUSEMOVE never arrives.
	static decltype(IDirectInputDeviceAVtbl::GetDeviceData) readData{};
	static DWORD menuThread{};
	static ImVec2 position{};
	static bool relative{};
	static POINT lastWindow{}, lastPoll{};
	static bool windowMoved{}, deviceMoved{};
	static ImVec2 pendingRaw{};
	static bool registeredMouse{};
	static bool pressed[5]{};

	// In DirectInput 5, instance numbers can include the axes (Button 0 is
	// instance 3 on a wheel mouse). Count just the buttons, as Tribes does.
	struct ButtonOrder
	{
		DWORD type;
		int index{ 0 };
		bool found{ false };
	};

	static BOOL CALLBACK FindButton(const DIDEVICEOBJECTINSTANCEA* object, void* context)
	{
		auto& order = *static_cast<ButtonOrder*>(context);
		if (object->dwType == order.type)
		{
			order.found = true;
			return DIENUM_STOP;
		}
		++order.index;
		return DIENUM_CONTINUE;
	}

	// Raw mouse registration is shared by the entire process. Never redirect
	// a mouse already registered by DirectInput, Tribes or another plugin.
	static bool CanChangeRegistration(HWND window, bool removing)
	{
		RAWINPUTDEVICE devices[32]{};
		UINT count = ARRAYSIZE(devices);
		UINT found = GetRegisteredRawInputDevices(devices, &count, sizeof(RAWINPUTDEVICE));
		if (found == UINT(-1))
			return false;
		for (UINT i = 0; i < found; ++i)
		{
			const auto& d = devices[i];
			if (d.usUsagePage != 1) continue;
			if (d.usUsage == 0) return false; // whole generic desktop page
			if (d.usUsage == 2)
				return removing && d.hwndTarget == window && d.dwFlags == 0;
		}
		return !removing;
	}

	void EndMenuMouse(HWND window)
	{
		if (registeredMouse && CanChangeRegistration(window, true))
		{
			RAWINPUTDEVICE mouse{ 1, 2, RIDEV_REMOVE, nullptr };
			RegisterRawInputDevices(&mouse, 1, sizeof(mouse));
		}
		registeredMouse = false;
	}

	static void MoveRelative(float dx, float dy)
	{
		const auto size = ImGui::GetIO().DisplaySize;
		position.x = std::clamp(position.x + dx, 0.f, std::max(0.f, size.x - 1));
		position.y = std::clamp(position.y + dy, 0.f, std::max(0.f, size.y - 1));
		relative = true;
		ImGui::GetIO().AddMousePosEvent(position.x, position.y);
	}

	static bool WindowMotion(POINT point)
	{
		const auto size = ImGui::GetIO().DisplaySize;
		const bool same = point.x == lastWindow.x && point.y == lastWindow.y;
		lastWindow = point;
		// A stationary position or a recenter from the game must not overwrite
		// a virtual cursor. Real Win32 motion can resume on the very next frame.
		const bool center = point.x == int(size.x) / 2 && point.y == int(size.y) / 2;
		if (deviceMoved || (relative && (same || center)))
			return false;
		windowMoved |= !same && !center;
		relative = false;
		position = { float(point.x), float(point.y) };
		return true;
	}

	bool FilterMenuMouse(UINT msg, WPARAM wParam, LPARAM lParam)
	{
		if (msg == WM_MOUSEMOVE)
			return !WindowMotion({ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) });
		if (registeredMouse && msg == WM_INPUT && GET_RAWINPUT_CODE_WPARAM(wParam) == RIM_INPUT)
		{
			RAWINPUT input{};
			UINT size = sizeof(input);
			if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, &input, &size,
				sizeof(RAWINPUTHEADER)) == sizeof(input) && input.header.dwType == RIM_TYPEMOUSE &&
				!(input.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE))
			{
				pendingRaw.x += float(input.data.mouse.lLastX);
				pendingRaw.y += float(input.data.mouse.lLastY);
			}
			// Forward WM_INPUT so the original window procedure can clean up.
		}
		return relative && (msg == WM_MOUSELEAVE || msg == WM_NCMOUSEMOVE);
	}

	void SubmitMenuPosition()
	{
		// The backend only polls outside the tracked client area. Detect a
		// moving system cursor even if no WM_MOUSEMOVE made it to the window.
		POINT cursor{};
		if (GetForegroundWindow() == gameHWND && GetCursorPos(&cursor) && ScreenToClient(gameHWND, &cursor))
		{
			if (!windowMoved && !deviceMoved && (cursor.x != lastPoll.x || cursor.y != lastPoll.y) && WindowMotion(cursor))
				ImGui::GetIO().AddMousePosEvent(position.x, position.y);
			lastPoll = cursor;
		}
		// Only fall back to raw movement if both primary paths were still.
		if (!windowMoved && !deviceMoved && (pendingRaw.x || pendingRaw.y))
			MoveRelative(pendingRaw.x, pendingRaw.y);
		if (relative)
			ImGui::GetIO().AddMousePosEvent(position.x, position.y);
		pendingRaw = {};
		windowMoved = deviceMoved = false;
	}

	static HRESULT WINAPI ReadData(IDirectInputDeviceA* device, DWORD size, DIDEVICEOBJECTDATA* data,
								   DWORD* count, DWORD flags)
	{
		const HRESULT result = readData(device, size, data, count, flags);
		if (!opengl::showImGuiMenu || GetCurrentThreadId() != menuThread || FAILED(result) ||
			size != sizeof(*data) || !data || !count || !*count || flags != 0)
			return result;

		DIDEVICEINSTANCEA info{ sizeof(info) };
		if (FAILED(IDirectInputDevice_GetDeviceInfo(device, &info)) || GET_DIDEVICE_TYPE(info.dwDevType) != DIDEVTYPE_MOUSE)
			return result;

		auto& io = ImGui::GetIO();
		DWORD keep = 0;
		for (DWORD i = 0; i < *count; ++i)
		{
			const auto& event = data[i];
			// Tribes enumerates objects into its own format. Button and axis offsets
			// need not be those of DIMOUSESTATE.
			DIDEVICEOBJECTINSTANCEA object{ sizeof(object) };
			if (FAILED(IDirectInputDevice_GetObjectInfo(device, &object, event.dwOfs, DIPH_BYOFFSET)))
			{
				data[keep++] = event;
				continue;
			}
			const float delta = static_cast<float>(static_cast<LONG>(event.dwData));
			if (object.guidType == GUID_XAxis || object.guidType == GUID_YAxis)
			{
				if (!windowMoved && delta != 0)
				{
					deviceMoved = true;
					const bool x = object.guidType == GUID_XAxis;
					MoveRelative(x ? delta : 0, x ? 0 : delta);
				}
			}
			else if (object.guidType == GUID_ZAxis)
				io.AddMouseWheelEvent(0.f, delta / WHEEL_DELTA);
			else if (object.dwType & DIDFT_BUTTON)
			{
				ButtonOrder order{ object.dwType };
				IDirectInputDevice_EnumObjects(device, FindButton, &order, DIDFT_BUTTON);
				const int button = order.found ? order.index : 5;
				const bool down = (event.dwData & 0x80) != 0;
				// Release a button the game had down before Insert. The low-level
				// hook also forwards releases when Win32 is handling the picker.
				if (!down && (button >= 5 || !pressed[button]))
					data[keep++] = event;
				else if (button < 5)
				{
					// A button by itself says nothing about the source of motion.
					io.AddMousePosEvent(position.x, position.y);
					io.AddMouseButtonEvent(button, down);
					pressed[button] = down;
				}
			}
			else
				data[keep++] = event;
		}
		*count = keep;
		return result;
	}

	void BeginMenuMouse(HWND window)
	{
		relative = false;
		windowMoved = deviceMoved = false;
		pendingRaw = {};
		for (bool& button : pressed)
			button = false;
		menuThread = GetCurrentThreadId();
		RECT client{};
		GetClientRect(window, &client);
		position = ImVec2(client.right * .5f, client.bottom * .5f);
		POINT cursor;
		if (GetCursorPos(&cursor) && ScreenToClient(window, &cursor) && PtInRect(&client, cursor))
			position = ImVec2(static_cast<float>(cursor.x), static_cast<float>(cursor.y));
		lastWindow = lastPoll = { LONG(position.x), LONG(position.y) };
		if (CanChangeRegistration(window, false))
		{
			// Foreground only, no suppression of normal mouse messages.
			RAWINPUTDEVICE mouse{ 1, 2, 0, window };
			registeredMouse = RegisterRawInputDevices(&mouse, 1, sizeof(mouse)) != FALSE;
		}
		if (readData)
			return;

		// Resolve the same DirectInput 5 interface Tribes uses, even for devices
		// acquired before our DLL loaded. Never acquire or reconfigure a device.
		const auto module = GetModuleHandleW(L"dinput.dll");
		if (!module)
			return;
		auto create = reinterpret_cast<decltype(&DirectInputCreateA)>(GetProcAddress(module, "DirectInputCreateA"));
		IDirectInputA* input{};
		if (!create || FAILED(create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, &input, nullptr)))
			return;
		IDirectInputDeviceA* mouse{};
		if (SUCCEEDED(IDirectInput_CreateDevice(input, GUID_SysMouse, &mouse, nullptr)))
		{
			readData = mouse->lpVtbl->GetDeviceData;
			if (DetourTransactionBegin() == NO_ERROR)
			{
				DetourUpdateThread(GetCurrentThread());
				DetourAttach(&(PVOID&)readData, ReadData);
				if (DetourTransactionCommit() != NO_ERROR)
					readData = nullptr;
			}
			else
				readData = nullptr;
			IDirectInputDevice_Release(mouse);
		}
		IDirectInput_Release(input);
	}
}
