#pragma once

#include "MenuCommon/Settings.h"

// Keyboard shortcuts, run on the window in the foreground (issue #10); registered by the primary process only
namespace Shortcuts
{
	// Registers the shortcuts of the settings for the window, in place of the ones registered before;
	// returns the number of shortcuts that could not be registered (used by another program)
	int Register(HWND hWnd, const AppSettings& settings);
	void Unregister(HWND hWnd);

	// Runs the shortcut of WM_HOTKEY; returns FALSE if it is not one of them
	BOOL OnHotkey(WPARAM id);
}
