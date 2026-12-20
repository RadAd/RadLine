#pragma once
// RadLine's version: the version resources of RadLine.dll and RadLineInject.exe use it, and the installer
// takes its version from RadLine.dll. Change the numbers in both lines together.
//
// For a beta, the text version ends in " beta" and RADLINE_PRERELEASE is 1, which marks the files as
// prerelease and makes the installer say beta; the GitHub release is then a prerelease. For a release,
// drop " beta" and set RADLINE_PRERELEASE to 0.
#define RADLINE_VERSION         0,3,0,0
#define RADLINE_VERSION_STRING  "0.3.0.0 beta"
#define RADLINE_PRERELEASE      1

#if RADLINE_PRERELEASE
#define RADLINE_FILEFLAGS_PRERELEASE 0x2L   // VS_FF_PRERELEASE
#else
#define RADLINE_FILEFLAGS_PRERELEASE 0x0L
#endif
