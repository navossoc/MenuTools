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

	// Runs a menu command (an ID without the offset of the window)
	BOOL Command(HWND hWnd, UINT wmId);
};

// Set when this process is excluded in the settings (issue #23)
extern BOOL g_bExcluded;
