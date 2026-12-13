#include "pch.h"
#include "MenuTools.h"

#include "MenuCommon/SharedConfig.h"
#include "MenuCommon/TrayIcon.h"

#include <map>
#include <memory>

// Original height of each rolled-up window of this process; the hook runs in the thread
// of each window, so the map is shared by the GUI threads of the process
static std::map<HWND, LONG> mRolledUp;
static SRWLOCK lockRolledUp = SRWLOCK_INIT;

// Exclusive lock for the scope
class SRWLockGuard
{
public:
	explicit SRWLockGuard(PSRWLOCK pLock) : pLock(pLock)
	{
		AcquireSRWLockExclusive(pLock);
	}
	~SRWLockGuard()
	{
		ReleaseSRWLockExclusive(pLock);
	}

	SRWLockGuard(const SRWLockGuard&) = delete;
	SRWLockGuard& operator=(const SRWLockGuard&) = delete;

private:
	PSRWLOCK pLock;
};

// Windows of this process minimized to the tray, also shared by the GUI threads of the process;
// the lock only guards the map: the icons are shown and removed outside it, since Shell_NotifyIcon
// and ShowWindow may send messages that go through the hook again
static std::map<HWND, std::unique_ptr<TrayIcon>> mTrays;
static SRWLOCK lockTrays = SRWLOCK_INIT;

static BOOL IsInTray(HWND hWnd)
{
	SRWLockGuard guard(&lockTrays);
	return mTrays.find(hWnd) != mTrays.end();
}

// Settings published by the primary process, read by the GUI threads of the process
static SharedConfigReader sharedConfig;
static SRWLOCK lockSharedConfig = SRWLOCK_INIT;

// Takes the icon of the window out of the map; it is removed from the tray when destroyed
static std::unique_ptr<TrayIcon> TakeFromTray(HWND hWnd)
{
	std::unique_ptr<TrayIcon> icon;
	SRWLockGuard guard(&lockTrays);
	std::map<HWND, std::unique_ptr<TrayIcon>>::iterator it = mTrays.find(hWnd);
	if (it != mTrays.end())
	{
		icon = std::move(it->second);
		mTrays.erase(it);
	}
	return icon;
}

// The menu items of MenuTools are tagged with this value (plus their role) in dwItemData, so they are
// found by the tag and not by the command ID, which the window may also use (issues #7, #8)
#define MT_MENU_ITEM_DATA 0x4D540000 // 'MT'

enum MenuItemRole
{
	ROLE_PRIORITY = 1,
	ROLE_TRANSPARENCY,
	ROLE_ALWAYS_ON_TOP,
	ROLE_MINIMIZE_TO_TRAY,
	ROLE_ROLL_UP,
	ROLE_SEPARATOR
};

// Role of each item of the settings, in the order of MenuItemId
static const UINT kItemRoles[MT_ITEM_ID_COUNT] = {
	ROLE_PRIORITY,
	ROLE_TRANSPARENCY,
	ROLE_ALWAYS_ON_TOP,
	ROLE_MINIMIZE_TO_TRAY,
	ROLE_ROLL_UP
};

// Every command ID used in the menu, before the offset of the window is added
static const UINT kCommandIds[] = {
	MT_MENU_PRIORITY,
	MT_MENU_PRIORITY_REALTIME,
	MT_MENU_PRIORITY_HIGH,
	MT_MENU_PRIORITY_ABOVE_NORMAL,
	MT_MENU_PRIORITY_NORMAL,
	MT_MENU_PRIORITY_BELOW_NORMAL,
	MT_MENU_PRIORITY_LOW,
	MT_MENU_TRANSPARENCY,
	MT_MENU_TRANSPARENCY_0,
	MT_MENU_TRANSPARENCY_10,
	MT_MENU_TRANSPARENCY_20,
	MT_MENU_TRANSPARENCY_30,
	MT_MENU_TRANSPARENCY_40,
	MT_MENU_TRANSPARENCY_50,
	MT_MENU_ALWAYS_ON_TOP,
	MT_MENU_MINIMIZE_TO_TRAY,
	MT_MENU_ROLL_UP,
	MT_MENU_SEPARATOR
};

// Offset added to the command IDs of each window, so they don't collide with the IDs already in its
// system menu; also shared by the GUI threads of the process
static std::map<HWND, UINT> mCommandOffsets;
static SRWLOCK lockCommandOffsets = SRWLOCK_INIT;

