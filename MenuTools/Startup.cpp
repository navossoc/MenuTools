#include "framework.h"
#include "Startup.h"

#include <ShellAPI.h>

Startup::Startup()
{
	ZeroMemory(&si, sizeof(STARTUPINFO));
	si.cb = sizeof(STARTUPINFO);
	hJob = NULL;
	flags = NONE;
	bPrimary = FALSE;
	bAnotherInstance = FALSE;
	bHelpersAllowed = FALSE;
}

Startup::~Startup()
{
	StopHelpers();

	// Close only the handles that were opened
	if (hJob)
	{
		CloseHandle(hJob);
	}
}

VOID Startup::StopHelpers()
{
	if (helpers.empty())
	{
		return;
	}

	// Ask each helper to quit, so it removes its hooks and lets Windows unload its DLL;
	// the ones still running after a while are terminated when the job is closed
	std::vector<HANDLE> handles;
	for (const Helper& helper : helpers)
	{
		PostThreadMessage(helper.pi.dwThreadId, WM_QUIT, 0, 0);
		handles.push_back(helper.pi.hProcess);
	}

	WaitForMultipleObjects((DWORD)handles.size(), handles.data(), TRUE, 2000);

	for (HANDLE hProcess : handles)
	{
		CloseHandle(hProcess);
	}
	helpers.clear();
}

