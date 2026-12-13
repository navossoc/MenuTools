#include "framework.h"
#include "Hooks.h"

Hooks::Hooks()
{
	hhkCallWndProc = NULL;
	hhkGetMessage = NULL;
}

Hooks::~Hooks()
{
	Uninstall();
}

BOOL Hooks::Install()
{
	// Load hook DLL from the executable directory
	WCHAR szDllPath[MAX_PATH] = {};
	GetModuleFileNameW(NULL, szDllPath, MAX_PATH);
	WCHAR* pSlash = wcsrchr(szDllPath, L'\\');
	if (pSlash)
	{
		*(pSlash + 1) = L'\0';
	}
	wcscat_s(szDllPath, MT_DLL_CURRENT);

	// Its dependencies only from System32; without the KB2533623 update, Windows 7 rejects the flag,
	// so it is loaded the usual way
	HMODULE hModDLL = LoadLibraryExW(szDllPath, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
	if (!hModDLL && GetLastError() == ERROR_INVALID_PARAMETER)
	{
		hModDLL = LoadLibraryW(szDllPath);
	}
	if (!hModDLL)
	{
		return FALSE;
	}

	// CallWndProc function
	HOOKPROC hkCallWndProc = (HOOKPROC)GetProcAddress(hModDLL, MT_HOOK_PROC_CWP);
	if (!hkCallWndProc)
	{
		return FALSE;
	}

	// GetMsgProc function
	HOOKPROC hkGetMsgProc = (HOOKPROC)GetProcAddress(hModDLL, MT_HOOK_PROC_GMP);
	if (!hkGetMsgProc)
	{
		return FALSE;
	}

	// Set hook on CallWndProc
	hhkCallWndProc = SetWindowsHookEx(WH_CALLWNDPROC, hkCallWndProc, hModDLL, NULL);
	if (!hhkCallWndProc)
	{
		return FALSE;
	}

	// Set hook on GetMessage
	hhkGetMessage = SetWindowsHookEx(WH_GETMESSAGE, hkGetMsgProc, hModDLL, NULL);
	if (!hhkGetMessage)
	{
		return FALSE;
	}

	return TRUE;
}

BOOL Hooks::Uninstall()
{
	// Nothing to undo if the hooks were not installed (Install failed or was not called): the broadcasts
	// below would remove the menus installed by the other MenuTools processes
	if (!hhkCallWndProc && !hhkGetMessage)
	{
		return TRUE;
	}

	// Send a especial message to remove menus, handled by the hook DLL of this architecture only, with a timeout
	// so a hung window can't block the exit
	DWORD_PTR dwResult = 0;
	SendMessageTimeout(HWND_BROADCAST, MT_HOOK_MSG_QUIT, MT_MACHINE_CURRENT, 0, SMTO_ABORTIFHUNG | SMTO_NOTIMEOUTIFNOTHUNG, 200, &dwResult);

	BOOL bRetn = TRUE;

	// Unset the CallWndProc hook
	if (hhkCallWndProc && !UnhookWindowsHookEx(hhkCallWndProc))
	{
		bRetn = FALSE;
	}
	hhkCallWndProc = NULL;

	// Unset the GetMessage
	if (hhkGetMessage && !UnhookWindowsHookEx(hhkGetMessage))
	{
		bRetn = FALSE;
	}
	hhkGetMessage = NULL;

	// The hook DLL is only unloaded from a process when one of its threads processes a message:
	// wake the idle GUI threads, so Windows unloads it right away
	SendMessageTimeout(HWND_BROADCAST, WM_NULL, 0, 0, SMTO_ABORTIFHUNG | SMTO_NOTIMEOUTIFNOTHUNG, 200, &dwResult);
	PostMessage(HWND_BROADCAST, WM_NULL, 0, 0);

	return bRetn;
}