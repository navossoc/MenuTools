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

BOOL MenuTools::Install(HWND hWnd)
{
	// Visible window
	if (!IsWindowVisible(hWnd))
	{
		return FALSE;
	}

	HMENU hMenuSystem = GetSystemMenu(hWnd, FALSE);

	if (!IsMenuItem(hMenuSystem, MT_MENU_PRIORITY))
	{
		HMENU hMenuPriority = CreateMenu();
		AppendMenu(hMenuPriority, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_PRIORITY_REALTIME, _T("&Realtime"));
		AppendMenu(hMenuPriority, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_PRIORITY_HIGH, _T("&High"));
		AppendMenu(hMenuPriority, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_PRIORITY_ABOVE_NORMAL, _T("&Above normal"));
		AppendMenu(hMenuPriority, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_PRIORITY_NORMAL, _T("&Normal"));
		AppendMenu(hMenuPriority, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_PRIORITY_BELOW_NORMAL, _T("&Below normal"));
		AppendMenu(hMenuPriority, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_PRIORITY_LOW, _T("&Low"));
		InsertSubMenu(hMenuSystem, hMenuPriority, SC_CLOSE, MF_BYCOMMAND | MF_POPUP, MT_MENU_PRIORITY, _T("&Priority"));
	}

	if (!IsMenuItem(hMenuSystem, MT_MENU_TRANSPARENCY))
	{
		HMENU hMenuTransparency = CreateMenu();
		AppendMenu(hMenuTransparency, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_TRANSPARENCY_0, _T("&0% (Opaque)"));
		AppendMenu(hMenuTransparency, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_TRANSPARENCY_10, _T("&10%"));
		AppendMenu(hMenuTransparency, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_TRANSPARENCY_20, _T("&20%"));
		AppendMenu(hMenuTransparency, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_TRANSPARENCY_30, _T("&30%"));
		AppendMenu(hMenuTransparency, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_TRANSPARENCY_40, _T("&40%"));
		AppendMenu(hMenuTransparency, MF_BYCOMMAND | MF_ENABLED | MF_STRING, MT_MENU_TRANSPARENCY_50, _T("&50%"));
		InsertSubMenu(hMenuSystem, hMenuTransparency, SC_CLOSE, MF_BYCOMMAND | MF_POPUP, MT_MENU_TRANSPARENCY, _T("&Transparency"));
	}

	if (!IsMenuItem(hMenuSystem, MT_MENU_ALWAYS_ON_TOP))
	{
		InsertMenu(hMenuSystem, SC_CLOSE, MF_BYCOMMAND | MF_STRING, MT_MENU_ALWAYS_ON_TOP, _T("&Always on Top"));
	}

	if (!IsMenuItem(hMenuSystem, MT_MENU_MINIMIZE_TO_TRAY))
	{
		InsertMenu(hMenuSystem, SC_CLOSE, MF_BYCOMMAND | MF_STRING, MT_MENU_MINIMIZE_TO_TRAY, _T("Minimi&ze to Tray"));
	}

	if (!IsMenuItem(hMenuSystem, MT_MENU_ROLL_UP))
	{
		InsertMenu(hMenuSystem, SC_CLOSE, MF_BYCOMMAND | MF_STRING, MT_MENU_ROLL_UP, _T("Roll-&up"));
	}

	if (!IsMenuItem(hMenuSystem, MT_MENU_SEPARATOR))
	{
		InsertMenu(hMenuSystem, SC_CLOSE, MF_BYCOMMAND | MF_SEPARATOR, MT_MENU_SEPARATOR, NULL);
	}

	return TRUE;
}

BOOL MenuTools::Uninstall(HWND hWnd)
{
	BOOL bSuccess = TRUE;

	HMENU hMenuSystem = GetSystemMenu(hWnd, FALSE);

	// Delete Menu Tools
	if (!DeleteMenu(hMenuSystem, MT_MENU_PRIORITY, MF_BYCOMMAND))
	{
		bSuccess = FALSE;
	}
	if (!DeleteMenu(hMenuSystem, MT_MENU_TRANSPARENCY, MF_BYCOMMAND))
	{
		bSuccess = FALSE;
	}
	if (!DeleteMenu(hMenuSystem, MT_MENU_ALWAYS_ON_TOP, MF_BYCOMMAND))
	{
		bSuccess = FALSE;
	}
	if (!DeleteMenu(hMenuSystem, MT_MENU_MINIMIZE_TO_TRAY, MF_BYCOMMAND))
	{
		bSuccess = FALSE;
	}
	if (!DeleteMenu(hMenuSystem, MT_MENU_ROLL_UP, MF_BYCOMMAND))
	{
		bSuccess = FALSE;
	}
	if (!DeleteMenu(hMenuSystem, MT_MENU_SEPARATOR, MF_BYCOMMAND))
	{
		bSuccess = FALSE;
	}

	return bSuccess;
}

