/*
 * mini_win.h - the handful of Win32 declarations RE4MeleeAnytime needs.
 *
 * The project is built freestanding (no CRT, no Windows SDK) so it can be
 * compiled with a bare clang + lld toolchain. Only documented, stable Win32
 * APIs from kernel32/user32 are declared here.
 */
#pragma once

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef signed char        s8;
typedef short              s16;
typedef int                s32;
typedef unsigned int       uptr;   /* 32-bit target only */
typedef unsigned short     wchar;

#define WINAPI __stdcall
#define NULL ((void*)0)
#define TRUE 1
#define FALSE 0

typedef int            BOOL;
typedef u32            DWORD;
typedef void*          HANDLE;
typedef void*          HMODULE;
typedef void*          HWND;
typedef const wchar*   LPCWSTR;
typedef wchar*         LPWSTR;
typedef const char*    LPCSTR;
typedef void*          FARPROC;

#define DLL_PROCESS_ATTACH 1
#define DLL_PROCESS_DETACH 0

#define PAGE_NOACCESS          0x01
#define PAGE_READONLY          0x02
#define PAGE_READWRITE         0x04
#define PAGE_WRITECOPY         0x08
#define PAGE_EXECUTE           0x10
#define PAGE_EXECUTE_READ      0x20
#define PAGE_EXECUTE_READWRITE 0x40
#define PAGE_EXECUTE_WRITECOPY 0x80
#define PAGE_GUARD             0x100
#define MEM_COMMIT             0x1000

#define GENERIC_WRITE          0x40000000
#define FILE_SHARE_READ        0x1
#define FILE_SHARE_WRITE       0x2
#define CREATE_ALWAYS          2
#define OPEN_ALWAYS            4
#define FILE_ATTRIBUTE_NORMAL  0x80
#define FILE_END               2
#define INVALID_HANDLE_VALUE   ((HANDLE)(uptr)-1)

#define LOAD_LIBRARY_SEARCH_SYSTEM32 0x00000800

typedef struct {
    void*  BaseAddress;
    void*  AllocationBase;
    DWORD  AllocationProtect;
    uptr   RegionSize;
    DWORD  State;
    DWORD  Protect;
    DWORD  Type;
} MEMORY_BASIC_INFORMATION;

typedef struct {
    u16 wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds;
} SYSTEMTIME;

/* freestanding CRT replacements (crt.c) */
void* memset(void*, int, unsigned int);
void* memcpy(void*, const void*, unsigned int);
int   memcmp(const void*, const void*, unsigned int);

/* kernel32 */
__declspec(dllimport) HMODULE WINAPI GetModuleHandleW(LPCWSTR);
__declspec(dllimport) DWORD   WINAPI GetModuleFileNameW(HMODULE, LPWSTR, DWORD);
__declspec(dllimport) HMODULE WINAPI LoadLibraryW(LPCWSTR);
__declspec(dllimport) HMODULE WINAPI LoadLibraryExW(LPCWSTR, HANDLE, DWORD);
__declspec(dllimport) FARPROC WINAPI GetProcAddress(HMODULE, LPCSTR);
__declspec(dllimport) BOOL    WINAPI DisableThreadLibraryCalls(HMODULE);
__declspec(dllimport) BOOL    WINAPI VirtualProtect(void*, uptr, DWORD, DWORD*);
__declspec(dllimport) uptr    WINAPI VirtualQuery(const void*, MEMORY_BASIC_INFORMATION*, uptr);
__declspec(dllimport) BOOL    WINAPI FlushInstructionCache(HANDLE, const void*, uptr);
__declspec(dllimport) HANDLE  WINAPI GetCurrentProcess(void);
__declspec(dllimport) DWORD   WINAPI GetCurrentProcessId(void);
__declspec(dllimport) DWORD   WINAPI GetTickCount(void);
__declspec(dllimport) void    WINAPI GetLocalTime(SYSTEMTIME*);
__declspec(dllimport) HANDLE  WINAPI CreateFileW(LPCWSTR, DWORD, DWORD, void*, DWORD, DWORD, HANDLE);
__declspec(dllimport) BOOL    WINAPI WriteFile(HANDLE, const void*, DWORD, DWORD*, void*);
__declspec(dllimport) BOOL    WINAPI FlushFileBuffers(HANDLE);
__declspec(dllimport) DWORD   WINAPI SetFilePointer(HANDLE, s32, s32*, DWORD);
__declspec(dllimport) BOOL    WINAPI CloseHandle(HANDLE);
__declspec(dllimport) DWORD   WINAPI GetPrivateProfileStringW(LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, DWORD, LPCWSTR);
__declspec(dllimport) DWORD   WINAPI GetSystemDirectoryW(LPWSTR, DWORD);
__declspec(dllimport) DWORD   WINAPI GetFileAttributesW(LPCWSTR);
__declspec(dllimport) void    WINAPI OutputDebugStringA(LPCSTR);

/* user32 */
__declspec(dllimport) short   WINAPI GetAsyncKeyState(int);
__declspec(dllimport) HWND    WINAPI GetForegroundWindow(void);
__declspec(dllimport) DWORD   WINAPI GetWindowThreadProcessId(HWND, DWORD*);
__declspec(dllimport) int     __cdecl wsprintfA(char*, const char*, ...);
