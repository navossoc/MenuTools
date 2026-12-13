namespace MenuTools
{
	// Functions
	BOOL Install(HWND hWnd);
	BOOL Uninstall(HWND hWnd);
	VOID Status(HWND hWnd);

	// Roll-up
	BOOL ToggleRollUp(HWND hWnd);
	VOID UnrollAll();
	VOID RestoreAllFromTray();
	VOID OnWindowDestroy(HWND hWnd);

	// Callback
	BOOL TrayProc(HWND hWnd, WPARAM wParam, LPARAM lParam);
	BOOL WndProc(HWND hWnd, WPARAM wParam, LPARAM lParam);
};

// Helpers
BOOL InsertSubMenu(HMENU hMenu, HMENU hSubMenu, UINT uPosition, UINT uFlags, UINT uIDNewItem, LPCWSTR lpNewItem);
BOOL IsMenuItem(HMENU hMenu, UINT item);