VOID MenuTools::Status(HWND hWnd)
{
	HMENU hMenuSystem = GetSystemMenu(hWnd, FALSE);

	// Priority
	HANDLE hProcess = GetCurrentProcess();

	DWORD dwPriority = GetPriorityClass(hProcess);
	switch (dwPriority)
	{
	case REALTIME_PRIORITY_CLASS:
	{
		CheckMenuRadioItem(hMenuSystem, MT_MENU_PRIORITY_REALTIME, MT_MENU_PRIORITY_LOW, MT_MENU_PRIORITY_REALTIME, MF_BYCOMMAND);
		break;
	}
	case HIGH_PRIORITY_CLASS:
	{
		CheckMenuRadioItem(hMenuSystem, MT_MENU_PRIORITY_REALTIME, MT_MENU_PRIORITY_LOW, MT_MENU_PRIORITY_HIGH, MF_BYCOMMAND);
		break;
	}
	case ABOVE_NORMAL_PRIORITY_CLASS:
	{
		CheckMenuRadioItem(hMenuSystem, MT_MENU_PRIORITY_REALTIME, MT_MENU_PRIORITY_LOW, MT_MENU_PRIORITY_ABOVE_NORMAL, MF_BYCOMMAND);
		break;
	}
	case NORMAL_PRIORITY_CLASS:
	default:
	{
		CheckMenuRadioItem(hMenuSystem, MT_MENU_PRIORITY_REALTIME, MT_MENU_PRIORITY_LOW, MT_MENU_PRIORITY_NORMAL, MF_BYCOMMAND);
		break;
	}
	case BELOW_NORMAL_PRIORITY_CLASS:
	{
		CheckMenuRadioItem(hMenuSystem, MT_MENU_PRIORITY_REALTIME, MT_MENU_PRIORITY_LOW, MT_MENU_PRIORITY_BELOW_NORMAL, MF_BYCOMMAND);
		break;
	}
	case IDLE_PRIORITY_CLASS:
	{
		CheckMenuRadioItem(hMenuSystem, MT_MENU_PRIORITY_REALTIME, MT_MENU_PRIORITY_LOW, MT_MENU_PRIORITY_LOW, MF_BYCOMMAND);
		break;
	}
	}

	// Transparency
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
	CheckMenuRadioItem(hMenuSystem, MT_MENU_TRANSPARENCY_0, MT_MENU_TRANSPARENCY_100, uLevel, MF_BYCOMMAND);

	// Always on Top
	if (GetWindowLongPtr(hWnd, GWL_EXSTYLE) & WS_EX_TOPMOST)
	{
		CheckMenuItem(hMenuSystem, MT_MENU_ALWAYS_ON_TOP, MF_BYCOMMAND | MF_CHECKED);
	}
	else
	{
		CheckMenuItem(hMenuSystem, MT_MENU_ALWAYS_ON_TOP, MF_BYCOMMAND | MF_UNCHECKED);
	}

	// Minimize to Tray
	if (IsInTray(hWnd))
	{
		CheckMenuItem(hMenuSystem, MT_MENU_MINIMIZE_TO_TRAY, MF_BYCOMMAND | MF_CHECKED);
	}
	else
	{
		CheckMenuItem(hMenuSystem, MT_MENU_MINIMIZE_TO_TRAY, MF_BYCOMMAND | MF_UNCHECKED);
	}

	// Roll-up
	if (IsRolledUp(hWnd))
	{
		CheckMenuItem(hMenuSystem, MT_MENU_ROLL_UP, MF_BYCOMMAND | MF_CHECKED);
	}
	else
	{
		CheckMenuItem(hMenuSystem, MT_MENU_ROLL_UP, MF_BYCOMMAND | MF_UNCHECKED);
	}

	return;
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
	{
		SRWLockGuard guard(&lockSharedConfig);
		if (sharedConfig.Read(cfg))
		{
			return cfg.middleClickAction;
		}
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

	int wmId = wParam & 0xFFF0;

	// Handle menu messages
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

// Helpers
BOOL InsertSubMenu(HMENU hMenu, HMENU hSubMenu, UINT uPosition, UINT uFlags, UINT uIDNewItem, LPCWSTR lpNewItem)
{
	if (InsertMenu(hMenu, uPosition, uFlags, (UINT_PTR)hSubMenu, lpNewItem))
	{
		MENUITEMINFO mmi;
		ZeroMemory(&mmi, sizeof(MENUITEMINFO));
		mmi.cbSize = sizeof(MENUITEMINFO);
		mmi.fMask = MIIM_ID;
		mmi.wID = uIDNewItem;

		// The ID of a submenu item is its HMENU; USER handles only use the low 32 bits, even on x64
		return SetMenuItemInfo(hMenu, HandleToULong(hSubMenu), FALSE, &mmi);
	}

	return FALSE;
}

BOOL IsMenuItem(HMENU hMenu, UINT item)
{
	MENUITEMINFO mmi;
	ZeroMemory(&mmi, sizeof(MENUITEMINFO));
	mmi.cbSize = sizeof(MENUITEMINFO);
	mmi.fMask = MIIM_ID;

	return GetMenuItemInfo(hMenu, item, FALSE, &mmi);
}