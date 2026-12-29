"""在私有 Windows 桌面重跑 SDL 联调。需要 pywin32，全程不切换桌面。"""
import ctypes as ct
from ctypes import wintypes as w
import os
from pathlib import Path
import subprocess
import time
import uuid
import win32event
import win32process
import msvcrt

root = Path(__file__).resolve().parents[1]
out = root/'build/native'
out.mkdir(parents=True,exist_ok=True)
u = ct.WinDLL("user32", use_last_error=True)
u.CreateDesktopW.argtypes = (w.LPCWSTR, w.LPCWSTR, ct.c_void_p, w.DWORD, w.DWORD, ct.c_void_p)
u.CreateDesktopW.restype = w.HANDLE
u.CloseDesktop.argtypes = (w.HANDLE,)
callback = ct.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
u.EnumDesktopWindows.argtypes = (w.HANDLE, callback, w.LPARAM)
u.GetWindowTextW.argtypes = (w.HWND, w.LPWSTR, ct.c_int)
u.GetWindowThreadProcessId.argtypes = (w.HWND,ct.POINTER(w.DWORD))
u.PostMessageW.argtypes = (w.HWND,w.UINT,w.WPARAM,w.LPARAM)
u.IsWindowVisible.argtypes = (w.HWND,)
name = "NVLabCheck-" + uuid.uuid4().hex
desktop = u.CreateDesktopW(name, None, None, 0, 0x01ff, None)
if not desktop:
    raise ct.WinError(ct.get_last_error())

def run(args, label):
    log=out/(label+".txt")
    found=[]
    @callback
    def inspect(hwnd, _):
        pid=w.DWORD()
        u.GetWindowThreadProcessId(hwnd,ct.byref(pid))
        title=ct.create_unicode_buffer(256)
        u.GetWindowTextW(hwnd,title,256)
        if pid.value==process_id and u.IsWindowVisible(hwnd) and title.value.startswith('NVBoard'):
            found.append(hwnd)
        return True
    with log.open('wb') as f, open(os.devnull,'rb') as empty:
        si=win32process.STARTUPINFO()
        si.lpDesktop="winsta0\\"+name
        si.dwFlags=subprocess.STARTF_USESTDHANDLES
        output=msvcrt.get_osfhandle(f.fileno())
        input_handle=msvcrt.get_osfhandle(empty.fileno())
        for h in (input_handle,output):
            os.set_handle_inheritable(h, True)
        si.hStdOutput=si.hStdError=output
        si.hStdInput=input_handle
        env=dict(os.environ,NVLAB_NATIVE_CHECK='1',SDL_VIDEODRIVER='windows')
        exe=str(root/'bin/labs.exe')
        proc,thread,process_id,_=win32process.CreateProcess(exe,subprocess.list2cmdline([exe,*args]),
            None,None,True,subprocess.CREATE_NO_WINDOW|0x400,
            env,str(root),si)
        thread.Close()
        try:
            for _ in range(50):
                if win32event.WaitForSingleObject(proc,80)==0:break
                u.EnumDesktopWindows(desktop,inspect,0)
                if found:break
            if found and label=='launch':
                time.sleep(.30)
                u.PostMessageW(found[0],0x10,0,0) # 只关闭测试自己创建的窗口
            if win32event.WaitForSingleObject(proc,30000 if label=='smoke' else 2500)!=0:
                win32process.TerminateProcess(proc,1)
                raise TimeoutError(label)
            code=win32process.GetExitCodeProcess(proc)
        finally:
            proc.Close()
    text=log.read_text('utf8',errors='replace')
    print(text,end='')
    if code or not found or ('SDL video: windows' not in text and label=='smoke'):
        raise RuntimeError(f"Native {label}: exit {code}, private window={bool(found)}")
    print("[PASS] Verified private desktop window / "+label)

try:
    run(["7"],"launch")
    run(["--smoke","build/native"],"smoke")
finally:
    u.CloseDesktop(desktop)
