#pragma once

#include <cstdint>
#include <cstring>
#include <cwchar>
#include <sddl.h>
#include "Defines.h"

constexpr uint32_t MT_SHARED_CONFIG_MAGIC = 0x4D544332u; // 'MTC2'
constexpr uint32_t MT_SHARED_CONFIG_STRUCT_VERSION = 3u;

// Processes excluded from the hooks (issue #23)
constexpr uint32_t MT_MAX_EXCLUSIONS = 64u;
constexpr uint32_t MT_MAX_PROC_NAME = 64u;

// Items of the system menu, in their default order
enum MenuItemId : uint8_t
{
	MT_ITEM_ID_PRIORITY = 0,
	MT_ITEM_ID_TRANSPARENCY = 1,
	MT_ITEM_ID_ALWAYS_ON_TOP = 2,
	MT_ITEM_ID_MINIMIZE_TO_TRAY = 3,
	MT_ITEM_ID_ROLL_UP = 4,
	MT_ITEM_ID_COUNT = 5
};

// Items shown in the system menu, one bit per MenuItemId
enum MenuItemFlags : uint32_t
{
	MT_ITEM_NONE = 0u,
	MT_ITEM_PRIORITY = 1u << MT_ITEM_ID_PRIORITY,
	MT_ITEM_TRANSPARENCY = 1u << MT_ITEM_ID_TRANSPARENCY,
	MT_ITEM_ALWAYS_ON_TOP = 1u << MT_ITEM_ID_ALWAYS_ON_TOP,
	MT_ITEM_MINIMIZE_TO_TRAY = 1u << MT_ITEM_ID_MINIMIZE_TO_TRAY,
	MT_ITEM_ROLL_UP = 1u << MT_ITEM_ID_ROLL_UP,
	MT_ITEM_ALL = MT_ITEM_PRIORITY | MT_ITEM_TRANSPARENCY | MT_ITEM_ALWAYS_ON_TOP | MT_ITEM_MINIMIZE_TO_TRAY | MT_ITEM_ROLL_UP
};

inline uint32_t MenuItemIdToFlag(uint32_t id)
{
	return (id < MT_ITEM_ID_COUNT) ? (1u << id) : 0u;
}

// Order of the items in the system menu: the valid IDs of the source, without repeating them, then the
// ones missing, in their default order
inline void NormalizeMenuOrder(const uint8_t* source, uint32_t count, uint8_t (&order)[MT_ITEM_ID_COUNT])
{
	bool seen[MT_ITEM_ID_COUNT] = {};
	uint32_t n = 0;
	for (uint32_t i = 0; i < count && n < MT_ITEM_ID_COUNT; i++)
	{
		if (source[i] < MT_ITEM_ID_COUNT && !seen[source[i]])
		{
			seen[source[i]] = true;
			order[n++] = source[i];
		}
	}
	for (uint8_t id = 0; id < MT_ITEM_ID_COUNT; id++)
	{
		if (!seen[id])
		{
			order[n++] = id;
		}
	}
}

// Action of the middle click on the title bar
enum MiddleClickAction : uint32_t
{
	MT_MIDDLE_DISABLED = 0u,
	MT_MIDDLE_ROLL_UP = 1u,
	MT_MIDDLE_MINIMIZE_TO_TRAY = 2u,
	MT_MIDDLE_ALWAYS_ON_TOP = 3u
};

// Fixed-layout POD struct shared across x64, x86, and ARM64 processes
#pragma pack(push, 8)
struct SharedConfig
{
	uint32_t magic;
	uint32_t structVersion;
	volatile LONG revision;
	uint32_t menuItemsMask;
	uint8_t menuOrder[MT_ITEM_ID_COUNT];
	uint32_t middleClickAction;
	uint32_t exclusionCount;
	wchar_t exclusions[MT_MAX_EXCLUSIONS][MT_MAX_PROC_NAME];
};
#pragma pack(pop)

class SharedConfigWriter
{
public:
	SharedConfigWriter() = default;
	~SharedConfigWriter()
	{
		Close();
	}

	SharedConfigWriter(const SharedConfigWriter&) = delete;
	SharedConfigWriter& operator=(const SharedConfigWriter&) = delete;

	bool Create()
	{
		Close();

		// The hooked processes must be able to read it, even when the primary process is elevated:
		// full access to SYSTEM and administrators, read access to everyone and to app containers,
		// and a low integrity label, so processes of any integrity level can open it
		SECURITY_ATTRIBUTES sa = { sizeof(SECURITY_ATTRIBUTES), nullptr, FALSE };
		PSECURITY_DESCRIPTOR pSD = nullptr;
		if (ConvertStringSecurityDescriptorToSecurityDescriptorW(
				L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GR;;;WD)(A;;GR;;;AC)S:(ML;;NW;;;LW)",
				SDDL_REVISION_1, &pSD, nullptr))
		{
			sa.lpSecurityDescriptor = pSD;
		}

		m_hMap = CreateFileMappingW(
			INVALID_HANDLE_VALUE,
			pSD ? &sa : nullptr,
			PAGE_READWRITE,
			0,
			static_cast<DWORD>(sizeof(SharedConfig)),
			MT_SHARED_CONFIG_NAME);