static BOOL GetCommandOffset(HWND hWnd, UINT* pOffset)
{
	SRWLockGuard guard(&lockCommandOffsets);
	std::map<HWND, UINT>::const_iterator it = mCommandOffsets.find(hWnd);
	if (it == mCommandOffsets.end())
	{
		return FALSE;
	}
	*pOffset = it->second;
	return TRUE;
}

static VOID SetCommandOffset(HWND hWnd, UINT offset)
{
	SRWLockGuard guard(&lockCommandOffsets);
	mCommandOffsets[hWnd] = offset;
}

static VOID ForgetCommandOffset(HWND hWnd)
{
	SRWLockGuard guard(&lockCommandOffsets);
	mCommandOffsets.erase(hWnd);
}

// Finds the position of the MenuTools item with the role
static BOOL FindOwnedItem(HMENU hMenu, UINT role, UINT* pPos)
{
	const int count = GetMenuItemCount(hMenu);
	for (int pos = 0; pos < count; pos++)
	{
		MENUITEMINFO mii = { sizeof(MENUITEMINFO) };
		mii.fMask = MIIM_DATA;
		if (GetMenuItemInfo(hMenu, pos, TRUE, &mii) && mii.dwItemData == MT_MENU_ITEM_DATA + role)
		{
			if (pPos)
			{
				*pPos = pos;
			}
			return TRUE;
		}
	}
	return FALSE;
}

static BOOL HasOwnedItems(HMENU hMenu)
{
	for (UINT role = ROLE_PRIORITY; role <= ROLE_SEPARATOR; role++)
	{
		if (FindOwnedItem(hMenu, role, NULL))
		{
			return TRUE;
		}
	}
	return FALSE;
}

// Checks if the command ID is used by an item of the menu or of its submenus
static BOOL IsCommandIdUsed(HMENU hMenu, UINT id)
{
	const int count = GetMenuItemCount(hMenu);
	for (int pos = 0; pos < count; pos++)
	{
		MENUITEMINFO mii = { sizeof(MENUITEMINFO) };
		mii.fMask = MIIM_ID | MIIM_SUBMENU;
		if (GetMenuItemInfo(hMenu, pos, TRUE, &mii) &&
			(mii.wID == id || (mii.hSubMenu && IsCommandIdUsed(mii.hSubMenu, id))))
		{
			return TRUE;
		}
	}
	return FALSE;
}

// Finds an offset where none of the command IDs is used in the menu
static BOOL FindFreeCommandOffset(HMENU hMenu, UINT* pOffset)
{
	UINT maxId = 0;
	for (UINT id : kCommandIds)
	{
		maxId = max(maxId, id);
	}

	// The low 4 bits of WM_SYSCOMMAND are used by the system, so the offset goes in steps of 0x10,
	// and the IDs must stay below the system commands (SC_SIZE is the lowest one)
	for (UINT offset = 0; maxId + offset < SC_SIZE; offset += 0x10)
	{
		BOOL bFree = TRUE;
		for (UINT id : kCommandIds)
		{
			if (IsCommandIdUsed(hMenu, id + offset))
			{
				bFree = FALSE;
				break;
			}
		}

		if (bFree)
		{
			*pOffset = offset;
			return TRUE;
		}
	}
	return FALSE;
}

// Inserts a MenuTools item before Close, or at the end if the menu has no Close item
static BOOL InsertOwnedItem(HMENU hMenu, UINT role, UINT id, LPCTSTR text, HMENU hSubMenu)
{
	UINT pos = GetMenuItemCount(hMenu);
	const int count = GetMenuItemCount(hMenu);
	for (int i = 0; i < count; i++)
	{
		if (GetMenuItemID(hMenu, i) == SC_CLOSE)
		{
			pos = i;
			break;
		}
	}

	MENUITEMINFO mii = { sizeof(MENUITEMINFO) };
	mii.fMask = MIIM_DATA | MIIM_ID | MIIM_FTYPE;
	mii.dwItemData = MT_MENU_ITEM_DATA + role;
	mii.wID = id;
	mii.fType = (role == ROLE_SEPARATOR) ? MFT_SEPARATOR : MFT_STRING;
	if (text)
	{
		mii.fMask |= MIIM_STRING;
		mii.dwTypeData = const_cast<LPTSTR>(text);
	}
	if (hSubMenu)
	{
		mii.fMask |= MIIM_SUBMENU;
		mii.hSubMenu = hSubMenu;
	}

	return InsertMenuItem(hMenu, pos, TRUE, &mii);
}

