// MenuTools.cpp : Defines the entry point for the application.
//

#include "framework.h"
#include "MenuTools.h"
#include "Hooks.h"
#include "SettingsDialog.h"
#include "Shortcuts.h"
#include "Startup.h"
#include "version.h"

#include "MenuCommon/Settings.h"
#include "MenuCommon/TrayIcon.h"

#define MAX_LOADSTRING		100

// Tray icon retries, while the taskbar is not ready (at logon, for example)
#define IDT_TRAY_RETRY		1
#define TRAY_RETRY_INTERVAL 1000 // ms
#define TRAY_RETRY_COUNT	60

// Global Variables:
HINSTANCE hInst;					 // current instance
HWND g_hWnd;						 // current window handle
TCHAR szTitle[MAX_LOADSTRING];		 // The title bar text
TCHAR szWindowClass[MAX_LOADSTRING]; // the main window class name
UINT uTrayId;
TrayIcon* g_pTray = NULL; // tray icon of the primary process
BOOL g_bTrayHidden = FALSE;
UINT g_uShowSettings = 0; // registered in the primary process only
UINT g_uTaskbarCreated = 0;
UINT g_uTrayRetries = 0;

// Settings of the primary process, published to the hooked processes
AppSettings g_settings;
SharedConfigWriter g_sharedConfig;

// Starts the helpers of the other architectures (primary process only)
Startup* g_pStartup = NULL;

// Forward declarations of functions included in this code module:
ATOM MyRegisterClass(HINSTANCE hInstance);
BOOL InitInstance(HINSTANCE, int);
void ShowTrayIcon();
void ApplySettings(const AppSettings& settings);
void OpenSettings();
void ShowSettingsOfRunningInstance(HINSTANCE hInstance);
LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK About(HWND, UINT, WPARAM, LPARAM);

int APIENTRY _tWinMain(_In_ HINSTANCE hInstance,
	_In_opt_ HINSTANCE hPrevInstance,
	_In_ LPTSTR lpCmdLine,
	_In_ int nCmdShow)
{
	UNREFERENCED_PARAMETER(hPrevInstance);
	UNREFERENCED_PARAMETER(lpCmdLine);
	UNREFERENCED_PARAMETER(nCmdShow);

	// Load the DLLs only from System32 by default, so a DLL put next to the executable (in portable mode,
	// for example) can't be loaded in place of a system one; Windows 7 needs the KB2533623 update for this
	typedef BOOL(WINAPI * LPFN_SETDEFAULTDLLDIRECTORIES)(DWORD);
	LPFN_SETDEFAULTDLLDIRECTORIES fnSetDefaultDllDirectories =
		(LPFN_SETDEFAULTDLLDIRECTORIES)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetDefaultDllDirectories");
	if (fnSetDefaultDllDirectories)
	{
		fnSetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
	}

	Startup startup;
	// Command line arguments
	if (!startup.ParseFlags(GetCommandLineW()))
	{
		return FALSE;
	}

	// Single instance
	if (!startup.CreateJob())
	{
		// Started again while running: show the settings of the running instance, the way back to them
		// when the tray icon is hidden
		if (startup.bAnotherInstance)
		{
			ShowSettingsOfRunningInstance(hInstance);
		}
		return FALSE;
	}

	// Settings, published to the hooked processes of every architecture (primary process only)
	if (startup.bPrimary)
	{
		if (!SettingsManager::Load(g_settings))
		{
			// Create the settings file with the default values, so they can be edited
			SettingsManager::Save(g_settings);
		}

		SharedConfig cfg;
		SettingsManager::ToSharedConfig(g_settings, cfg);
		if (g_sharedConfig.Create())
		{
			g_sharedConfig.Update(cfg);
		}

		// Helpers of the other architectures, as chosen in the settings
		g_pStartup = &startup;
		startup.SyncHelpers(g_settings.enableHelperX64, g_settings.enableHelperX86);
	}

	// Initialize global strings
	LoadString(hInstance, MT_IDS_APP_TITLE, szTitle, MAX_LOADSTRING);
	LoadString(hInstance, IDC_MENUTOOLS, szWindowClass, MAX_LOADSTRING);
	MyRegisterClass(hInstance);

	// Perform application initialization:
	if (!InitInstance(hInstance, SW_HIDE))
	{
		return FALSE;
	}

	// Create tray icon (primary process only); it is shown unless hidden by the -hide flag or by the settings
	TrayIcon tray(g_hWnd);
	if (startup.bPrimary)
	{
		tray.SetCallBackMessage(MT_TRAY_MESSAGE);
		g_pTray = &tray;

		// Explorer broadcasts TaskbarCreated when the taskbar is created again (it restarted or started late);
		// the message comes from a process with lower integrity, so allow it through UIPI when elevated
		g_uTaskbarCreated = RegisterWindowMessage(_T("TaskbarCreated"));
		ChangeWindowMessageFilterEx(g_hWnd, g_uTaskbarCreated, MSGFLT_ALLOW, NULL);

		// Asked by another instance to show the settings; allowed through UIPI, since that instance may not be elevated
		g_uShowSettings = RegisterWindowMessage(MT_MSG_SHOW_SETTINGS);
		ChangeWindowMessageFilterEx(g_hWnd, g_uShowSettings, MSGFLT_ALLOW, NULL);

		g_bTrayHidden = (startup.flags & Startup::HIDE_TRAY) || g_settings.hideTrayIcon;
		if (!g_bTrayHidden)
		{
			ShowTrayIcon();
		}

		// Keyboard shortcuts (issue #10)
		Shortcuts::Register(g_hWnd, g_settings);
	}

	// Install wide hooks
	Hooks hooks;
	if (!hooks.Install())
	{
		// TODO: L10n
		MessageBox(g_hWnd, _T("Failed to install hooks!"), szTitle, MB_OK);
		return FALSE;
	}

	// Main message loop:
	MSG msg;
	while (GetMessage(&msg, NULL, 0, 0))
	{
		TranslateMessage(&msg);
		DispatchMessage(&msg);
	}

	return (int)msg.wParam;
}

