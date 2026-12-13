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

	// Keys of the [Shortcuts] section, in the order of HotkeyAction
	constexpr const wchar_t* kHotkeyKeys[HK_COUNT] = {
		L"AlwaysOnTop",
		L"MinimizeToTray",
		L"RollUp",
		L"IncreaseTransparency",
		L"DecreaseTransparency",
		L"ResetTransparency"
	};

	// Names of the modifiers of a shortcut, in the order they are written
	const struct
	{
		UINT modifier;
		const wchar_t* name;
	} kModifierNames[] = {
		{ MOD_WIN, L"Win" },
		{ MOD_CONTROL, L"Ctrl" },
		{ MOD_ALT, L"Alt" },
		{ MOD_SHIFT, L"Shift" }
	};

	// Names of the keys other than letters, digits, F1-F24 and Num0-Num9; the other keys are written by their
	// virtual key code (0xBA, for example). Not the names of GetKeyNameText, which depend on the language
	const struct
	{
		UINT vk;
		const wchar_t* name;
	} kKeyNames[] = {
		{ VK_SPACE, L"Space" },
		{ VK_RETURN, L"Enter" },
		{ VK_TAB, L"Tab" },
		{ VK_BACK, L"Backspace" },
		{ VK_ESCAPE, L"Esc" },
		{ VK_INSERT, L"Insert" },
		{ VK_DELETE, L"Delete" },
		{ VK_HOME, L"Home" },
		{ VK_END, L"End" },
		{ VK_PRIOR, L"PageUp" },
		{ VK_NEXT, L"PageDown" },
		{ VK_LEFT, L"Left" },
		{ VK_UP, L"Up" },
		{ VK_RIGHT, L"Right" },
		{ VK_DOWN, L"Down" },
		{ VK_PAUSE, L"Pause" },
		{ VK_SNAPSHOT, L"PrintScreen" },
		{ VK_MULTIPLY, L"NumMultiply" },
		{ VK_ADD, L"NumAdd" },
		{ VK_SUBTRACT, L"NumSubtract" },
		{ VK_DECIMAL, L"NumDecimal" },
		{ VK_DIVIDE, L"NumDivide" },
		{ VK_OEM_PLUS, L"Plus" },
		{ VK_OEM_MINUS, L"Minus" },
		{ VK_OEM_COMMA, L"Comma" },
		{ VK_OEM_PERIOD, L"Period" }
	};

	std::wstring Trim(const std::wstring& text)
	{
		size_t first = 0;
		size_t last = text.size();
		while (first < last && iswspace(text[first]))
		{
			++first;
		}
		while (last > first && iswspace(text[last - 1]))
		{
			--last;
		}
		return text.substr(first, last - first);
	}

	std::wstring FormatKey(UINT vk)
	{
		wchar_t buf[16] = {};
		if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9'))
		{
			buf[0] = static_cast<wchar_t>(vk);
		}
		else if (vk >= VK_F1 && vk <= VK_F24)
		{
			swprintf_s(buf, L"F%u", vk - VK_F1 + 1);
		}
		else if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9)
		{
			swprintf_s(buf, L"Num%u", vk - VK_NUMPAD0);
		}
		else
		{
			for (const auto& key : kKeyNames)
			{
				if (key.vk == vk)
				{
					return key.name;
				}
			}
			swprintf_s(buf, L"0x%02X", vk);
		}
		return buf;
	}

	// Returns 0 if the name is not known
	UINT ParseKey(const std::wstring& name)
	{
		if (name.empty())
		{
			return 0;
		}
		if (name.size() == 1 && iswalnum(name[0]) && name[0] < 0x80)
		{
			return towupper(name[0]);
		}

		unsigned int number = 0;
		wchar_t extra = 0;
		if ((name[0] == L'F' || name[0] == L'f') && swscanf_s(name.c_str() + 1, L"%u%c", &number, &extra, 1) == 1 &&
			number >= 1 && number <= 24)
		{
			return VK_F1 + number - 1;
		}
		if (_wcsnicmp(name.c_str(), L"Num", 3) == 0 && name.size() == 4 && name[3] >= L'0' && name[3] <= L'9')
		{
			return VK_NUMPAD0 + (name[3] - L'0');
		}
		if (_wcsnicmp(name.c_str(), L"0x", 2) == 0 && swscanf_s(name.c_str() + 2, L"%x%c", &number, &extra, 1) == 1 &&
			number > 0 && number < 0xFF)
		{
			return number;
		}

		for (const auto& key : kKeyNames)
		{
			if (_wcsicmp(name.c_str(), key.name) == 0)
			{
				return key.vk;
			}
		}
		return 0;
	}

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
		out.enableHelperX64 = GetPrivateProfileIntW(L"General", L"EnableHelperX64", 1, iniPath.c_str()) != 0;
		out.enableHelperX86 = GetPrivateProfileIntW(L"General", L"EnableHelperX86", 1, iniPath.c_str()) != 0;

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

		for (int i = 0; i < HK_COUNT; ++i)
		{
			wchar_t hotkey[64] = {};
			GetPrivateProfileStringW(L"Shortcuts", kHotkeyKeys[i], L"", hotkey, ARRAYSIZE(hotkey), iniPath.c_str());
			out.hotkeys[i] = ParseHotkey(hotkey);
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
		WriteIniUInt(iniPath, L"General", L"EnableHelperX64", in.enableHelperX64 ? 1 : 0);
		WriteIniUInt(iniPath, L"General", L"EnableHelperX86", in.enableHelperX86 ? 1 : 0);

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

		for (int i = 0; i < HK_COUNT; ++i)
		{
			WritePrivateProfileStringW(L"Shortcuts", kHotkeyKeys[i], FormatHotkey(in.hotkeys[i]).c_str(), iniPath.c_str());
		}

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

	std::wstring FormatHotkey(const HotkeyBinding& hotkey)
	{
		if (!hotkey.IsBound())
		{
			return std::wstring();
		}

		std::wstring text;
		for (const auto& modifier : kModifierNames)
		{
			if (hotkey.modifiers & modifier.modifier)
			{
				text += modifier.name;
				text += L'+';
			}
		}
		return text + FormatKey(hotkey.vk);
	}

	HotkeyBinding ParseHotkey(const std::wstring& text)
	{
		// The modifiers, then the key, separated by '+'
		HotkeyBinding hotkey;
		size_t start = 0;
		while (start < text.size())
		{
			size_t plus = text.find(L'+', start);
			const bool bLast = (plus == std::wstring::npos);
			if (bLast)
			{
				plus = text.size();
			}

			const std::wstring name = Trim(text.substr(start, plus - start));
			if (bLast)
			{
				hotkey.vk = ParseKey(name);
				break;
			}

			bool bFound = false;
			for (const auto& modifier : kModifierNames)
			{
				if (_wcsicmp(name.c_str(), modifier.name) == 0)
				{
					hotkey.modifiers |= modifier.modifier;
					bFound = true;
				}
			}

			// Unknown modifier: no shortcut
			if (!bFound)
			{
				return HotkeyBinding();
			}
			start = plus + 1;
		}

		if (!hotkey.IsBound())
		{
			return HotkeyBinding();
		}
		return hotkey;
	}
}
