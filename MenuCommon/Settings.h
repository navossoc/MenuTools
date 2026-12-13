#pragma once

#include <string>
#include <vector>
#include "SharedConfig.h"

// Settings of the application, kept in the INI file
struct AppSettings
{
	// [General] HideTrayIcon: 1 hides the tray icon, like the -hide flag (issue #17)
	bool hideTrayIcon = false;

	// [MenuItems] Priority, Transparency, AlwaysOnTop, MinimizeToTray, RollUp: 1 shows the item in the system menu
	uint32_t menuItemsMask = MT_ITEM_ALL;

	// [Mouse] MiddleClickTitleBar: 0 = disabled, 1 = roll-up, 2 = minimize to tray, 3 = always on top
	uint32_t middleClickAction = MT_MIDDLE_ROLL_UP;

	// [Exclusions] Count and Item0..ItemN: processes where the hook DLL is not loaded (issue #23)
	std::vector<std::wstring> exclusions;
};

namespace SettingsManager
{
	std::wstring GetExeDirectory();
	std::wstring GetConfigFilePath(bool* outIsPortable = nullptr);
	std::wstring GetConfigDirectory();

	void LoadDefaults(AppSettings& out);
	bool Load(AppSettings& out);
	bool Save(const AppSettings& in);

	void ToSharedConfig(const AppSettings& in, SharedConfig& out);

	std::wstring NormalizeProcessName(const std::wstring& name);
}
