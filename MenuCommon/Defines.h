#pragma once

// Debug: run any build alone as the primary process, without helpers and without redirection
#define MT_DEBUG_STANDALONE FALSE

// Current architecture: machine type, hook DLL and application title
#if defined(_M_X64)
#define MT_MACHINE_CURRENT IMAGE_FILE_MACHINE_AMD64
#define MT_DLL_CURRENT	   _T("MenuToolsHook_x64.dll")
#define MT_IDS_APP_TITLE   IDS_APP_TITLE64
#elif defined(_M_ARM64)
#define MT_MACHINE_CURRENT IMAGE_FILE_MACHINE_ARM64
#define MT_DLL_CURRENT	   _T("MenuToolsHook_ARM64.dll")
#define MT_IDS_APP_TITLE   IDS_APP_TITLE_ARM64
#elif defined(_M_IX86)
#define MT_MACHINE_CURRENT IMAGE_FILE_MACHINE_I386
#define MT_DLL_CURRENT	   _T("MenuToolsHook_x86.dll")
#define MT_IDS_APP_TITLE   IDS_APP_TITLE
#else
#error Unsupported architecture
#endif

// Strings
#define MT_EXE_NAME_X86				  _T("MenuTools_x86.exe")
#define MT_EXE_NAME_X64				  _T("MenuTools_x64.exe")
#define MT_EXE_NAME_ARM64			  _T("MenuTools_ARM64.exe")
#define MT_JOB_NAME					  _T("MenuToolsJob")
#define MT_SHARED_CONFIG_NAME		  _T("Local\\MenuToolsSharedConfig")

// Asks the primary process to show the settings window (MenuTools started again while running)
#define MT_MSG_SHOW_SETTINGS		  _T("MenuToolsShowSettings")

// Hook
#define MT_HOOK_PROC_CWP			  "CallWndProc"
#define MT_HOOK_PROC_GMP			  "GetMsgProc"

// Hook -> Messages
#define MT_HOOK_MSG_QUIT			  RegisterWindowMessage(_T("MenuToolsQuit"))
#define MT_HOOK_MSG_TRAY			  (WM_USER + 0x210)

// Asks the hook in the process of a window to run a command on it (wParam: the command, without the offset of the
// window); posted by the primary process for the keyboard shortcuts (issue #10)
#define MT_HOOK_MSG_COMMAND			  RegisterWindowMessage(_T("MenuToolsCommand"))

// Menu
#define MT_MENU_PRIORITY			  (WM_USER + 0x2100)
#define MT_MENU_TRANSPARENCY		  (WM_USER + 0x2200)
#define MT_MENU_ALWAYS_ON_TOP		  (WM_USER + 0x2010)
#define MT_MENU_MINIMIZE_TO_TRAY	  (WM_USER + 0x2020)
#define MT_MENU_ROLL_UP				  (WM_USER + 0x2040)
#define MT_MENU_SEPARATOR			  (WM_USER + 0x2030)

// Menu -> Priority
#define MT_MENU_PRIORITY_REALTIME	  (WM_USER + 0x2110)
#define MT_MENU_PRIORITY_HIGH		  (WM_USER + 0x2120)
#define MT_MENU_PRIORITY_ABOVE_NORMAL (WM_USER + 0x2130)
#define MT_MENU_PRIORITY_NORMAL		  (WM_USER + 0x2140)
#define MT_MENU_PRIORITY_BELOW_NORMAL (WM_USER + 0x2150)
#define MT_MENU_PRIORITY_LOW		  (WM_USER + 0x2160)

// Menu -> Transparency
#define MT_MENU_TRANSPARENCY_0		  (WM_USER + 0x2210)
#define MT_MENU_TRANSPARENCY_10		  (WM_USER + 0x2220)
#define MT_MENU_TRANSPARENCY_20		  (WM_USER + 0x2230)
#define MT_MENU_TRANSPARENCY_30		  (WM_USER + 0x2240)
#define MT_MENU_TRANSPARENCY_40		  (WM_USER + 0x2250)
#define MT_MENU_TRANSPARENCY_50		  (WM_USER + 0x2260)
#define MT_MENU_TRANSPARENCY_60		  (WM_USER + 0x2270)
#define MT_MENU_TRANSPARENCY_70		  (WM_USER + 0x2280)
#define MT_MENU_TRANSPARENCY_80		  (WM_USER + 0x2290)
#define MT_MENU_TRANSPARENCY_90		  (WM_USER + 0x22A0)
#define MT_MENU_TRANSPARENCY_100	  (WM_USER + 0x22B0)

// Commands of the keyboard shortcuts only: one step of 10% more or less transparency
#define MT_CMD_TRANSPARENCY_MORE	  (WM_USER + 0x2310)
#define MT_CMD_TRANSPARENCY_LESS	  (WM_USER + 0x2320)

// Tray
#define MT_TRAY_MESSAGE				  (WM_USER + 0x200)