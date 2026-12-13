namespace MenuTools
{
	// Functions
	BOOL Install(HWND hWnd);
	BOOL Uninstall(HWND hWnd);
	VOID Status(HWND hWnd);

	// Roll-up
	BOOL IsRolledUp(HWND hWnd);
	BOOL ToggleRollUp(HWND hWnd);
	VOID UnrollAll();
	VOID RestoreAllFromTray();
	VOID OnWindowDestroy(HWND hWnd);

	// Settings published by the primary process
	UINT GetMiddleClickAction();

	// Callback
	BOOL TrayProc(HWND hWnd, WPARAM wParam, LPARAM lParam);
	BOOL WndProc(HWND hWnd, WPARAM wParam, LPARAM lParam);
};

// Set when this process is excluded in the settings (issue #23)
extern BOOL g_bExcluded;

// Helpers
BOOL InsertSubMenu(HMENU hMenu, HMENU hSubMenu, UINT uPosition, UINT uFlags, UINT uIDNewItem, LPCWSTR lpNewItem);
BOOL IsMenuItem(HMENU hMenu, UINT item);