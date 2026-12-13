// Compiled by each project, with its own framework.h
#include "framework.h"
#include "Settings.h"

#include <ShlObj.h>
#include <Shlwapi.h>

#pragma comment(lib, "shlwapi.lib")

namespace
{
	constexpr const wchar_t* kIniFileName = L"MenuTools.ini";
	constexpr const wchar_t* kPortableFlagFile = L"portable.txt";
}

namespace SettingsManager
{
	std::wstring GetExeDirectory()
	{
		wchar_t path[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, path, MAX_PATH);
		wchar_t* slash = wcsrchr(path, L'\\');
		if (slash)
		{
			*slash = L'\0';
		}
		return std::wstring(path);
	}

	std::wstring GetConfigFilePath(bool* outIsPortable)
	{
		const std::wstring exeDir = GetExeDirectory();
		const std::wstring localIni = exeDir + L"\\" + kIniFileName;
		const std::wstring portableFlag = exeDir + L"\\" + kPortableFlagFile;

		if (PathFileExistsW(localIni.c_str()) || PathFileExistsW(portableFlag.c_str()))
		{
			if (outIsPortable)
			{
				*outIsPortable = true;
			}
			return localIni;
		}

		if (outIsPortable)
		{
			*outIsPortable = false;
		}

		PWSTR appDataPath = nullptr;
		std::wstring dir;
		if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &appDataPath)) && appDataPath)
		{
			dir = std::wstring(appDataPath) + L"\\MenuTools";
			CoTaskMemFree(appDataPath);
		}
		else
		{
			dir = exeDir;
		}

		CreateDirectoryW(dir.c_str(), nullptr);
		return dir + L"\\" + kIniFileName;
	}

	std::wstring GetConfigDirectory()
	{
		std::wstring path = GetConfigFilePath(nullptr);
		const size_t pos = path.find_last_of(L'\\');
		if (pos != std::wstring::npos)
		{
			return path.substr(0, pos);
		}
		return GetExeDirectory();
	}
}
