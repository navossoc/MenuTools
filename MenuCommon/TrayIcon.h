#pragma once

#include <ShellAPI.h>

#define TRAYICON_MESSAGE MT_HOOK_MSG_TRAY

class TrayIcon
{
	// Functions
public:
	TrayIcon(HWND hWnd);
	~TrayIcon();

	// Each object owns its icon, which is removed when the object is destroyed
	TrayIcon(const TrayIcon&) = delete;
	TrayIcon& operator=(const TrayIcon&) = delete;

	void SetCallBackMessage(UINT uMessage);

	UINT Show();
	BOOL Hide();

private:
	HICON GetWindowIcon(HWND hWnd);

	// Members
protected:
	NOTIFYICONDATA nid;
	static UINT uId;
};
