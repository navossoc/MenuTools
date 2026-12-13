// Minimal Win32 window to test MenuTools in a process of a given architecture (x86, x64 or ARM64):
// its system menu, the middle click on its title bar and the keyboard shortcuts.
//
// Build (from a Developer Command Prompt, or with the full path of MSBuild):
//   msbuild tests\TestWindow\TestWindow.vcxproj -p:Configuration=Release -p:Platform=x64
// Platform: Win32, x64 or ARM64. Output: tests\TestWindow\<Configuration>\TestWindow_<arch>.exe
//
// Command line: an optional title, to tell several windows apart.

#include <windows.h>
#include <stdio.h>

#if defined(_M_ARM64)
#define TW_ARCH L"ARM64"
#elif defined(_M_X64)
#define TW_ARCH L"x64"
#else
#define TW_ARCH L"x86"
#endif

static LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	switch (message)
	{
	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		HDC hdc = BeginPaint(hWnd, &ps);

		WCHAR szText[128];
		swprintf_s(szText, L"Test window, %s, PID %lu", TW_ARCH, GetCurrentProcessId());
		RECT rc;
		GetClientRect(hWnd, &rc);
		DrawTextW(hdc, szText, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

		EndPaint(hWnd, &ps);
		return 0;
	}
	case WM_DESTROY:
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(hWnd, message, wParam, lParam);
}

int WINAPI wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE hPrevInstance, _In_ LPWSTR lpCmdLine, _In_ int nCmdShow)
{
	UNREFERENCED_PARAMETER(hPrevInstance);

	WNDCLASSEXW wcex = { sizeof(WNDCLASSEXW) };
	wcex.style = CS_HREDRAW | CS_VREDRAW;
	wcex.lpfnWndProc = WndProc;
	wcex.hInstance = hInstance;
	wcex.hIcon = LoadIcon(NULL, IDI_APPLICATION);
	wcex.hCursor = LoadCursor(NULL, IDC_ARROW);
	wcex.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
	wcex.lpszClassName = L"MenuToolsTestWindow";
	RegisterClassExW(&wcex);

	// Title: the one given in the command line, or the architecture and the process ID
	WCHAR szArg[128] = {};
	if (lpCmdLine)
	{
		wcsncpy_s(szArg, lpCmdLine, _TRUNCATE);
		for (size_t len = wcslen(szArg); len > 0 && szArg[len - 1] == L' '; len--)
		{
			szArg[len - 1] = L'\0';
		}
	}

	WCHAR szTitle[256];
	if (szArg[0])
	{
		swprintf_s(szTitle, L"%s (%s)", szArg, TW_ARCH);
	}
	else
	{
		swprintf_s(szTitle, L"Test Window (%s, PID %lu)", TW_ARCH, GetCurrentProcessId());
	}

	HWND hWnd = CreateWindowExW(0, wcex.lpszClassName, szTitle, WS_OVERLAPPEDWINDOW,
		CW_USEDEFAULT, CW_USEDEFAULT, 480, 320, NULL, NULL, hInstance, NULL);
	if (!hWnd)
	{
		return 1;
	}

	ShowWindow(hWnd, nCmdShow);
	UpdateWindow(hWnd);

	MSG msg;
	while (GetMessageW(&msg, NULL, 0, 0))
	{
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
	return (int)msg.wParam;
}
