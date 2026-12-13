// Compiled by each project, with its own framework.h
#include "framework.h"
#include "Settings.h"

#include <ShlObj.h>
#include <Shlwapi.h>
#include <algorithm>
#include <cwctype>

#pragma comment(lib, "shlwapi.lib")

namespace
{
	constexpr const wchar_t* kIniFileName = L"MenuTools.ini";
	constexpr const wchar_t* kPortableFlagFile = L"portable.txt";

	// Keys of the [MenuItems] section, in the order of MenuItemId
	constexpr const wchar_t* kMenuItemKeys[MT_ITEM_ID_COUNT] = {
		L"Priority",
		L"Transparency",
		L"AlwaysOnTop",
		L"MinimizeToTray",
		L"RollUp"
	};

	// Reads the order of the menu items from their names, separated by commas
	void ParseMenuOrder(const wchar_t* text, uint8_t (&order)[MT_ITEM_ID_COUNT])
	{
		uint8_t ids[MT_ITEM_ID_COUNT] = {};
		uint32_t count = 0;

		std::wstring list(text);
		size_t start = 0;
		while (start <= list.size() && count < MT_ITEM_ID_COUNT)
		{
			size_t comma = list.find(L',', start);
			if (comma == std::wstring::npos)
			{
				comma = list.size();
			}

			// Trim whitespace
			size_t first = start;
			size_t last = comma;
			while (first < last && iswspace(list[first]))
			{
				++first;
			}
			while (last > first && iswspace(list[last - 1]))
			{
				--last;
			}

			const std::wstring name = list.substr(first, last - first);
			for (uint8_t id = 0; id < MT_ITEM_ID_COUNT; ++id)
			{
				if (_wcsicmp(name.c_str(), kMenuItemKeys[id]) == 0)
				{
					ids[count++] = id;
					break;
				}
			}

			start = comma + 1;
		}

		// Unknown and repeated names are ignored, and the missing items go to the end
		NormalizeMenuOrder(ids, count, order);
	}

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