// Deletes the MenuTools item with the role (and its submenu)
static BOOL DeleteOwnedItem(HMENU hMenu, UINT role)
{
	UINT pos = 0;
	if (!FindOwnedItem(hMenu, role, &pos))
	{
		return FALSE;
	}
	return DeleteMenu(hMenu, pos, MF_BYPOSITION);
}

// Deletes all the MenuTools items
static BOOL DeleteOwnedItems(HMENU hMenu)
{
	BOOL bRemoved = FALSE;
	for (UINT role = ROLE_PRIORITY; role <= ROLE_SEPARATOR; role++)
	{
		if (DeleteOwnedItem(hMenu, role))
		{
			bRemoved = TRUE;
		}
	}
	return bRemoved;
}

// Gets the roles of the MenuTools items, in their order in the menu; returns how many there are
static UINT GetOwnedRoles(HMENU hMenu, UINT* pRoles, UINT maxRoles)
{
	UINT found = 0;
	const int count = GetMenuItemCount(hMenu);
	for (int pos = 0; pos < count; pos++)
	{
		MENUITEMINFO mii = { sizeof(MENUITEMINFO) };
		mii.fMask = MIIM_DATA;
		if (GetMenuItemInfo(hMenu, pos, TRUE, &mii) &&
			mii.dwItemData >= MT_MENU_ITEM_DATA + ROLE_PRIORITY && mii.dwItemData <= MT_MENU_ITEM_DATA + ROLE_SEPARATOR)
		{
			if (found < maxRoles)
			{
				pRoles[found] = (UINT)(mii.dwItemData - MT_MENU_ITEM_DATA);
			}
			found++;
		}
	}
	return found;
}

// Inserts the MenuTools item with the role
static VOID InsertItem(HMENU hMenuSystem, UINT role, UINT offset)
{
	switch (role)
	{
	case ROLE_PRIORITY:
	{
		HMENU hMenuPriority = CreatePopupMenu();
		AppendMenu(hMenuPriority, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_PRIORITY_REALTIME + offset, _T("&Realtime"));
		AppendMenu(hMenuPriority, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_PRIORITY_HIGH + offset, _T("&High"));
		AppendMenu(hMenuPriority, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_PRIORITY_ABOVE_NORMAL + offset, _T("&Above normal"));
		AppendMenu(hMenuPriority, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_PRIORITY_NORMAL + offset, _T("&Normal"));
		AppendMenu(hMenuPriority, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_PRIORITY_BELOW_NORMAL + offset, _T("&Below normal"));
		AppendMenu(hMenuPriority, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_PRIORITY_LOW + offset, _T("&Low"));
		if (!InsertOwnedItem(hMenuSystem, ROLE_PRIORITY, MT_MENU_PRIORITY + offset, _T("&Priority"), hMenuPriority))
		{
			DestroyMenu(hMenuPriority);
		}
		break;
	}
	case ROLE_TRANSPARENCY:
	{
		HMENU hMenuTransparency = CreatePopupMenu();
		AppendMenu(hMenuTransparency, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_TRANSPARENCY_0 + offset, _T("&0% (Opaque)"));
		AppendMenu(hMenuTransparency, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_TRANSPARENCY_10 + offset, _T("&10%"));
		AppendMenu(hMenuTransparency, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_TRANSPARENCY_20 + offset, _T("&20%"));
		AppendMenu(hMenuTransparency, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_TRANSPARENCY_30 + offset, _T("&30%"));
		AppendMenu(hMenuTransparency, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_TRANSPARENCY_40 + offset, _T("&40%"));
		AppendMenu(hMenuTransparency, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_TRANSPARENCY_50 + offset, _T("&50%"));
		if (!InsertOwnedItem(hMenuSystem, ROLE_TRANSPARENCY, MT_MENU_TRANSPARENCY + offset, _T("&Transparency"), hMenuTransparency))
		{
			DestroyMenu(hMenuTransparency);
		}
		break;
	}
	case ROLE_ALWAYS_ON_TOP:
		InsertOwnedItem(hMenuSystem, ROLE_ALWAYS_ON_TOP, MT_MENU_ALWAYS_ON_TOP + offset, _T("&Always on Top"), NULL);
		break;
	case ROLE_MINIMIZE_TO_TRAY:
		InsertOwnedItem(hMenuSystem, ROLE_MINIMIZE_TO_TRAY, MT_MENU_MINIMIZE_TO_TRAY + offset, _T("Minimi&ze to Tray"), NULL);
		break;
	case ROLE_ROLL_UP:
		InsertOwnedItem(hMenuSystem, ROLE_ROLL_UP, MT_MENU_ROLL_UP + offset, _T("Roll-&up"), NULL);
		break;
	case ROLE_SEPARATOR:
		InsertOwnedItem(hMenuSystem, ROLE_SEPARATOR, MT_MENU_SEPARATOR + offset, NULL, NULL);
		break;
	}
}

