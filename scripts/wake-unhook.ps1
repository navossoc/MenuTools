# Sends a WM_NULL broadcast to all top-level windows to wake idle GUI threads
# so Windows immediately unloads MenuToolsHook*.dll after UnhookWindowsHookEx.

Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;

public static class NativeWake
{
    public const int HWND_BROADCAST = 0xFFFF;
    public const uint WM_NULL = 0x0000;
    public const uint SMTO_ABORTIFHUNG = 0x0002;
    public const uint SMTO_NOTIMEOUTIFNOTHUNG = 0x0008;

    [DllImport("user32.dll", SetLastError = true)]
    public static extern IntPtr SendMessageTimeout(
        IntPtr hWnd,
        uint Msg,
        UIntPtr wParam,
        IntPtr lParam,
        uint fuFlags,
        uint uTimeout,
        out UIntPtr lpdwResult);
}
"@

$result = [UIntPtr]::Zero
[void][NativeWake]::SendMessageTimeout(
    [IntPtr][NativeWake]::HWND_BROADCAST,
    [NativeWake]::WM_NULL,
    [UIntPtr]::Zero,
    [IntPtr]::Zero,
    [NativeWake]::SMTO_ABORTIFHUNG -bor [NativeWake]::SMTO_NOTIMEOUTIFNOTHUNG,
    200,
    [ref]$result)

Write-Host "WM_NULL broadcast sent."