//
//  FUNCTION: MyRegisterClass()
//
//  PURPOSE: Registers the window class.
//
ATOM MyRegisterClass(HINSTANCE hInstance)
{
	WNDCLASSEX wcex;

	wcex.cbSize = sizeof(WNDCLASSEX);

	wcex.style = CS_HREDRAW | CS_VREDRAW;
	wcex.lpfnWndProc = WndProc;
	wcex.cbClsExtra = 0;
	wcex.cbWndExtra = 0;
	wcex.hInstance = hInstance;
	wcex.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_MENUTOOLS));
	wcex.hCursor = LoadCursor(NULL, IDC_ARROW);
	wcex.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
	wcex.lpszMenuName = MAKEINTRESOURCE(IDC_MENUTOOLS);
	wcex.lpszClassName = szWindowClass;
	wcex.hIconSm = LoadIcon(wcex.hInstance, MAKEINTRESOURCE(IDI_SMALL));

	return RegisterClassEx(&wcex);
}

//
//   FUNCTION: InitInstance(HINSTANCE, int)
//
//   PURPOSE: Saves instance handle and creates main window
//
//   COMMENTS:
//
//        In this function, we save the instance handle in a global variable and
//        create and display the main program window.
//
BOOL InitInstance(HINSTANCE hInstance, int nCmdShow)
{
	hInst = hInstance; // Store instance handle in our global variable

	g_hWnd = CreateWindow(szWindowClass, szTitle, WS_OVERLAPPEDWINDOW,
		CW_USEDEFAULT, 0, 0, 0, NULL, NULL, NULL, NULL);

	if (!g_hWnd)
	{
		return FALSE;
	}

	ShowWindow(g_hWnd, nCmdShow);

	return TRUE;
}

//
//  FUNCTION: ShowTrayIcon()
//
//  PURPOSE: Adds the tray icon; if the taskbar is not ready, retries for a while.
//
//  COMMENTS:
//
//        If the taskbar is created later, TaskbarCreated adds the icon too.
//
void ShowTrayIcon()
{
	uTrayId = g_pTray->Show();
	if (uTrayId)
	{
		KillTimer(g_hWnd, IDT_TRAY_RETRY);
		return;
	}

	LOGMESSAGE("Failed to create tray icon, retrying");
	g_uTrayRetries = TRAY_RETRY_COUNT;
	SetTimer(g_hWnd, IDT_TRAY_RETRY, TRAY_RETRY_INTERVAL, NULL);
}

//
//  FUNCTION: ShowSettingsOfRunningInstance(HINSTANCE)
//
//  PURPOSE: Asks the running instance to show its settings window.
//
//  COMMENTS:
//
//        The message is posted to every MenuTools window; only the primary process handles it.
//
void ShowSettingsOfRunningInstance(HINSTANCE hInstance)
{
	LoadString(hInstance, IDC_MENUTOOLS, szWindowClass, MAX_LOADSTRING);
	const UINT uShowSettings = RegisterWindowMessage(MT_MSG_SHOW_SETTINGS);

	HWND hWnd = NULL;
	while ((hWnd = FindWindowEx(NULL, hWnd, szWindowClass, NULL)) != NULL)
	{
		// This process is in the foreground (it was just started): let the running one show its window in front
		DWORD dwProcessId = 0;
		GetWindowThreadProcessId(hWnd, &dwProcessId);
		AllowSetForegroundWindow(dwProcessId);

		PostMessage(hWnd, uShowSettings, 0, 0);
	}
}