// Reads the settings published by the primary process
static BOOL ReadSharedConfig(SharedConfig& cfg)
{
	SRWLockGuard guard(&lockSharedConfig);
	return sharedConfig.Read(cfg);
}

BOOL MenuTools::Install(HWND hWnd)
{
	// Visible window
	if (!IsWindowVisible(hWnd))
	{
		return FALSE;
	}

	HMENU hMenuSystem = GetSystemMenu(hWnd, FALSE);
	if (!hMenuSystem)
	{
		return FALSE;
	}

	// Items chosen in the settings, in their order (all of them, in the default order, while MenuTools is not
	// running), then the separator
	SharedConfig cfg;
	uint32_t mask = MT_ITEM_ALL;
	uint8_t order[MT_ITEM_ID_COUNT];
	if (ReadSharedConfig(cfg))
	{
		mask = cfg.menuItemsMask;
		NormalizeMenuOrder(cfg.menuOrder, MT_ITEM_ID_COUNT, order);
	}
	else
	{
		NormalizeMenuOrder(nullptr, 0, order);
	}

	UINT roles[MT_ITEM_ID_COUNT + 1];
	UINT roleCount = 0;
	for (uint8_t id : order)
	{
		if (mask & MenuItemIdToFlag(id))
		{
			roles[roleCount++] = kItemRoles[id];
		}
	}

	// No item: remove the ones installed before
	if (roleCount == 0)
	{
		Uninstall(hWnd);
		return FALSE;
	}
	roles[roleCount++] = ROLE_SEPARATOR;

	// Keep the offset of the window while its items are in the menu, otherwise choose a free one
	UINT offset = 0;
	const BOOL bInstalled = HasOwnedItems(hMenuSystem);
	if (!bInstalled || !GetCommandOffset(hWnd, &offset))
	{
		// Items left without a known offset (by a previous instance of the DLL) are created again
		if (bInstalled)
		{
			Uninstall(hWnd);
		}

		if (!FindFreeCommandOffset(hMenuSystem, &offset))
		{
			return FALSE;
		}
		SetCommandOffset(hWnd, offset);
	}

	// Items missing, not chosen anymore or out of order: insert them again, in the order of the settings
	UINT current[ROLE_SEPARATOR];
	const UINT currentCount = GetOwnedRoles(hMenuSystem, current, ARRAYSIZE(current));
	if (currentCount != roleCount || memcmp(current, roles, roleCount * sizeof(UINT)) != 0)
	{
		DeleteOwnedItems(hMenuSystem);
		for (UINT i = 0; i < roleCount; i++)
		{
			InsertItem(hMenuSystem, roles[i], offset);
		}
	}

	return TRUE;
}

BOOL MenuTools::Uninstall(HWND hWnd)
{
	ForgetCommandOffset(hWnd);

	HMENU hMenuSystem = GetSystemMenu(hWnd, FALSE);
	if (!hMenuSystem)
	{
		return FALSE;
	}

	// Delete only the items tagged as MenuTools items
	return DeleteOwnedItems(hMenuSystem);
}

