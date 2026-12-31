/* SPDX-License-Identifier: GPL-2.0-only */
/* A pretend Windows for tools/test_buttons.c: only the calls that tools/winpe/buttons.c makes. One thread; time is "t". */
#ifndef HOST_WINDOWS_H
#define HOST_WINDOWS_H
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef int BOOL; typedef uint8_t BYTE; typedef uint16_t WORD; typedef uint32_t DWORD, ULONG, DEVINST, COLORREF; typedef int32_t LONG;
typedef uint64_t ULONGLONG, WPARAM; typedef int64_t LPARAM, LRESULT;
typedef void *HANDLE, *HWND, *HDC, *HBRUSH, *HFONT, *HGDIOBJ, *HINSTANCE;
typedef unsigned UINT;
typedef struct { DWORD a; WORD b, c; BYTE d[8]; } GUID;
typedef struct { HANDLE hEvent; } OVERLAPPED;
typedef struct { LONG left, top, right, bottom; } RECT;
typedef struct { int unused; } PAINTSTRUCT;
typedef struct { float eM11, eM12, eM21, eM22, eDx, eDy; } XFORM;
typedef struct { UINT message; } MSG;
#define CALLBACK
#define WINAPI
typedef LRESULT (*WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef DWORD (*THREAD)(void *);
typedef struct { WNDPROC lpfnWndProc; const char *lpszClassName; HINSTANCE hInstance; } WNDCLASSA;
enum { FALSE, TRUE };
enum { WM_PAINT = 15, WM_ERASEBKGND = 20, WM_TIMER = 275 };
enum { SM_CXSCREEN, SM_CYSCREEN, FW_BOLD = 700, GM_ADVANCED = 2, TRANSPARENT = 1, SW_SHOW = 5 };
enum { WS_POPUP = 1, WS_EX_TOPMOST = 1, WS_EX_TOOLWINDOW = 2, GENERIC_READ = 1, FILE_SHARE_READ = 1, FILE_SHARE_WRITE = 2, OPEN_EXISTING = 3, FILE_FLAG_OVERLAPPED = 1 };
#define INVALID_HANDLE_VALUE ((HANDLE)-1)
#define HKEY_LOCAL_MACHINE 0
#define RRF_RT_REG_BINARY 8
#define RRF_RT_REG_DWORD 16
#define RRF_RT_ANY 0xFFFF
#define RGB(r, g, b) ((COLORREF)((r) | (g) << 8 | (b) << 16))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define _strnicmp strncasecmp
int strncasecmp(const char *, const char *, size_t);
char *CharLowerA(char *);
HANDLE CreateFileA(const char *, DWORD, DWORD, void *, DWORD, DWORD, HANDLE);
BOOL ReadFile(HANDLE, void *, DWORD, DWORD *, OVERLAPPED *);
BOOL GetOverlappedResult(HANDLE, OVERLAPPED *, DWORD *, BOOL);
HANDLE CreateThread(void *, size_t, THREAD, void *, DWORD, DWORD *);
void Sleep(DWORD), PostQuitMessage(int);
BOOL TerminateProcess(HANDLE, UINT);
BOOL GetMessageA(MSG *, HWND, UINT, UINT), InvalidateRect(HWND, const RECT *, BOOL), GetClientRect(HWND, RECT *);
LRESULT DispatchMessageA(const MSG *);
LONG RegGetValueA(int, const char *, const char *, DWORD, DWORD *, void *, DWORD *);
typedef struct { LONG cx, cy; } SIZE;
BOOL TextOutA(HDC, int, int, const char *, int), GetTextExtentPoint32A(HDC, const char *, int, SIZE *), SetWorldTransform(HDC, const XFORM *);
HFONT CreateFontA(int, int, int, int, int, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, const char *);
void RegisterClassA(const WNDCLASSA *);
int GetSystemMetrics(int);
#define CreateEventA(a, b, c, d) ((HANDLE)1)
#define CancelIo(f) ((void)0)
#define CloseHandle(h) ((void)0)
#define GetLastError() 5u
#define GetCurrentProcess() NULL
#define GetModuleHandleA(n) NULL
#define CreateWindowExA(...) ((HWND)1)
#define ShowWindow(w, s) ((void)0)
#define SetTimer(w, id, ms, f) ((void)0)
#define DefWindowProcA(w, m, a, b) ((void)(w), (void)(a), (void)(b), 0)
#define BeginPaint(w, ps) ((void)(ps), (HDC)1)
#define EndPaint(w, ps) ((void)(ps))
#define CreateSolidBrush(c) ((HBRUSH)(uintptr_t)(c))
#define FillRect(dc, r, b) ((void)(b))
#define DeleteObject(o) ((void)(o))
static inline HGDIOBJ SelectObject(HDC dc, HGDIOBJ o) { (void)dc; return o; }
#define CreateCompatibleDC(dc) (dc)
#define DeleteDC(dc) ((void)0)
#define SetGraphicsMode(dc, m) ((void)0)
#define SetBkMode(dc, m) ((void)0)
#define SetTextColor(dc, c) ((void)0)
#endif
