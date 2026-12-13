#pragma once

#include <string>
#include <vector>
#include "SharedConfig.h"

// Keyboard shortcut: modifiers (MOD_CONTROL, MOD_ALT, MOD_SHIFT, MOD_WIN) and virtual key (0 = none)
struct HotkeyBinding
{
	UINT modifiers = 0;
	UINT vk = 0;

	bool IsBound() const
	{
		return vk != 0;
	}
};

// Actions of the keyboard shortcuts, run on the window in the foreground (issue #10)
enum HotkeyAction
{
	HK_ALWAYS_ON_TOP,
	HK_MINIMIZE_TO_TRAY,
	HK_ROLL_UP,
	HK_TRANSPARENCY_MORE,
	HK_TRANSPARENCY_LESS,
	HK_TRANSPARENCY_RESET,
	HK_COUNT
};

// Settings of the application, kept in the INI file
struct AppSettings
{
	// [General] HideTrayIcon: 1 hides the tray icon, like the -hide flag (issue #17)
	bool hideTrayIcon = false;

	// [General] EnableHelperX64, EnableHelperX86: 1 starts the helper process of the architecture, so MenuTools works in
	// its programs too (x86 on x64; x64 and x86 on ARM64)
	bool enableHelperX64 = true;
	bool enableHelperX86 = true;

	// [MenuItems] Priority, Transparency, AlwaysOnTop, MinimizeToTray, RollUp: 1 shows the item in the system menu
	uint32_t menuItemsMask = MT_ITEM_ALL;

	// [MenuItems] Order: the same names, separated by commas, in the order of the items in the menu
	uint8_t menuOrder[MT_ITEM_ID_COUNT] = { MT_ITEM_ID_PRIORITY, MT_ITEM_ID_TRANSPARENCY, MT_ITEM_ID_ALWAYS_ON_TOP, MT_ITEM_ID_MINIMIZE_TO_TRAY, MT_ITEM_ID_ROLL_UP };

	// [Mouse] MiddleClickTitleBar: 0 = disabled, 1 = roll-up, 2 = minimize to tray, 3 = always on top
	uint32_t middleClickAction = MT_MIDDLE_ROLL_UP;

	// [Shortcuts] AlwaysOnTop, MinimizeToTray, RollUp, IncreaseTransparency, DecreaseTransparency, ResetTransparency:
	// the modifiers and the key, separated by '+' (Ctrl+Alt+T, for example), or empty for none
	HotkeyBinding hotkeys[HK_COUNT];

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

	// Text of a keyboard shortcut, as kept in the INI file (Ctrl+Alt+T, for example); empty for none
	std::wstring FormatHotkey(const HotkeyBinding& hotkey);
	HotkeyBinding ParseHotkey(const std::wstring& text);
}
