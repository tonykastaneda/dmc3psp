"""Run a program on a hidden Windows desktop, so test runs never show a window, take focus or appear in the taskbar.

The desktop (WinSta0\\dmc3psp-tests) is created once and kept; PPSSPP renders there as it would on screen (the test
room writes its own screenshots). launch() returns an object with poll(), kill(), wait() and returncode, like Popen.
Set DMC3PSP_VISIBLE=1 to run on the normal desktop instead.
"""
import ctypes
import os
import subprocess
from ctypes import wintypes

DESKTOP = "dmc3psp-tests"
_k32 = ctypes.WinDLL("kernel32", use_last_error=True)
_u32 = ctypes.WinDLL("user32", use_last_error=True)
_u32.CreateDesktopW.restype = wintypes.HANDLE
_u32.CreateDesktopW.argtypes = [wintypes.LPCWSTR, wintypes.LPCWSTR, ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p]
_desktop_handle = None


class _StartupInfo(ctypes.Structure):
    _fields_ = [("cb", wintypes.DWORD), ("lpReserved", wintypes.LPWSTR), ("lpDesktop", wintypes.LPWSTR),
                ("lpTitle", wintypes.LPWSTR), ("dwX", wintypes.DWORD), ("dwY", wintypes.DWORD),
                ("dwXSize", wintypes.DWORD), ("dwYSize", wintypes.DWORD), ("dwXCountChars", wintypes.DWORD),
                ("dwYCountChars", wintypes.DWORD), ("dwFillAttribute", wintypes.DWORD), ("dwFlags", wintypes.DWORD),
                ("wShowWindow", wintypes.WORD), ("cbReserved2", wintypes.WORD), ("lpReserved2", ctypes.c_void_p),
                ("hStdInput", wintypes.HANDLE), ("hStdOutput", wintypes.HANDLE), ("hStdError", wintypes.HANDLE)]


class _ProcessInfo(ctypes.Structure):
    _fields_ = [("hProcess", wintypes.HANDLE), ("hThread", wintypes.HANDLE), ("dwProcessId", wintypes.DWORD),
                ("dwThreadId", wintypes.DWORD)]


class HiddenProcess:
    def __init__(self, info):
        self._h = info.hProcess
        self.pid = info.dwProcessId
        self.returncode = None
        _k32.CloseHandle(info.hThread)

    def poll(self):
        if self.returncode is None:
            code = wintypes.DWORD()
            _k32.GetExitCodeProcess(self._h, ctypes.byref(code))
            if code.value != 259:   # STILL_ACTIVE
                self.returncode = code.value
        return self.returncode

    def wait(self, timeout=None):
        _k32.WaitForSingleObject(self._h, 0xFFFFFFFF if timeout is None else int(timeout * 1000))
        return self.poll()

    def kill(self):
        if self.poll() is None:
            _k32.TerminateProcess(self._h, 1)

    terminate = kill


def launch(args, cwd=None, tail=""):
    """Start args (a list, then `tail`, a command line already quoted) on the hidden desktop; with DMC3PSP_VISIBLE=1, a
    plain Popen."""
    global _desktop_handle
    if os.environ.get("DMC3PSP_VISIBLE") == "1":
        return subprocess.Popen(subprocess.list2cmdline([str(a) for a in args]) + (" " + tail if tail else ""), cwd=cwd)
    if _desktop_handle is None:
        _desktop_handle = _u32.CreateDesktopW(DESKTOP, None, None, 0, 0x10000000, None)   # GENERIC_ALL
        if not _desktop_handle:
            raise OSError(ctypes.get_last_error(), "CreateDesktop failed")
    si = _StartupInfo()
    si.cb = ctypes.sizeof(si)
    si.lpDesktop = "WinSta0\\" + DESKTOP
    pi = _ProcessInfo()
    command = ctypes.create_unicode_buffer(subprocess.list2cmdline([str(a) for a in args]) + (" " + tail if tail else ""))
    if not _k32.CreateProcessW(None, command, None, None, False, 0, None, None if cwd is None else str(cwd),
                               ctypes.byref(si), ctypes.byref(pi)):
        raise OSError(ctypes.get_last_error(), "CreateProcess failed")
    return HiddenProcess(pi)


if __name__ == "__main__":
    # For PowerShell: python tools/hidden_desktop.py <cwd> <program> prints the started process's id; its arguments,
    # a command line already quoted, come in $env:DMC3PSP_ARGS (no quoting lost between PowerShell 5 and 7).
    import sys
    proc = launch(sys.argv[2:3], cwd=sys.argv[1], tail=os.environ.get("DMC3PSP_ARGS", ""))
    # The desktop lives while a handle or a thread holds it: wait for the program's window before letting go of ours.
    _u32.WaitForInputIdle(proc._h, 15000)
    print(proc.pid)
