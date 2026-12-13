#pragma once

#include <string>
#include "SharedConfig.h"

// Settings of the application, kept in the INI file
struct AppSettings
{
	// [Mouse] MiddleClickTitleBar: 0 = disabled, 1 = roll-up, 2 = minimize to tray, 3 = always on top
	uint32_t middleClickAction = MT_MIDDLE_ROLL_UP;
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
}
