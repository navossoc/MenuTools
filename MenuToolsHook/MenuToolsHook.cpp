// MenuToolsHook.cpp : Defines the exported functions for the DLL application.
//

#include "pch.h"
#include "MenuTools.h"

#include "MenuCommon/SharedConfig.h"

#define WM_GETSYSMENU 0x313

// Process messages
LRESULT CALLBACK HookProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	switch (message)
	{
	case WM_CONTEXTMENU:
	case WM_INITMENU:
	case WM_INITMENUPOPUP:
	case WM_GETSYSMENU:
	{
		// Install custom menus
		if (MenuTools::Install(hWnd))
		{
			// Update menu
			MenuTools::Status(hWnd);
			return TRUE;
		}
		break;
	}
	// The frame of the UWP apps (ApplicationFrameHost) shows the system menu without the menu notifications
	// above: install the items when the frame is activated (issue #2). Only there, since for the other windows
	// the items would be installed before the window adds its own items, and the IDs could collide again
	case WM_NCACTIVATE:
	{
		WCHAR szClass[32] = {};
		if (wParam && GetClassNameW(hWnd, szClass, ARRAYSIZE(szClass)) && wcscmp(szClass, L"ApplicationFrameWindow") == 0 &&
			MenuTools::Install(hWnd))
		{
			MenuTools::Status(hWnd);
		}
		break;
	}
	case MT_HOOK_MSG_TRAY:
	{
		// Process tray messages
		MenuTools::TrayProc(hWnd, wParam, lParam);
		return TRUE;
		break;
	}
	case WM_COMMAND:
	case WM_SYSCOMMAND:
	{
		// Process menu messages
		MenuTools::WndProc(hWnd, wParam, lParam);
		return TRUE;
		break;
	}
		// Middle click on the title bar
	case WM_NCMBUTTONUP:
	{
		// Title bar
		if (wParam == HTCAPTION)
		{
			// Action chosen in the settings
			switch (MenuTools::GetMiddleClickAction())
			{
			case MT_MIDDLE_ROLL_UP:
				MenuTools::ToggleRollUp(hWnd);
				break;
			case MT_MIDDLE_MINIMIZE_TO_TRAY:
				MenuTools::Command(hWnd, MT_MENU_MINIMIZE_TO_TRAY);
				break;
			case MT_MIDDLE_ALWAYS_ON_TOP:
				MenuTools::Command(hWnd, MT_MENU_ALWAYS_ON_TOP);
				break;
			}
		}
		return TRUE;
	}
	case WM_DESTROY:
	{
		MenuTools::OnWindowDestroy(hWnd);
		break;
	}
	default:
	{
		// Quit message of the MenuTools process of this architecture (wParam): a helper that quits alone
		// leaves the windows of the other architectures as they are
		if (message == MT_HOOK_MSG_QUIT && wParam == MT_MACHINE_CURRENT)
		{
			// Unroll windows
			MenuTools::UnrollAll();

			// Restore the windows minimized to the tray and destroy their icons
			MenuTools::RestoreAllFromTray();

			// Uninstall menus
			MenuTools::Uninstall(hWnd);
			return TRUE;
		}

		// Keyboard shortcut, posted by the primary process to the window in the foreground (issue #10)
		if (message == MT_HOOK_MSG_COMMAND)
		{
			MenuTools::Command(hWnd, (UINT)wParam);
			return TRUE;
		}
	}
	}

	return FALSE;
}

// Sent messages
LRESULT CALLBACK CallWndProc(
	_In_ int nCode,
	_In_ WPARAM wParam,
	_In_ LPARAM lParam)
{
	// Excluded process: pass the messages on
	if (g_bExcluded)
	{
		return CallNextHookEx(NULL, nCode, wParam, lParam);
	}

	switch (nCode)
	{
	case HC_ACTION:
	{
		CWPSTRUCT* sMsg = (CWPSTRUCT*)lParam;
		HookProc(sMsg->hwnd, sMsg->message, sMsg->wParam, sMsg->lParam);
	}
	}

	return CallNextHookEx(NULL, nCode, wParam, lParam);
}

// Post messages
LRESULT CALLBACK GetMsgProc(
	_In_ int code,
	_In_ WPARAM wParam,
	_In_ LPARAM lParam)
{
	// Excluded process: pass the messages on
	if (g_bExcluded)
	{
		return CallNextHookEx(NULL, code, wParam, lParam);
	}

	switch (code)
	{
	case HC_ACTION:
	{
		if (wParam == PM_REMOVE)
		{
			MSG* pMsg = (MSG*)lParam;
			HookProc(pMsg->hwnd, pMsg->message, pMsg->wParam, pMsg->lParam);
		}
	}
	}

	return CallNextHookEx(NULL, code, wParam, lParam);
}