// Gets the transparency level of the window, as the command of its menu item
static UINT GetTransparencyLevel(HWND hWnd)
{
	UINT uLevel = MT_MENU_TRANSPARENCY_0;
	COLORREF crKey;
	BYTE bAlpha;
	DWORD dwFlags;
	if (GetLayeredWindowAttributes(hWnd, &crKey, &bAlpha, &dwFlags))
	{
		if (crKey == 0 && dwFlags == LWA_ALPHA)
		{
			if (bAlpha > 229)
			{
				uLevel = MT_MENU_TRANSPARENCY_0;
			}
			else if (bAlpha > 204)
			{
				uLevel = MT_MENU_TRANSPARENCY_10;
			}
			else if (bAlpha > 178)
			{
				uLevel = MT_MENU_TRANSPARENCY_20;
			}
			else if (bAlpha > 153)
			{
				uLevel = MT_MENU_TRANSPARENCY_30;
			}
			else if (bAlpha > 127)
			{
				uLevel = MT_MENU_TRANSPARENCY_40;
			}
			else
			{
				uLevel = MT_MENU_TRANSPARENCY_50;
			}
		}
	}
	return uLevel;
}

VOID MenuTools::Status(HWND hWnd)
{
	UINT offset = 0;
	if (!GetCommandOffset(hWnd, &offset))
	{
		return;
	}

	HMENU hMenuSystem = GetSystemMenu(hWnd, FALSE);
	if (!hMenuSystem)
	{
		return;
	}

	// Priority
	UINT uPriority = MT_MENU_PRIORITY_NORMAL;
	switch (GetPriorityClass(GetCurrentProcess()))
	{
	case REALTIME_PRIORITY_CLASS:
		uPriority = MT_MENU_PRIORITY_REALTIME;
		break;
	case HIGH_PRIORITY_CLASS:
		uPriority = MT_MENU_PRIORITY_HIGH;
		break;
	case ABOVE_NORMAL_PRIORITY_CLASS:
		uPriority = MT_MENU_PRIORITY_ABOVE_NORMAL;
		break;
	case BELOW_NORMAL_PRIORITY_CLASS:
		uPriority = MT_MENU_PRIORITY_BELOW_NORMAL;
		break;
	case IDLE_PRIORITY_CLASS:
		uPriority = MT_MENU_PRIORITY_LOW;
		break;
	}
	CheckMenuRadioItem(hMenuSystem, MT_MENU_PRIORITY_REALTIME + offset, MT_MENU_PRIORITY_LOW + offset, uPriority + offset, MF_BYCOMMAND);

	// Transparency
	const UINT uLevel = GetTransparencyLevel(hWnd);
	CheckMenuRadioItem(hMenuSystem, MT_MENU_TRANSPARENCY_0 + offset, MT_MENU_TRANSPARENCY_50 + offset, uLevel + offset, MF_BYCOMMAND);

	// Always on Top
	CheckMenuItem(hMenuSystem, MT_MENU_ALWAYS_ON_TOP + offset,
		MF_BYCOMMAND | ((GetWindowLongPtr(hWnd, GWL_EXSTYLE) & WS_EX_TOPMOST) ? MF_CHECKED : MF_UNCHECKED));

	// Minimize to Tray
	CheckMenuItem(hMenuSystem, MT_MENU_MINIMIZE_TO_TRAY + offset, MF_BYCOMMAND | (IsInTray(hWnd) ? MF_CHECKED : MF_UNCHECKED));

	// Roll-up
	CheckMenuItem(hMenuSystem, MT_MENU_ROLL_UP + offset, MF_BYCOMMAND | (IsRolledUp(hWnd) ? MF_CHECKED : MF_UNCHECKED));
}

BOOL MenuTools::IsRolledUp(HWND hWnd)
{
	SRWLockGuard guard(&lockRolledUp);
	return mRolledUp.find(hWnd) != mRolledUp.end();
}

BOOL MenuTools::ToggleRollUp(HWND hWnd)
{
	RECT rect = { 0 };
	if (!GetWindowRect(hWnd, &rect))
	{
		return FALSE;
	}

	LONG width = rect.right - rect.left;
	LONG height = rect.bottom - rect.top;

	// The minimum tracking height of a window
	LONG minTrack = GetSystemMetrics(SM_CYMINTRACK);

	{
		// The lock is released before resizing: SetWindowPos sends messages that go through the hook again
		SRWLockGuard guard(&lockRolledUp);

		std::map<HWND, LONG>::iterator it = mRolledUp.find(hWnd);
		if (it == mRolledUp.end())
		{
			// Roll-up
			if (height <= minTrack)
			{
				return FALSE;
			}

			// Save the original height of this window
			mRolledUp[hWnd] = height;
			height = minTrack;
		}
		else
		{
			// Unroll, keeping the current width
			height = it->second;
			mRolledUp.erase(it);
		}
	}

	// Resize window
	return SetWindowPos(hWnd, NULL, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOSENDCHANGING);
}