VOID Startup::StopHelper(size_t index)
{
	// Ask it to quit, like StopHelpers; if it doesn't in a while, end it (Windows removes its hooks)
	const Helper& helper = helpers[index];
	PostThreadMessage(helper.pi.dwThreadId, WM_QUIT, 0, 0);

	// While waiting, handle the messages sent to the windows of this thread: the helper broadcasts its quit
	// message to every window before it ends, and would wait for them
	BOOL bEnded = FALSE;
	const ULONGLONG deadline = GetTickCount64() + 2000;
	for (ULONGLONG now = GetTickCount64(); now < deadline; now = GetTickCount64())
	{
		const DWORD dwWait = MsgWaitForMultipleObjects(1, &helper.pi.hProcess, FALSE, (DWORD)(deadline - now), QS_SENDMESSAGE);
		if (dwWait != WAIT_OBJECT_0 + 1)
		{
			bEnded = (dwWait == WAIT_OBJECT_0);
			break;
		}

		MSG msg;
		PeekMessage(&msg, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
	}

	if (!bEnded)
	{
		TerminateProcess(helper.pi.hProcess, 0);
	}

	CloseHandle(helper.pi.hProcess);
	helpers.erase(helpers.begin() + index);
}

VOID Startup::SyncHelpers(BOOL bEnableX64, BOOL bEnableX86)
{
	if (!bHelpersAllowed)
	{
		return;
	}

	const USHORT machines[] = { IMAGE_FILE_MACHINE_AMD64, IMAGE_FILE_MACHINE_I386 };
	for (USHORT machine : machines)
	{
		const BOOL bEnable = IsHelperAvailable(machine) && ((machine == IMAGE_FILE_MACHINE_AMD64) ? bEnableX64 : bEnableX86);

		size_t index = 0;
		while (index < helpers.size() && helpers[index].machine != machine)
		{
			index++;
		}
		BOOL bRunning = index < helpers.size();

		// A helper that ended by itself is started again
		if (bRunning && WaitForSingleObject(helpers[index].pi.hProcess, 0) == WAIT_OBJECT_0)
		{
			CloseHandle(helpers[index].pi.hProcess);
			helpers.erase(helpers.begin() + index);
			bRunning = FALSE;
		}

		if (bEnable && !bRunning)
		{
			CreateJobChild(machine);
		}
		else if (!bEnable && bRunning)
		{
			StopHelper(index);
		}
	}
}

BOOL Startup::IsHelperAvailable(USHORT machine)
{
	if (machine == MT_MACHINE_CURRENT)
	{
		return FALSE;
	}

	switch (GetNativeMachine())
	{
	case IMAGE_FILE_MACHINE_ARM64:
		return machine == IMAGE_FILE_MACHINE_AMD64 || machine == IMAGE_FILE_MACHINE_I386;
	case IMAGE_FILE_MACHINE_AMD64:
		return machine == IMAGE_FILE_MACHINE_I386;
	default:
		return FALSE;
	}
}

BOOL Startup::ParseFlags(LPCWSTR lpCmdLine)
{
	LPWSTR* szArglist;
	int nArgs;
	szArglist = CommandLineToArgvW(lpCmdLine, &nArgs);
	if (szArglist == NULL)
	{
		return FALSE;
	}

	// Parse command line
	for (int i = 0; i < nArgs; i++)
	{
		if (wcscmp(szArglist[i], L"-hide") == 0)
		{
			flags |= Flags::HIDE_TRAY;
		}
	}

	// Free memory
	LocalFree(szArglist);

	return TRUE;
}

BOOL Startup::CreateJob()
{
	// The job is created by the primary process, the helpers run inside it
	HANDLE hExistingJob = OpenJobObject(JOB_OBJECT_QUERY, FALSE, MT_JOB_NAME);
	if (hExistingJob)
	{
		// Check if application is a helper started by the primary process
		BOOL bIsJob = FALSE;
		if (!IsProcessInJob(GetCurrentProcess(), hExistingJob, &bIsJob))
		{
			bIsJob = FALSE;
		}
		CloseHandle(hExistingJob);

		// Otherwise, can't run more than one instance
		bAnotherInstance = !bIsJob;
		return bIsJob;
	}
	else if (GetLastError() != ERROR_FILE_NOT_FOUND)
	{
		// The job exists, but it can't be opened
		bAnotherInstance = TRUE;
		return FALSE;
	}

	const USHORT nativeMachine = GetNativeMachine();

#if !MT_DEBUG_STANDALONE
	// Started directly with a build that is not the native one: start the native one instead
	if (nativeMachine != MT_MACHINE_CURRENT && RedirectToNative(nativeMachine))
	{
		return FALSE;
	}
#endif

	// Create a job
	hJob = CreateJobObject(NULL, MT_JOB_NAME);
	if (!hJob)
	{
		return FALSE;
	}

	// Another instance created the job in the meantime
	if (GetLastError() == ERROR_ALREADY_EXISTS)
	{
		bAnotherInstance = TRUE;
		return FALSE;
	}

	bPrimary = TRUE;

#if !MT_DEBUG_STANDALONE
	// Causes all processes associated with the job to terminate when the last handle to the job is closed.
	JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli = { 0 };
	jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
	if (!SetInformationJobObject(hJob, JobObjectExtendedLimitInformation, &jeli, sizeof(JOBOBJECT_EXTENDED_LIMIT_INFORMATION)))
	{
		// Run without helpers, they would outlive the primary process
		LOGMESSAGE("SetInformationJobObject failed: %u", GetLastError());
		return TRUE;
	}

	// The helpers of the other architectures are started by SyncHelpers, as chosen in the settings
	bHelpersAllowed = TRUE;
#endif

	return TRUE;
}

BOOL Startup::RedirectToNative(USHORT nativeMachine)
{
	LPCWSTR lpExeName = GetExeName(nativeMachine);
	if (!lpExeName)
	{
		return FALSE;
	}

	WCHAR szExePath[MAX_PATH] = {};
	GetExePath(lpExeName, szExePath, MAX_PATH);
	if (GetFileAttributesW(szExePath) == INVALID_FILE_ATTRIBUTES)
	{
		return FALSE;
	}

	// Pass the arguments on
	WCHAR szCmdLine[MAX_PATH + 16] = {};
	swprintf_s(szCmdLine, L"\"%s\"%s", szExePath, (flags & HIDE_TRAY) ? L" -hide" : L"");

	PROCESS_INFORMATION pi = {};
	if (!CreateProcessW(szExePath, szCmdLine, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
	{
		LOGMESSAGE("Failed to start %s: %u", szExePath, GetLastError());
		return FALSE;
	}

	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);

	return TRUE;
}

// Creates a child to handle the processes of another architecture; it is optional, so the primary process
// keeps running if it is missing or the system can't run it
BOOL Startup::CreateJobChild(USHORT machine)
{
	LPCWSTR lpExeName = GetExeName(machine);
	if (!lpExeName)
	{
		return FALSE;
	}

	WCHAR szExePath[MAX_PATH] = {};
	GetExePath(lpExeName, szExePath, MAX_PATH);
	if (GetFileAttributesW(szExePath) == INVALID_FILE_ATTRIBUTES)
	{
		return FALSE;
	}

	// Creates a new process is created in a suspended state
	PROCESS_INFORMATION pi = {};
	if (!CreateProcessW(szExePath, NULL, NULL, NULL, FALSE,
			CREATE_SUSPENDED | CREATE_BREAKAWAY_FROM_JOB,
			NULL, NULL, &si, &pi))
	{
		// Try again without CREATE_BREAKAWAY_FROM_JOB, in case the job of the parent forbids breakaway
		if (!CreateProcessW(szExePath, NULL, NULL, NULL, FALSE,
				CREATE_SUSPENDED,
				NULL, NULL, &si, &pi))
		{
			LOGMESSAGE("Failed to start %s: %u", szExePath, GetLastError());
			return FALSE;
		}
	}

	BOOL bResult = FALSE;

	// Assigns a process to an existing job object
	if (!AssignProcessToJobObject(hJob, pi.hProcess))
	{
		LOGMESSAGE("AssignProcessToJobObject failed: %u", GetLastError());
	}
	// Execution of the thread is resumed
	else if (ResumeThread(pi.hThread) == (DWORD)-1)
	{
		LOGMESSAGE("ResumeThread failed: %u", GetLastError());
	}
	else
	{
		bResult = TRUE;
	}

	CloseHandle(pi.hThread);

	if (bResult)
	{
		// Keep the process, to stop it cleanly when MenuTools quits
		pi.hThread = NULL;
		helpers.push_back({ machine, pi });
		return TRUE;
	}

	// Don't leave the child suspended forever
	TerminateProcess(pi.hProcess, 1);
	CloseHandle(pi.hProcess);

	return FALSE;
}

USHORT Startup::GetNativeMachine()
{
	// IsWow64Process2 is available since Windows 10 1709
	typedef BOOL(WINAPI * LPFN_ISWOW64PROCESS2)(HANDLE, USHORT*, USHORT*);
	HMODULE hKernel32 = GetModuleHandleW(L"kernel32.dll");
	LPFN_ISWOW64PROCESS2 fnIsWow64Process2 = hKernel32 ? (LPFN_ISWOW64PROCESS2)GetProcAddress(hKernel32, "IsWow64Process2") : NULL;
	if (fnIsWow64Process2)
	{
		USHORT processMachine = 0;
		USHORT nativeMachine = 0;
		if (fnIsWow64Process2(GetCurrentProcess(), &processMachine, &nativeMachine))
		{
			return nativeMachine;
		}
	}

	// Windows 7 and 8 don't run on ARM64, so a process under WOW64 means x64
	BOOL bIsWOW64 = FALSE;
	if (IsWow64Process(GetCurrentProcess(), &bIsWOW64) && bIsWOW64)
	{
		return IMAGE_FILE_MACHINE_AMD64;
	}

	return MT_MACHINE_CURRENT;
}

LPCWSTR Startup::GetExeName(USHORT machine)
{
	switch (machine)
	{
	case IMAGE_FILE_MACHINE_I386:
		return MT_EXE_NAME_X86;
	case IMAGE_FILE_MACHINE_AMD64:
		return MT_EXE_NAME_X64;
	case IMAGE_FILE_MACHINE_ARM64:
		return MT_EXE_NAME_ARM64;
	default:
		return NULL;
	}
}

void Startup::GetExePath(LPCWSTR lpExeName, LPWSTR lpExePath, size_t cchExePath)
{
	// Full path in the directory of the application, since the working directory
	// is not defined when started by a scheduled task
	GetModuleFileNameW(NULL, lpExePath, (DWORD)cchExePath);
	WCHAR* pSlash = wcsrchr(lpExePath, L'\\');
	if (pSlash)
	{
		*(pSlash + 1) = L'\0';
	}
	wcscat_s(lpExePath, cchExePath, lpExeName);
}

// Runs schtasks.exe (from System32) without a window and returns its exit code
DWORD Startup::RunSchtasks(LPCWSTR lpArgs)
{
	WCHAR szSchtasks[MAX_PATH] = {};
	GetSystemDirectoryW(szSchtasks, MAX_PATH);
	wcscat_s(szSchtasks, L"\\schtasks.exe");

	WCHAR szCmdLine[MAX_PATH * 2] = {};
	swprintf_s(szCmdLine, L"\"%s\" %s", szSchtasks, lpArgs);

	STARTUPINFOW si = { sizeof(STARTUPINFOW) };
	PROCESS_INFORMATION pi = {};
	if (!CreateProcessW(szSchtasks, szCmdLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi))
	{
		return (DWORD)-1;
	}

	DWORD dwExitCode = (DWORD)-1;
	if (WaitForSingleObject(pi.hProcess, 15000) == WAIT_OBJECT_0)
	{
		GetExitCodeProcess(pi.hProcess, &dwExitCode);
	}

	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	return dwExitCode;
}

BOOL Startup::IsStartupTaskEnabled()
{
	return RunSchtasks(L"/Query /TN \"MenuTools\"") == 0;
}

BOOL Startup::SetStartupTask(BOOL bEnable)
{
	if (!bEnable)
	{
		return RunSchtasks(L"/Delete /TN \"MenuTools\" /F") == 0;
	}

	// The executable of the primary process, which asks for elevation: the task runs it with the
	// highest privileges of the user, which Windows doesn't grant at logon to the other ways of starting
	WCHAR szExePath[MAX_PATH] = {};
	GetModuleFileNameW(NULL, szExePath, MAX_PATH);

	WCHAR szArgs[MAX_PATH + 96] = {};
	swprintf_s(szArgs, L"/Create /SC ONLOGON /TN \"MenuTools\" /TR \"'%s'\" /RL HIGHEST /F", szExePath);
	return RunSchtasks(szArgs) == 0;
}