		// Anti-cheat software may unload the hook DLL and crash the game (issue #23)
		out.exclusions = {
			L"valorant-win64-shipping.exe",
			L"vgc.exe"
		};
	}

	bool Load(AppSettings& out)
	{
		LoadDefaults(out);

		const std::wstring iniPath = GetConfigFilePath(nullptr);
		if (!PathFileExistsW(iniPath.c_str()))
		{
			return false;
		}

		out.hideTrayIcon = GetPrivateProfileIntW(L"General", L"HideTrayIcon", 0, iniPath.c_str()) != 0;

		out.menuItemsMask = MT_ITEM_NONE;
		for (uint32_t id = 0; id < MT_ITEM_ID_COUNT; ++id)
		{
			if (GetPrivateProfileIntW(L"MenuItems", kMenuItemKeys[id], 1, iniPath.c_str()) != 0)
			{
				out.menuItemsMask |= MenuItemIdToFlag(id);
			}
		}

		wchar_t order[256] = {};
		GetPrivateProfileStringW(L"MenuItems", L"Order", L"", order, ARRAYSIZE(order), iniPath.c_str());
		ParseMenuOrder(order, out.menuOrder);

		out.middleClickAction = static_cast<uint32_t>(
			GetPrivateProfileIntW(L"Mouse", L"MiddleClickTitleBar", MT_MIDDLE_ROLL_UP, iniPath.c_str()));
		if (out.middleClickAction > MT_MIDDLE_ALWAYS_ON_TOP)
		{
			out.middleClickAction = MT_MIDDLE_ROLL_UP;
		}

		// Exclusions: only override the defaults if the section has a Count key
		const int count = static_cast<int>(GetPrivateProfileIntW(L"Exclusions", L"Count", -1, iniPath.c_str()));
		if (count >= 0)
		{
			out.exclusions.clear();
			const int capped = (count > static_cast<int>(MT_MAX_EXCLUSIONS)) ? static_cast<int>(MT_MAX_EXCLUSIONS) : count;
			for (int i = 0; i < capped; ++i)
			{
				wchar_t key[32] = {};
				swprintf_s(key, L"Item%d", i);
				wchar_t buf[MAX_PATH] = {};
				GetPrivateProfileStringW(L"Exclusions", key, L"", buf, MAX_PATH, iniPath.c_str());
				std::wstring norm = NormalizeProcessName(buf);
				if (!norm.empty())
				{
					out.exclusions.push_back(norm);
				}
			}
		}

		return true;
	}

	bool Save(const AppSettings& in)
	{
		const std::wstring iniPath = GetConfigFilePath(nullptr);

		WriteIniUInt(iniPath, L"General", L"HideTrayIcon", in.hideTrayIcon ? 1 : 0);

		for (uint32_t id = 0; id < MT_ITEM_ID_COUNT; ++id)
		{
			WriteIniUInt(iniPath, L"MenuItems", kMenuItemKeys[id], (in.menuItemsMask & MenuItemIdToFlag(id)) ? 1 : 0);
		}

		std::wstring order;
		for (uint8_t id : in.menuOrder)
		{
			if (id < MT_ITEM_ID_COUNT)
			{
				if (!order.empty())
				{
					order += L',';
				}
				order += kMenuItemKeys[id];
			}
		}
		WritePrivateProfileStringW(L"MenuItems", L"Order", order.c_str(), iniPath.c_str());

		WriteIniUInt(iniPath, L"Mouse", L"MiddleClickTitleBar", in.middleClickAction);

		// Clear the old exclusions before writing
		WritePrivateProfileSectionW(L"Exclusions", L"\0", iniPath.c_str());
		const size_t count = (in.exclusions.size() < MT_MAX_EXCLUSIONS) ? in.exclusions.size() : MT_MAX_EXCLUSIONS;
		WriteIniUInt(iniPath, L"Exclusions", L"Count", static_cast<uint32_t>(count));
		for (size_t i = 0; i < count; ++i)
		{
			wchar_t key[32] = {};
			swprintf_s(key, L"Item%zu", i);
			std::wstring norm = NormalizeProcessName(in.exclusions[i]);
			WritePrivateProfileStringW(L"Exclusions", key, norm.c_str(), iniPath.c_str());
		}

		return true;
	}

	void ToSharedConfig(const AppSettings& in, SharedConfig& out)
	{
		ZeroMemory(&out, sizeof(out));
		out.magic = MT_SHARED_CONFIG_MAGIC;
		out.structVersion = MT_SHARED_CONFIG_STRUCT_VERSION;
		out.menuItemsMask = in.menuItemsMask & MT_ITEM_ALL;
		NormalizeMenuOrder(in.menuOrder, MT_ITEM_ID_COUNT, out.menuOrder);
		out.middleClickAction = in.middleClickAction;

		uint32_t idx = 0;
		for (const std::wstring& item : in.exclusions)
		{
			if (idx >= MT_MAX_EXCLUSIONS)
			{
				break;
			}
			std::wstring norm = NormalizeProcessName(item);
			if (!norm.empty())
			{
				wcsncpy_s(out.exclusions[idx], MT_MAX_PROC_NAME, norm.c_str(), _TRUNCATE);
				++idx;
			}
		}
		out.exclusionCount = idx;
	}

	std::wstring NormalizeProcessName(const std::wstring& name)
	{
		// Trim whitespace
		size_t start = 0;
		while (start < name.size() && iswspace(name[start]))
		{
			++start;
		}
		size_t end = name.size();
		while (end > start && iswspace(name[end - 1]))
		{
			--end;
		}

		// Keep only the file name, if a full path was given
		std::wstring trimmed = name.substr(start, end - start);
		const size_t slash = trimmed.find_last_of(L"\\/");
		if (slash != std::wstring::npos)
		{
			trimmed = trimmed.substr(slash + 1);
		}

		std::transform(trimmed.begin(), trimmed.end(), trimmed.begin(), [](wchar_t c)
			{ return static_cast<wchar_t>(towlower(c)); });

		if (trimmed.size() >= MT_MAX_PROC_NAME)
		{
			trimmed.resize(MT_MAX_PROC_NAME - 1);
		}
		return trimmed;
	}
}