VOID MenuTools::UnrollAll()
{
	// Take the windows out of the map, then resize them outside the lock
	std::map<HWND, LONG> rolledUp;
	{
		SRWLockGuard guard(&lockRolledUp);
		rolledUp.swap(mRolledUp);
	}

	// Windows of other threads are resized asynchronously, so a hung window can't block the exit
	for (std::map<HWND, LONG>::iterator it = rolledUp.begin(); it != rolledUp.end(); it++)
	{
		RECT rect = { 0 };
		if (IsWindow(it->first) && GetWindowRect(it->first, &rect))
		{
			SetWindowPos(it->first, NULL, 0, 0, rect.right - rect.left, it->second, SWP_NOMOVE | SWP_NOZORDER | SWP_NOSENDCHANGING | SWP_ASYNCWINDOWPOS);
		}
	}
}

VOID MenuTools::RestoreAllFromTray()
{
	// Take the windows out of the map, then show them outside the lock
	std::map<HWND, std::unique_ptr<TrayIcon>> trays;
	{
		SRWLockGuard guard(&lockTrays);
		trays.swap(mTrays);
	}

	// Windows of other threads are shown asynchronously, so a hung window can't block the exit
	for (std::map<HWND, std::unique_ptr<TrayIcon>>::iterator it = trays.begin(); it != trays.end(); it++)
	{
		ShowWindowAsync(it->first, SW_SHOW);
	}

	// The icons are removed when the map is destroyed
}

UINT MenuTools::GetMiddleClickAction()
{
	SharedConfig cfg;
	if (ReadSharedConfig(cfg))
	{
		return cfg.middleClickAction;
	}

	// Without the settings (MenuTools is not running), keep the default action
	return MT_MIDDLE_ROLL_UP;
}

VOID MenuTools::OnWindowDestroy(HWND hWnd)
{
	// Forget the window, its handle may be reused by another one
	{
		SRWLockGuard guard(&lockRolledUp);
		mRolledUp.erase(hWnd);
	}

	// Remove its tray icon, if it was minimized to the tray
	TakeFromTray(hWnd);

	ForgetCommandOffset(hWnd);
}

BOOL MenuTools::TrayProc(HWND hWnd, WPARAM wParam, LPARAM lParam)
{
	UNREFERENCED_PARAMETER(wParam);

	// Tray Icon
	switch (lParam)
	{
		// Restore
	case WM_LBUTTONDBLCLK:
	{
		// Hide tray icon
		TakeFromTray(hWnd);

		ShowWindow(hWnd, SW_SHOW);
		SetForegroundWindow(hWnd);

		return TRUE;
	}
	}

	return FALSE;
}

BOOL MenuTools::WndProc(HWND hWnd, WPARAM wParam, LPARAM lParam)
{
	UNREFERENCED_PARAMETER(lParam);

	// Only the commands of the MenuTools items of this window, which have its offset
	UINT offset = 0;
	if (!GetCommandOffset(hWnd, &offset))
	{
		return FALSE;
	}

	const UINT wmId = (UINT)(wParam & 0xFFF0);
	if (wmId < offset)
	{
		return FALSE;
	}

	return Command(hWnd, wmId - offset);
}