		if (pSD)
		{
			LocalFree(pSD);
		}

		if (!m_hMap)
		{
			return false;
		}

		m_pView = static_cast<SharedConfig*>(
			MapViewOfFile(m_hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedConfig)));

		if (!m_pView)
		{
			CloseHandle(m_hMap);
			m_hMap = nullptr;
			return false;
		}

		ZeroMemory(m_pView, sizeof(SharedConfig));
		m_pView->magic = MT_SHARED_CONFIG_MAGIC;
		m_pView->structVersion = MT_SHARED_CONFIG_STRUCT_VERSION;
		m_pView->menuItemsMask = MT_ITEM_ALL;
		NormalizeMenuOrder(nullptr, 0, m_pView->menuOrder);
		m_pView->middleClickAction = MT_MIDDLE_ROLL_UP;
		InterlockedIncrement(&m_pView->revision);
		return true;
	}

	void Update(const SharedConfig& cfg)
	{
		if (!m_pView)
		{
			return;
		}

		const LONG nextRev = m_pView->revision + 1;
		m_pView->magic = MT_SHARED_CONFIG_MAGIC;
		m_pView->structVersion = MT_SHARED_CONFIG_STRUCT_VERSION;
		m_pView->menuItemsMask = cfg.menuItemsMask;
		NormalizeMenuOrder(cfg.menuOrder, MT_ITEM_ID_COUNT, m_pView->menuOrder);
		m_pView->middleClickAction = cfg.middleClickAction;

		const uint32_t count = (cfg.exclusionCount < MT_MAX_EXCLUSIONS) ? cfg.exclusionCount : MT_MAX_EXCLUSIONS;
		m_pView->exclusionCount = count;
		for (uint32_t i = 0; i < count; ++i)
		{
			wcsncpy_s(m_pView->exclusions[i], MT_MAX_PROC_NAME, cfg.exclusions[i], _TRUNCATE);
		}
		for (uint32_t i = count; i < MT_MAX_EXCLUSIONS; ++i)
		{
			m_pView->exclusions[i][0] = L'\0';
		}

		InterlockedExchange(&m_pView->revision, nextRev);
	}

	void Close()
	{
		if (m_pView)
		{
			UnmapViewOfFile(m_pView);
			m_pView = nullptr;
		}
		if (m_hMap)
		{
			CloseHandle(m_hMap);
			m_hMap = nullptr;
		}
	}

private:
	HANDLE m_hMap = nullptr;
	SharedConfig* m_pView = nullptr;
};

class SharedConfigReader
{
public:
	SharedConfigReader() = default;
	~SharedConfigReader()
	{
		Close();
	}

	SharedConfigReader(const SharedConfigReader&) = delete;
	SharedConfigReader& operator=(const SharedConfigReader&) = delete;

	bool EnsureOpen()
	{
		if (m_pView)
		{
			return true;
		}

		m_hMap = OpenFileMappingW(FILE_MAP_READ, FALSE, MT_SHARED_CONFIG_NAME);
		if (!m_hMap)
		{
			return false;
		}

		m_pView = static_cast<const SharedConfig*>(
			MapViewOfFile(m_hMap, FILE_MAP_READ, 0, 0, sizeof(SharedConfig)));
		if (!m_pView)
		{
			CloseHandle(m_hMap);
			m_hMap = nullptr;
			return false;
		}

		return true;
	}

	bool Read(SharedConfig& out)
	{
		if (!EnsureOpen())
		{
			return false;
		}

		if (m_pView->magic != MT_SHARED_CONFIG_MAGIC ||
			m_pView->structVersion != MT_SHARED_CONFIG_STRUCT_VERSION)
		{
			return false;
		}

		// Simple lock-free snapshot
		std::memcpy(&out, (const void*)m_pView, sizeof(SharedConfig));
		if (out.exclusionCount > MT_MAX_EXCLUSIONS)
		{
			out.exclusionCount = MT_MAX_EXCLUSIONS;
		}
		return true;
	}

	static bool IsProcessExcluded(const SharedConfig& cfg, const wchar_t* procName)
	{
		if (!procName || procName[0] == L'\0')
		{
			return false;
		}

		const uint32_t count = (cfg.exclusionCount < MT_MAX_EXCLUSIONS) ? cfg.exclusionCount : MT_MAX_EXCLUSIONS;
		for (uint32_t i = 0; i < count; ++i)
		{
			if (cfg.exclusions[i][0] != L'\0' && _wcsicmp(cfg.exclusions[i], procName) == 0)
			{
				return true;
			}
		}
		return false;
	}

	void Close()
	{
		if (m_pView)
		{
			UnmapViewOfFile((LPCVOID)m_pView);
			m_pView = nullptr;
		}
		if (m_hMap)
		{
			CloseHandle(m_hMap);
			m_hMap = nullptr;
		}
	}

private:
	HANDLE m_hMap = nullptr;
	const SharedConfig* m_pView = nullptr;
};
