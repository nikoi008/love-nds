# Boot a ROM in melonDS, wait, and save a PNG of the emulator window.
# Usage: powershell -File capture.ps1 -Rom x.nds -Out shot.png [-Seconds 6]
param(
    [Parameter(Mandatory = $true)][string]$Rom,
    [Parameter(Mandatory = $true)][string]$Out,
    [int]$Seconds = 6,
    # Optional: virtual-key code held while capturing (melonDS key binding).
    [int]$HoldVk = 0,
    # Optional: stylus press at window-relative pixel (TouchX, TouchY).
    [int]$TouchX = -1,
    [int]$TouchY = -1,
    [string]$Emu = 'C:\Users\Nmsou\Downloads\melonDS-1.1-windows-x86_64\melonDS.exe'
)

Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class W {
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern bool MoveWindow(IntPtr h, int x, int y, int w, int hh, bool r);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, IntPtr extra);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint f, int dx, int dy, uint d, IntPtr e);
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
}
'@

# Without this, GetWindowRect returns DPI-virtualised (smaller) sizes while
# PrintWindow draws at physical size, so the capture is cropped.
[W]::SetProcessDPIAware() | Out-Null

$p = Start-Process -FilePath $Emu -ArgumentList "`"$Rom`"" -PassThru
try {
    $deadline = (Get-Date).AddSeconds(20)
    while ($p.MainWindowHandle -eq 0 -and (Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 250
        $p.Refresh()
    }
    if ($p.MainWindowHandle -eq 0) { throw 'melonDS window did not appear' }
    $h = $p.MainWindowHandle
    # Large enough for both 256x192 screens at 2x plus menu bar and borders.
    [W]::MoveWindow($h, 40, 40, 540, 860, $true) | Out-Null
    Start-Sleep -Seconds $Seconds
    [W]::SetForegroundWindow($h) | Out-Null
    Start-Sleep -Milliseconds 300
    $r = New-Object W+RECT
    [W]::GetWindowRect($h, [ref]$r) | Out-Null
    if ($HoldVk -ne 0) {
        [W]::keybd_event([byte]$HoldVk, 0, 0, [IntPtr]::Zero)
    }
    if ($TouchX -ge 0) {
        [W]::SetCursorPos($r.L + $TouchX, $r.T + $TouchY) | Out-Null
        [W]::mouse_event(0x0002, 0, 0, 0, [IntPtr]::Zero)   # left down
    }
    if ($HoldVk -ne 0 -or $TouchX -ge 0) { Start-Sleep -Milliseconds 700 }
    $w = $r.R - $r.L; $hh = $r.B - $r.T
    $bmp = New-Object System.Drawing.Bitmap $w, $hh
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $dc = $g.GetHdc()
    # 2 = PW_RENDERFULLCONTENT (needed for GPU-composited windows)
    $ok = [W]::PrintWindow($h, $dc, 2)
    $g.ReleaseHdc($dc)
    if (-not $ok) {
        $g.CopyFromScreen($r.L, $r.T, 0, 0, $bmp.Size)
    }
    $g.Dispose()
    if ($TouchX -ge 0) { [W]::mouse_event(0x0004, 0, 0, 0, [IntPtr]::Zero) }  # left up
    if ($HoldVk -ne 0) { [W]::keybd_event([byte]$HoldVk, 0, 2, [IntPtr]::Zero) }
    $bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    Write-Output "saved $Out ($w x $hh), PrintWindow=$ok, title='$($p.MainWindowTitle)'"
}
finally {
    if (-not $p.HasExited) { $p.Kill() }
}
