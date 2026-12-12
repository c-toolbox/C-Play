// Stand-in for the MSVC header <CodeAnalysis/warnings.h>, which SGCT includes on Windows to
// silence code analysis warnings around third-party headers. MinGW (MSYS2, tools/windows) has no
// such header; GCC ignores the "#pragma warning" lines that use this macro.
#pragma once
#define ALL_CODE_ANALYSIS_WARNINGS
