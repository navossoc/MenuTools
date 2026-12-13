#include <vector>

class Startup
{
public:
	// Enums
	enum Flags
	{
		NONE = 0,
		HIDE_TRAY = 1
	};

	// Functions
	Startup();
	~Startup();

	BOOL ParseFlags(LPCWSTR lpCmdLine);
	BOOL CreateJob();

	// Stops the helpers cleanly (called when MenuTools quits)
	VOID StopHelpers();

	// Start with Windows: a scheduled task at logon, the same one created by the installer (issue #22)
	static BOOL IsStartupTaskEnabled();
	static BOOL SetStartupTask(BOOL bEnable);

	int flags;

	// Primary process: owns the job and the tray icon, and starts the helpers
	BOOL bPrimary;

	// CreateJob failed because MenuTools is already running
	BOOL bAnotherInstance;

private:
	BOOL RedirectToNative(USHORT nativeMachine);
	BOOL CreateJobChild(LPCWSTR lpExeName);

	static DWORD RunSchtasks(LPCWSTR lpArgs);
	static USHORT GetNativeMachine();
	static LPCWSTR GetExeName(USHORT machine);
	static void GetExePath(LPCWSTR lpExeName, LPWSTR lpExePath, size_t cchExePath);

	// Members
protected:
	HANDLE hJob;
	STARTUPINFO si;

	// Helpers started by the primary process (only the process handle and the thread id are kept)
	std::vector<PROCESS_INFORMATION> helpers;
};