//
//  FUNCTION: OpenSettings()
//
//  PURPOSE: Shows the settings window.
//
void OpenSettings()
{
	// Already open: brought to the front
	AppSettings settings = g_settings;
	if (SettingsDialog::IsOpen())
	{
		SettingsDialog::Show(hInst, g_hWnd, settings, ApplySettings);
		return;
	}

	// The keyboard shortcuts are suspended while the window is open, so their keys can be pressed in it
	Shortcuts::Unregister(g_hWnd);
	SettingsDialog::Show(hInst, g_hWnd, settings, ApplySettings);
	Shortcuts::Register(g_hWnd, g_settings);
}

//
//  FUNCTION: ApplySettings(const AppSettings&)
//
//  PURPOSE: Applies the settings saved by the settings window to the running processes.
//
void ApplySettings(const AppSettings& settings)
{
	g_settings = settings;

	// The hooked processes read the new settings right away
	SharedConfig cfg;
	SettingsManager::ToSharedConfig(g_settings, cfg);
	g_sharedConfig.Update(cfg);

	// Tray icon
	if (g_settings.hideTrayIcon && !g_bTrayHidden)
	{
		KillTimer(g_hWnd, IDT_TRAY_RETRY);
		g_pTray->Hide();
	}
	else if (!g_settings.hideTrayIcon && g_bTrayHidden)
	{
		ShowTrayIcon();
	}
	g_bTrayHidden = g_settings.hideTrayIcon;

	// Helpers of the other architectures
	g_pStartup->SyncHelpers(g_settings.enableHelperX64, g_settings.enableHelperX86);

	// The keyboard shortcuts are registered again when the window is closed
}

//
//  FUNCTION: WndProc(HWND, UINT, WPARAM, LPARAM)
//
//  PURPOSE:  Processes messages for the main window.
//
//  WM_COMMAND	- process the application menu
//  WM_DESTROY	- post a quit message and return
//
//
LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	int wmId, wmEvent;

	// Another instance asked to show the settings
	if (g_uShowSettings && message == g_uShowSettings)
	{
		OpenSettings();
		return 0;
	}

	// The taskbar was created again, the tray icon must be added again
	if (g_pTray && !g_bTrayHidden && g_uTaskbarCreated && message == g_uTaskbarCreated)
	{
		ShowTrayIcon();
		return 0;
	}

	switch (message)
	{
	case WM_HOTKEY:
		if (!Shortcuts::OnHotkey(wParam))
		{
			return DefWindowProc(hWnd, message, wParam, lParam);
		}
		return 0;
	case WM_TIMER:
		if (wParam == IDT_TRAY_RETRY)
		{
			uTrayId = g_pTray->Show();
			if (uTrayId || --g_uTrayRetries == 0)
			{
				KillTimer(hWnd, IDT_TRAY_RETRY);
			}
			return 0;
		}
		return DefWindowProc(hWnd, message, wParam, lParam);
		// Notify icon message
	case MT_TRAY_MESSAGE:
	{
		// Taskbar icon id
		if (wParam == uTrayId)
		{
			// Message
			switch (lParam)
			{
			case WM_RBUTTONDOWN:
			{
				POINT pt;
				GetCursorPos(&pt);

				SetForegroundWindow(hWnd);

				HMENU hMenu = GetSubMenu(GetMenu(hWnd), 0);
				SetMenuDefaultItem(hMenu, IDM_SETTINGS, FALSE);
				TrackPopupMenuEx(hMenu, TPM_RIGHTBUTTON, pt.x, pt.y, hWnd, NULL);
				PostMessage(hWnd, WM_NULL, 0, 0);
			}
			break;
			case WM_LBUTTONDBLCLK:
				OpenSettings();
				break;
			}
		}

		return DefWindowProc(hWnd, message, wParam, lParam);
	}
	case WM_COMMAND:
		wmId = LOWORD(wParam);
		wmEvent = HIWORD(wParam);
		// Parse the menu selections:
		switch (wmId)
		{
		case IDM_SETTINGS:
			OpenSettings();
			break;
		case IDM_ABOUT:
			DialogBox(hInst, MAKEINTRESOURCE(IDD_ABOUTBOX), hWnd, About);
			break;
		case IDM_EXIT:
			DestroyWindow(hWnd);
			break;
		default:
			return DefWindowProc(hWnd, message, wParam, lParam);
		}
		break;
	case WM_DESTROY:
		PostQuitMessage(0);
		break;
	default:
		return DefWindowProc(hWnd, message, wParam, lParam);
	}
	return 0;
}

// Message handler for about box.
INT_PTR CALLBACK About(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
	UNREFERENCED_PARAMETER(lParam);
	switch (message)
	{
	case WM_INITDIALOG:
		// Version of the build, from git (scripts/version.ps1)
		SetDlgItemText(hDlg, IDC_ABOUT_VERSION, _T("MenuTools, Version ") _T(MT_VERSION));
		return (INT_PTR)TRUE;

	case WM_COMMAND:
		if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)
		{
			EndDialog(hDlg, LOWORD(wParam));
			return (INT_PTR)TRUE;
		}
		break;
	}
	return (INT_PTR)FALSE;
}
