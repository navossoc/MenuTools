// dllmain.cpp : Defines the entry point for the DLL application.
#include "pch.h"
#include "MenuTools.h"

#include "MenuCommon/SharedConfig.h"

// Set when this process is excluded in the settings: the hooks only pass the messages on
BOOL g_bExcluded = FALSE;

// Checks if this process is excluded in the settings
static BOOL IsProcessExcluded()
{
	WCHAR szPath[MAX_PATH] = {};
	if (!GetModuleFileNameW(NULL, szPath, MAX_PATH))
	{
		return FALSE;
	}

	const WCHAR* pName = wcsrchr(szPath, L'\\');
	pName = pName ? pName + 1 : szPath;

	SharedConfigReader reader;
	SharedConfig cfg;
	return reader.Read(cfg) && SharedConfigReader::IsProcessExcluded(cfg, pName);
}

BOOL APIENTRY DllMain(HMODULE hModule,
	DWORD ul_reason_for_call,
	LPVOID lpReserved)
{
	UNREFERENCED_PARAMETER(hModule);
	UNREFERENCED_PARAMETER(lpReserved);

	if (ul_reason_for_call == DLL_PROCESS_ATTACH)
	{
		// The DLL can't refuse to load in the excluded processes: Windows would load it again for every
		// hooked message, which is very slow. So it stays loaded, but the hooks do nothing there (issue #23)
		if (IsProcessExcluded())
		{
			g_bExcluded = TRUE;
		}
	}

	return TRUE;
}
