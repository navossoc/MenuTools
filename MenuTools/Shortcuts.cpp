#include "framework.h"
#include "Shortcuts.h"

namespace
{
	// Hotkey IDs: the first one, plus the HotkeyAction
	const int kHotkeyIdBase = 1;

	// Command of the hook run by each HotkeyAction
	const UINT kCommands[HK_COUNT] = {
		MT_MENU_ALWAYS_ON_TOP,
		MT_MENU_MINIMIZE_TO_TRAY,
		MT_MENU_ROLL_UP,
		MT_CMD_TRANSPARENCY_MORE,
		MT_CMD_TRANSPARENCY_LESS,
		MT_MENU_TRANSPARENCY_0
	};

	// The window in the foreground, if a shortcut can act on it: not the desktop, the taskbar or MenuTools
	HWND GetTargetWindow()
	{
		HWND hWnd = GetForegroundWindow();
		if (!hWnd || !IsWindowVisible(hWnd))
		{
			return NULL;
		}

		DWORD dwProcessId = 0;
		GetWindowThreadProcessId(hWnd, &dwProcessId);
		if (dwProcessId == GetCurrentProcessId())
		{
			return NULL;
		}

		WCHAR szClass[64] = {};
		if (GetClassNameW(hWnd, szClass, ARRAYSIZE(szClass)) &&
			(wcscmp(szClass, L"Progman") == 0 || wcscmp(szClass, L"WorkerW") == 0 ||
				wcscmp(szClass, L"Shell_TrayWnd") == 0 || wcscmp(szClass, L"Shell_SecondaryTrayWnd") == 0))
		{
			return NULL;
		}

		return hWnd;
	}
}

int Shortcuts::Register(HWND hWnd, const AppSettings& settings)
{
	Unregister(hWnd);

	int failed = 0;
	for (int i = 0; i < HK_COUNT; i++)
	{
		const HotkeyBinding& hotkey = settings.hotkeys[i];
		if (hotkey.IsBound() && !RegisterHotKey(hWnd, kHotkeyIdBase + i, hotkey.modifiers | MOD_NOREPEAT, hotkey.vk))
		{
			LOGMESSAGE("Failed to register a keyboard shortcut");
			failed++;
		}
	}
	return failed;
}

void Shortcuts::Unregister(HWND hWnd)
{
	for (int i = 0; i < HK_COUNT; i++)
	{
		UnregisterHotKey(hWnd, kHotkeyIdBase + i);
	}
}

BOOL Shortcuts::OnHotkey(WPARAM id)
{
	if (id < (WPARAM)kHotkeyIdBase || id >= (WPARAM)(kHotkeyIdBase + HK_COUNT))
	{
		return FALSE;
	}

	// The hook in the process of the window runs the command, the same as its menu item, so the state of the
	// window (rolled up, in the tray) is shared with the menu, whatever the architecture of the process
	HWND hTarget = GetTargetWindow();
	if (hTarget)
	{
		PostMessage(hTarget, MT_HOOK_MSG_COMMAND, kCommands[id - kHotkeyIdBase], 0);
	}
	return TRUE;
}
