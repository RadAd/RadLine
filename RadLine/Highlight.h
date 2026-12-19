#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

// Syntax highlighting for the RadReadConsole line editor (RADLINE=2), see RadSetHighlight

// Colours a cmd.exe command line: fills attributes[0..length) for line[0..length)
void HighlightCommandLine(_In_reads_(length) LPCWSTR line, _In_ DWORD length, _Inout_updates_(length) WORD* attributes, _In_ WORD defaultAttribute);

// Forget which commands were found: call before each line is read, as PATH or the current directory may have changed
void ResetHighlightCache();
