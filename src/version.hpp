// SuperPing version and credits. The version number comes from CMake (SUPERPING_VERSION, e.g. "0.01");
// it goes up by 0.01 per release.
#pragma once

#ifndef SUPERPING_VERSION
#define SUPERPING_VERSION "0.01"
#endif

namespace sp {
inline constexpr const char* APP_NAME = "SuperPing";
inline constexpr const char* VERSION_NUMBER = SUPERPING_VERSION;
inline constexpr const char* VERSION_LABEL = "Beta " SUPERPING_VERSION;          // "Beta 0.01"
inline constexpr const char* AUTHOR = "Richard Reeves";
inline constexpr const char* COPYRIGHT = "\xC2\xA9 2026 Richard Reeves";          // UTF-8 (c) sign
inline constexpr const char* COPYRIGHT_ASCII = "(c) 2026 Richard Reeves";
inline constexpr const char* TAGLINE =
    "Cross-platform ICMP ping tool for Windows, macOS, and Linux. Logging and sub-second "
    "intervals, with GUI and CLI versions.";
}  // namespace sp
