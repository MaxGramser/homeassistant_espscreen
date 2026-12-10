#pragma once
// SD_GLOBAL: a global of the component's headers that has a constructor or a destructor (a string, a vector, a function,
// a model), defined in one compilation unit and declared in every other.
//
// Every header of the component lands in main.cpp, and the parts that grew too large for one Xtensa literal pool have
// their own unit (page_receiver.cpp says why). As `inline` variables, such globals made every unit that includes
// runtime_tiles.h carry its own guarded start-up code for all of them: about 3.5 KB a unit, seven times over on the CYD,
// 25 KB in all (measured 2026-12-09, docs/open-issues/cyd-flash-at-96-percent.md). Now the unit that defines them is the
// one that includes the headers without SD_GLOBALS_ELSEWHERE: main.cpp on a screen and on the host render, the adapter
// in the editor's preview, the test itself in a test of tests/*.cpp. Every other unit of the component says
// `#define SD_GLOBALS_ELSEWHERE` before its first include, and only declares them. A unit that forgets it fails to link
// with "multiple definition"; tests/test_sd_global.py holds both rules.
//
// A global whose value is constant needs none of this: `inline constexpr`, or a plain type with a constant initialiser,
// costs no start-up code. SD_INIT keeps an initialiser in the defining unit alone.
#ifdef SD_GLOBALS_ELSEWHERE
#define SD_GLOBAL extern
#define SD_INIT(...)
#else
#define SD_GLOBAL
#define SD_INIT(...) __VA_ARGS__
#endif
