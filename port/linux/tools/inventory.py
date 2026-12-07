#!/usr/bin/env python3
#!/usr/bin/env python3
"""The Linux port's inventory (docs/linux-port.md#inventory): Windows-only constructs in src/, per category and per
folder, found by name in the code with comments taken out. A count is of occurrences, a guide to where the work is,
not a proof: a name in a header counts in every file that spells it, not in every unit that includes it.

usage: inventory.py [--files]   (--files: one row per file instead of the totals)
"""
import collections, os, re, sys

root = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", ".."))
CATS = collections.OrderedDict([
    ("windows.h", r'#\s*include\s*[<"](windows|winbase|winuser|winreg|mmsystem|shlobj|shellapi|objbase|tchar|io|direct|process|conio|commctrl|winsock2?)\.h[>"]'),
    ("win32 window/msg", r'\b(CreateWindow(Ex)?[AW]?|RegisterClass(Ex)?[AW]?|DefWindowProc[AW]?|PeekMessage[AW]?|GetMessage[AW]?|DispatchMessage[AW]?|TranslateMessage|PostMessage[AW]?|SendMessage[AW]?|ShowWindow|UpdateWindow|SetWindowPos|GetClientRect|GetWindowRect|AdjustWindowRect(Ex)?|ShowCursor|SetCursor(Pos)?|GetCursorPos|ClipCursor|GetSystemMetrics|MessageBox[AW]?|WM_[A-Z]+|HWND|HINSTANCE|LRESULT|WPARAM|LPARAM|SetFocus|GetForegroundWindow|ScreenToClient|ClientToScreen|ImmAssociateContext|PostQuitMessage|LoadIcon[AW]?|LoadCursor[AW]?|DestroyWindow|SetWindowText[AW]?|FindWindow[AW]?|GetAsyncKeyState|GetKeyState|MapVirtualKey[AW]?|VK_[A-Z0-9_]+)\b'),
    ("registry", r'\b(Reg(Open|Create|Query|Set|Close|Delete|Enum)[A-Za-z]*|HKEY(_[A-Z_]+)?)\b'),
    ("win32 files/paths", r'\b(CreateFile[AW]?|ReadFile|WriteFile|CloseHandle|SetFilePointer|GetFileSize|FindFirstFile[AW]?|FindNextFile[AW]?|FindClose|SHGetFolderPath[AW]?|SHGetSpecialFolderPath[AW]?|GetModuleFileName[AW]?|CreateDirectory[AW]?|SetCurrentDirectory[AW]?|GetCurrentDirectory[AW]?|DeleteFile[AW]?|GetFileAttributes[AW]?|GetLogicalDrive[A-Za-z]*|GetDriveType[AW]?|GetVolumeInformation[AW]?|GetDiskFreeSpace[A-Za-z]*|_mkdir|_chdir|_getcwd|_findfirst|_findnext|_access|WIN32_FIND_DATA[AW]?|MAX_PATH|OVERLAPPED|GetOverlappedResult|FlushFileBuffers|CopyFile[AW]?|MoveFile[AW]?)\b'),
    ("threads/sync", r'\b(CreateThread|_beginthread(ex)?|ExitThread|TerminateThread|ResumeThread|SuspendThread|SetThreadPriority|GetCurrentThread(Id)?|(Initialize|Enter|Leave|Delete|TryEnter)CriticalSection|CRITICAL_SECTION|CreateSemaphore[AW]?|ReleaseSemaphore|CreateEvent[AW]?|SetEvent|ResetEvent|WaitForSingleObject|WaitForMultipleObjects|CreateMutex[AW]?|ReleaseMutex|Sleep|InterlockedIncrement|InterlockedDecrement|InterlockedExchange)\b'),
    ("timers", r'\b(timeGetTime|timeBeginPeriod|timeEndPeriod|QueryPerformanceCounter|QueryPerformanceFrequency|GetTickCount|LARGE_INTEGER|GetSystemTime|GetLocalTime|SYSTEMTIME|FILETIME|SystemTimeToFileTime)\b'),
    ("DirectInput", r'\b(IDirectInput[A-Za-z0-9]*|DirectInput8Create|LPDIRECTINPUT[A-Z0-9]*|DIDEVICE[A-Z]*|DIJOYSTATE2?|DIK_[A-Z0-9_]+|DIPROP[A-Z_]*|DIMOUSESTATE2?|DIDEVICEINSTANCE[AW]?|DIERR_[A-Z_]+|DI_[A-Z_]+|DISCL_[A-Z_]+|c_dfDI[A-Za-z0-9]+|GUID_[A-Za-z]+|DIDATAFORMAT|DIEFFECT|IDirectInputEffect)\b'),
    ("DirectSound/EAX", r'\b(IDirectSound[A-Za-z0-9]*|DirectSound(Create|Enumerate)[A-Za-z0-9]*|LPDIRECTSOUND[A-Z0-9]*|DSBUFFERDESC|DSBCAPS[A-Z_]*|DSBPLAY_[A-Z]+|DSBSTATUS_[A-Z]+|DSCAPS[A-Z_]*|DSSCL_[A-Z]+|DS3D[A-Z_]*|DSERR_[A-Z_]+|DSBPOSITIONNOTIFY|WAVEFORMATEX(TENSIBLE)?|EAX[A-Za-z0-9_]*|IKsPropertySet|DSPROPSETID[A-Za-z_]*)\b'),
    ("movies (DirectShow/QT/WMF)", r'\b(QTML[A-Za-z]*|InitializeQTML|TerminateQTML|EnterMovies|ExitMovies|NewMovie[A-Za-z]*|StartMovie|StopMovie|MoviesTask|DisposeMovie|IsMovieDone|GetMovieBox|SetMovieGWorld|SetMovieBox|CreatePortAssociation|DestroyPortAssociation|NativePathNameToFSSpec|OpenMovieFile|CloseMovieFile|GoToBeginningOfMovie|SetMovieVolume|Movie|GWorldPtr|IWMReader[A-Za-z]*|IWMSyncReader|WMCreate[A-Za-z]*|IWMHeaderInfo|INSSBuffer|WM_SF_[A-Z]+|IWMOutputMediaProps|WM_MEDIA_TYPE|IGraphBuilder[A-Za-z]*|IMediaControl|IMediaEvent(Ex)?|IVideoWindow|IMediaSeeking|IBasicAudio|CLSID_FilterGraph|EC_COMPLETE|EC_USERABORT)\b'),
    ("Direct3D 9 / RW D3D9", r'\b(IDirect3D[A-Za-z0-9]*|LPDIRECT3D[A-Z0-9]*|D3D[A-Z0-9]*_[A-Z0-9_]+|D3DFMT_[A-Z0-9_]+|D3DRS_[A-Z0-9_]+|D3DTS_[A-Z0-9_]+|D3DX[A-Za-z0-9_]*|D3DCAPS9|D3DMATRIX|D3DVIEWPORT9|D3DLIGHT9|D3DCOLOR[A-Za-z_]*|D3DPRESENT_PARAMETERS|D3DVERTEXELEMENT9|D3DDECL[A-Z_]*|_?RwD3D9[A-Za-z0-9_]*|_?rwD3D9[A-Za-z0-9_]*|RxD3D9[A-Za-z0-9_]*|_rxD3D9[A-Za-z0-9_]*|Direct3DCreate9|LPD3DX[A-Z0-9]*)\b'),
    ("__asm", r'\b(__asm|_asm)\b'),
    ("SEH", r'\b(__try|__except|__finally|__leave|GetExceptionCode|EXCEPTION_[A-Z_]+)\b'),
    ("MSVC-isms", r'\b(__declspec|__stdcall|__cdecl|__fastcall|__thiscall|__int64|__int32|__int16|__int8|__forceinline|_alloca|_stricmp|_strnicmp|_strcmpi|_snprintf|_vsnprintf|_itoa|_ltoa|_finite|_isnan|_ftol|_controlfp|_control87|_strupr|_strlwr|_strdup|_splitpath|_makepath|_fullpath|MoveMemory|ZeroMemory|CopyMemory|FillMemory|__noop|__assume|_rotl|_rotr|_byteswap_[a-z]+|__debugbreak|IsDebuggerPresent|OutputDebugString[AW]?)\b|#\s*pragma\s+(comment|warning|optimize|intrinsic|function|code_seg|data_seg|bss_seg|const_seg|init_seg|section|auto_inline|inline_depth|inline_recursion)'),
    ("protection (SecuROM/HASP)", r'\b(SECUROM[A-Za-z0-9_]*|securom[A-Za-z0-9_]*|hasp[A-Za-z0-9_]*|HASP[A-Za-z0-9_]*|protCheck[A-Za-z0-9_]*|CDCheck[A-Za-z0-9_]*)\b'),
    ("other Win32 (COM/sys/GDI)", r'\b(CoInitialize(Ex)?|CoUninitialize|CoCreateInstance|IUnknown|HRESULT|SUCCEEDED|FAILED|GetProcAddress|LoadLibrary[AW]?|FreeLibrary|HMODULE|GlobalMemoryStatus(Ex)?|MEMORYSTATUS(EX)?|GetVersionEx[AW]?|OSVERSIONINFO[AW]?|GetSystemInfo|SYSTEM_INFO|HDC|GetDC|ReleaseDC|HBITMAP|HFONT|HBRUSH|GetUserDefaultLangID|GetSystemDefaultLangID|GetLastError|FormatMessage[AW]?|VirtualAlloc|VirtualFree|VirtualProtect|HeapAlloc|HeapFree|GetProcessHeap|SetUnhandledExceptionFilter|IsProcessorFeaturePresent|ChangeDisplaySettings[AW]?|EnumDisplaySettings[AW]?|DEVMODE[AW]?|ShellExecute[AW]?|WinExec|CreateProcess[AW]?|GetEnvironmentVariable[AW]?|lstrcpy[AW]?|lstrlen[AW]?|wsprintf[AW]?|MultiByteToWideChar|WideCharToMultiByte)\b'),
])
RX = {k: re.compile(v) for k, v in CATS.items()}
comment = re.compile(r'//[^\n]*|/\*.*?\*/', re.S)

