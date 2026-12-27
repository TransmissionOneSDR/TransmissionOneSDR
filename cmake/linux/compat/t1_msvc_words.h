/* Linux: the Microsoft keywords used by WDSP's and our headers. Force-included where needed. */
#pragma once
#define T1_DECLSPEC_dllexport
#define T1_DECLSPEC_dllimport
#define T1_DECLSPEC_align(n) __attribute__((aligned(n)))
#define __declspec(x) T1_DECLSPEC_##x
#define __stdcall
#define __cdecl
#define __forceinline inline __attribute__((always_inline))
