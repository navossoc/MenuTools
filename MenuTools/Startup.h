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

	// Starts or stops the helper of each architecture, as chosen in the settings (primary process only)
	VOID SyncHelpers(BOOL bEnableX64, BOOL bEnableX86);

	// Stops the helpers cleanly (called when MenuTools quits)
	VOID StopHelpers();

	// The system runs programs of the architecture through a helper (x86 on x64; x64 and x86 on ARM64)
	static BOOL IsHelperAvailable(USHORT machine);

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
	BOOL CreateJobChild(USHORT machine);
	VOID StopHelper(size_t index);

	static DWORD RunSchtasks(LPCWSTR lpArgs);
	static USHORT GetNativeMachine();
	static LPCWSTR GetExeName(USHORT machine);
	static void GetExePath(LPCWSTR lpExeName, LPWSTR lpExePath, size_t cchExePath);

	// Members
protected:
	HANDLE hJob;
	STARTUPINFO si;

	// The job kills the helpers when the primary process ends, so they can be started
	BOOL bHelpersAllowed;

	// Helpers started by the primary process (only the process handle and the thread id are kept)
	struct Helper
	{
		USHORT machine;
		PROCESS_INFORMATION pi;
	};
	std::vector<Helper> helpers;
};