per_file = {}
for base in ("src/Game", "src/RenderWare"):
    for folder, _, names in os.walk(os.path.join(root, base)):
        for name in names:
            if not name.endswith((".cpp", ".c", ".h", ".inl", ".hpp")):
                continue
            path = os.path.join(folder, name)
            text = open(path, errors="replace").read()
            code = comment.sub(" ", text)
            counts = collections.Counter()
            for k, rx in RX.items():
                n = len(rx.findall(code))
                if n:
                    counts[k] = n
            per_file[os.path.relpath(path, root)] = counts

def group(rel):
    parts = rel.split("/")
    return "/".join(parts[1:4]) if parts[1] == "RenderWare" and len(parts) > 4 else "/".join(parts[1:3]) if len(parts) > 3 else parts[1]

if "--files" in sys.argv:
    for rel, c in sorted(per_file.items()):
        if c:
            print(rel + "\t" + ", ".join(f"{k} {v}" for k, v in c.items()))
    sys.exit()

totals = collections.Counter(); files_with = collections.Counter()
groups = collections.defaultdict(collections.Counter); gfiles = collections.defaultdict(set)
for rel, c in per_file.items():
    for k, v in c.items():
        totals[k] += v; files_with[k] += 1
        groups[group(rel)][k] += v; gfiles[group(rel)].add(rel)
print(f"files scanned: {len(per_file)}; files with any: {sum(1 for c in per_file.values() if c)}")
print("category\tfiles\toccurrences")
for k in CATS:
    print(f"{k}\t{files_with[k]}\t{totals[k]}")
print()
short = {k: k.split()[0][:10] for k in CATS}
print("group\tfiles\t" + "\t".join(short[k] for k in CATS))
for g in sorted(groups):
    print(g + "\t" + str(len(gfiles[g])) + "\t" + "\t".join(str(groups[g][k]) for k in CATS))
