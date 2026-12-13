#pragma once

#include <string>

namespace SettingsManager
{
	std::wstring GetExeDirectory();
	std::wstring GetConfigFilePath(bool* outIsPortable = nullptr);
	std::wstring GetConfigDirectory();
}
