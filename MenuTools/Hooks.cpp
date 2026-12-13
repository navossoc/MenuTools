#include "framework.h"
#include "Hooks.h"

Hooks::Hooks()
{
	//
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
	wcscat_s(szDllPath, BUILD(MT_DLL_NAME));

	HMODULE hModDLL = LoadLibraryW(szDllPath);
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
	// Send a especial message to remove menus
	SendMessage(HWND_BROADCAST, MT_HOOK_MSG_QUIT, NULL, NULL);

	BOOL bRetn = TRUE;

	// Unset the CallWndProc hook
	if (!UnhookWindowsHookEx(hhkCallWndProc))
	{
		bRetn = FALSE;
	}

	// Unset the GetMessage
	if (!UnhookWindowsHookEx(hhkGetMessage))
	{
		bRetn = FALSE;
	}

	return bRetn;
}