BOOL MenuTools::Command(HWND hWnd, UINT wmId)
{
	// Handle menu commands
	switch (wmId)
	{
		// Priority
	case MT_MENU_PRIORITY_REALTIME:
	case MT_MENU_PRIORITY_HIGH:
	case MT_MENU_PRIORITY_ABOVE_NORMAL:
	case MT_MENU_PRIORITY_NORMAL:
	case MT_MENU_PRIORITY_BELOW_NORMAL:
	case MT_MENU_PRIORITY_LOW:
	{
		HANDLE hProcess = GetCurrentProcess();
		switch (wmId)
		{
		case MT_MENU_PRIORITY_REALTIME:
			SetPriorityClass(hProcess, REALTIME_PRIORITY_CLASS);
			break;
		case MT_MENU_PRIORITY_HIGH:
			SetPriorityClass(hProcess, HIGH_PRIORITY_CLASS);
			break;
		case MT_MENU_PRIORITY_ABOVE_NORMAL:
			SetPriorityClass(hProcess, ABOVE_NORMAL_PRIORITY_CLASS);
			break;
		default:
		case MT_MENU_PRIORITY_NORMAL:
			SetPriorityClass(hProcess, NORMAL_PRIORITY_CLASS);
			break;
		case MT_MENU_PRIORITY_BELOW_NORMAL:
			SetPriorityClass(hProcess, BELOW_NORMAL_PRIORITY_CLASS);
			break;
		case MT_MENU_PRIORITY_LOW:
			SetPriorityClass(hProcess, IDLE_PRIORITY_CLASS);
			break;
		}

		return TRUE;
	}
		// Transparency
	case MT_MENU_TRANSPARENCY_0:
	case MT_MENU_TRANSPARENCY_10:
	case MT_MENU_TRANSPARENCY_20:
	case MT_MENU_TRANSPARENCY_30:
	case MT_MENU_TRANSPARENCY_40:
	case MT_MENU_TRANSPARENCY_50:
	{
		BYTE level;
		switch (wmId)
		{
		default:
		case MT_MENU_TRANSPARENCY_0:
			level = 0;
			break;
		case MT_MENU_TRANSPARENCY_10:
			level = 10;
			break;
		case MT_MENU_TRANSPARENCY_20:
			level = 20;
			break;
		case MT_MENU_TRANSPARENCY_30:
			level = 30;
			break;
		case MT_MENU_TRANSPARENCY_40:
			level = 40;
			break;
		case MT_MENU_TRANSPARENCY_50:
			level = 50;
			break;
		}

		if (level)
		{
			// Set WS_EX_LAYERED on this window
			SetWindowLongPtr(hWnd, GWL_EXSTYLE, GetWindowLongPtr(hWnd, GWL_EXSTYLE) | WS_EX_LAYERED);
			// Make this window % alpha
			SetLayeredWindowAttributes(hWnd, NULL, (255 * (100 - level)) / 100, LWA_ALPHA);
		}
		else
		{
			// Remove WS_EX_LAYERED from this window styles
			SetWindowLongPtr(hWnd, GWL_EXSTYLE, GetWindowLongPtr(hWnd, GWL_EXSTYLE) & ~WS_EX_LAYERED);
			// Ask the window and its children to repaint
			RedrawWindow(hWnd, NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
		}

		return TRUE;
	}
		// Transparency, one step from the current level (keyboard shortcuts), between the levels of the menu
	case MT_CMD_TRANSPARENCY_MORE:
	case MT_CMD_TRANSPARENCY_LESS:
	{
		const UINT step = MT_MENU_TRANSPARENCY_10 - MT_MENU_TRANSPARENCY_0;
		UINT uLevel = GetTransparencyLevel(hWnd);
		if (wmId == MT_CMD_TRANSPARENCY_MORE && uLevel < MT_MENU_TRANSPARENCY_50)
		{
			uLevel += step;
		}
		else if (wmId == MT_CMD_TRANSPARENCY_LESS && uLevel > MT_MENU_TRANSPARENCY_0)
		{
			uLevel -= step;
		}
		return Command(hWnd, uLevel);
	}
		// Always On Top
	case MT_MENU_ALWAYS_ON_TOP:
	{
		if (!(GetWindowLongPtr(hWnd, GWL_EXSTYLE) & WS_EX_TOPMOST))
		{
			// Set
			SetWindowPos(hWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
		}
		else
		{
			// Remove
			SetWindowPos(hWnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
		}
		return TRUE;
	}
		// Roll-up
	case MT_MENU_ROLL_UP:
	{
		ToggleRollUp(hWnd);
		return TRUE;
	}
		// Minimize to Tray
	case MT_MENU_MINIMIZE_TO_TRAY:
	{
		// Check if tray is already add (the icon is destroyed with the temporary object)
		if (TakeFromTray(hWnd))
		{
			// Restore window
			ShowWindow(hWnd, SW_SHOW);
			SetForegroundWindow(hWnd);
		}
		else
		{
			// Show tray icon
			std::unique_ptr<TrayIcon> icon(new TrayIcon(hWnd));
			if (icon->Show())
			{
				// Insert; an icon left in the map is destroyed outside the lock
				std::unique_ptr<TrayIcon> old;
				{
					SRWLockGuard guard(&lockTrays);
					old = std::move(mTrays[hWnd]);
					mTrays[hWnd] = std::move(icon);
				}

				// Hide window
				ShowWindow(hWnd, SW_HIDE);
			}
		}

		return TRUE;
	}
	}

	return FALSE;
}
