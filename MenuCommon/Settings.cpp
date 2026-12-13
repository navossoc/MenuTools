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

	void WriteIniUInt(const std::wstring& path, const wchar_t* section, const wchar_t* key, uint32_t value)
	{
		wchar_t buf[32] = {};
		swprintf_s(buf, L"%u", value);
		WritePrivateProfileStringW(section, key, buf, path.c_str());
	}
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

	void LoadDefaults(AppSettings& out)
	{
		out = AppSettings{};
	}

	bool Load(AppSettings& out)
	{
		LoadDefaults(out);

		const std::wstring iniPath = GetConfigFilePath(nullptr);
		if (!PathFileExistsW(iniPath.c_str()))
		{
			return false;
		}

		out.middleClickAction = static_cast<uint32_t>(
			GetPrivateProfileIntW(L"Mouse", L"MiddleClickTitleBar", MT_MIDDLE_ROLL_UP, iniPath.c_str()));
		if (out.middleClickAction > MT_MIDDLE_ALWAYS_ON_TOP)
		{
			out.middleClickAction = MT_MIDDLE_ROLL_UP;
		}

		return true;
	}

	bool Save(const AppSettings& in)
	{
		const std::wstring iniPath = GetConfigFilePath(nullptr);

		WriteIniUInt(iniPath, L"Mouse", L"MiddleClickTitleBar", in.middleClickAction);

		return true;
	}

	void ToSharedConfig(const AppSettings& in, SharedConfig& out)
	{
		ZeroMemory(&out, sizeof(out));
		out.magic = MT_SHARED_CONFIG_MAGIC;
		out.structVersion = MT_SHARED_CONFIG_STRUCT_VERSION;
		out.middleClickAction = in.middleClickAction;
	}
}
