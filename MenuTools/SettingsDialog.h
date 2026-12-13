#pragma once

#include "MenuCommon/Settings.h"

// Settings window of MenuTools (issue #22)
namespace SettingsDialog
{
	// Called when the user applies the settings (OK or Apply), after they are saved
	typedef void (*ApplyCallback)(const AppSettings& settings);

	// Shows the window (only one at a time); the settings and the startup task are saved by the window
	void Show(HINSTANCE hInstance, HWND hParent, AppSettings& settings, ApplyCallback onApply);
	BOOL IsOpen();
}
