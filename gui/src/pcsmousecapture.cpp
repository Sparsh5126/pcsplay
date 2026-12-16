// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "pcsmousecapture.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

static HWND raw_input_hwnd = nullptr;

bool PcsMouseCaptureBegin(QWindow *window)
{
	HWND hwnd = reinterpret_cast<HWND>(window->winId());
	if(!hwnd)
		return false;

	// Raw input goes to this window while it's in the foreground (no RIDEV_INPUTSINK)
	if(raw_input_hwnd != hwnd)
	{
		RAWINPUTDEVICE device = {};
		device.usUsagePage = 0x01; // generic desktop
		device.usUsage = 0x02;     // mouse
		device.dwFlags = 0;
		device.hwndTarget = hwnd;
		if(!RegisterRawInputDevices(&device, 1, sizeof(device)))
			return false;
		raw_input_hwnd = hwnd;
	}

	// Pin the cursor to one pixel at the centre of the window, so clicks never land outside it
	RECT client;
	if(!GetClientRect(hwnd, &client))
		return true;
	POINT centre = { (client.right - client.left) / 2, (client.bottom - client.top) / 2 };
	ClientToScreen(hwnd, &centre);
	RECT clip = { centre.x, centre.y, centre.x + 1, centre.y + 1 };
	SetCursorPos(centre.x, centre.y);
	ClipCursor(&clip);
	return true;
}

void PcsMouseCaptureEnd()
{
	ClipCursor(nullptr);
}

bool PcsMouseRawDelta(void *message, int *dx, int *dy)
{
	const MSG *msg = static_cast<const MSG *>(message);
	if(msg->message != WM_INPUT)
		return false;
	RAWINPUT raw;
	UINT size = sizeof(raw);
	if(GetRawInputData(reinterpret_cast<HRAWINPUT>(msg->lParam), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1))
		return false;
	if(raw.header.dwType != RIM_TYPEMOUSE)
		return false;
	// Tablets and remote desktop report absolute positions; only relative motion is aiming
	if(raw.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)
		return false;
	*dx = raw.data.mouse.lLastX;
	*dy = raw.data.mouse.lLastY;
	return *dx != 0 || *dy != 0;
}

#else

bool PcsMouseCaptureBegin(QWindow *)
{
	return false;
}

void PcsMouseCaptureEnd()
{
}

bool PcsMouseRawDelta(void *, int *, int *)
{
	return false;
}

#endif
