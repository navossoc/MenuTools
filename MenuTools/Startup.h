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

	int flags;

	// Primary process: owns the job and the tray icon, and starts the helpers
	BOOL bPrimary;

private:
	BOOL RedirectToNative(USHORT nativeMachine);
	BOOL CreateJobChild(LPCWSTR lpExeName);

	static USHORT GetNativeMachine();
	static LPCWSTR GetExeName(USHORT machine);
	static void GetExePath(LPCWSTR lpExeName, LPWSTR lpExePath, size_t cchExePath);

	// Members
protected:
	HANDLE hJob;
	STARTUPINFO si;
};
