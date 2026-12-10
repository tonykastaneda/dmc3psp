# Mutes PPSSPP in the Windows volume mixer (its audio session), so test runs stay quiet. Windows keeps per-app
# mixer settings, so once is usually enough; tools/ppsspp_scene.py calls this after each launch anyway.
#   powershell -ExecutionPolicy Bypass -File tools\mute_ppsspp.ps1 [-Unmute] [-WaitSeconds 10]
param([switch]$Unmute, [int]$WaitSeconds = 10)

Add-Type -Language CSharp @"
using System;
using System.Runtime.InteropServices;
namespace MixerMute {
  [ComImport, Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")] class MMDeviceEnumerator {}
  [Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  interface IMMDeviceEnumerator { int NotImpl1(); int GetDefaultAudioEndpoint(int dataFlow, int role, out IMMDevice ep); }
  [Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  interface IMMDevice { int Activate(ref Guid iid, int ctx, IntPtr p, [MarshalAs(UnmanagedType.IUnknown)] out object o); }
  [Guid("77AA99A0-1BD6-484F-8BC7-2C654C9A9B6F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  interface IAudioSessionManager2 { int NotImpl1(); int NotImpl2(); int GetSessionEnumerator(out IAudioSessionEnumerator e); }
  [Guid("E2F5BB11-0570-40CA-ACDD-3AA01277DEE8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  interface IAudioSessionEnumerator { int GetCount(out int n); int GetSession(int i, out IAudioSessionControl2 s); }
  [Guid("bfb7ff88-7239-4fc9-8fa2-07c950be9c6d"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  interface IAudioSessionControl2 {
    int a1(); int a2(); int a3(); int a4(); int a5(); int a6(); int a7(); int a8(); int a9();
    int GetSessionIdentifier([MarshalAs(UnmanagedType.LPWStr)] out string s);
    int GetSessionInstanceIdentifier([MarshalAs(UnmanagedType.LPWStr)] out string s);
    int GetProcessId(out uint pid);
  }
  [Guid("87CE5498-68D6-44E5-9215-6DA47EF883D8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  interface ISimpleAudioVolume { int SetMasterVolume(float v, ref Guid ctx); int GetMasterVolume(out float v); int SetMute(bool m, ref Guid ctx); int GetMute(out bool m); }
  public static class Mixer {
    public static int SetMute(int[] pids, bool mute) {
      var en = (IMMDeviceEnumerator)(new MMDeviceEnumerator());
      IMMDevice dev; en.GetDefaultAudioEndpoint(0, 1, out dev);
      Guid iid = typeof(IAudioSessionManager2).GUID; object o;
      dev.Activate(ref iid, 23, IntPtr.Zero, out o);
      IAudioSessionEnumerator se; ((IAudioSessionManager2)o).GetSessionEnumerator(out se);
      int n, done = 0; se.GetCount(out n);
      for (int i = 0; i < n; ++i) {
        IAudioSessionControl2 s; se.GetSession(i, out s);
        uint pid; s.GetProcessId(out pid);
        if (Array.IndexOf(pids, (int)pid) < 0) continue;
        Guid g = Guid.Empty; ((ISimpleAudioVolume)s).SetMute(mute, ref g); ++done;
      }
      return done;
    }
  }
}
"@

$deadline = (Get-Date).AddSeconds($WaitSeconds)
do {
    $pids = @(Get-Process -Name "PPSSPPWindows*" -ErrorAction SilentlyContinue | ForEach-Object Id)
    if ($pids.Count) {
        $n = [MixerMute.Mixer]::SetMute([int[]]$pids, -not $Unmute)
        if ($n -gt 0) { Write-Output "PPSSPP $(if ($Unmute) {'unmuted'} else {'muted'}): $n session(s)"; exit 0 }
    }
    Start-Sleep -Milliseconds 250
} while ((Get-Date) -lt $deadline)
Write-Output "PPSSPP: no audio session found"
exit 1
