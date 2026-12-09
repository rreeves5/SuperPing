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
// Support appeal + donation links. One text, shown at the bottom of CLI --help and --version
// and in the desktop app's Help > About (where the links are clickable).
inline constexpr const char* SUPPORT_APPEAL =
    "SuperPing is free and built by one developer. If it's useful to you, please help support me "
    "so I can keep building it.";
inline constexpr const char* SUPPORT_LABEL = "Support SuperPing:";
inline constexpr const char* DONATION_CASHAPP_NAME = "Cash App";
inline constexpr const char* DONATION_CASHAPP_URL = "https://cash.app/$RichardReeves5";
inline constexpr const char* DONATION_X_NAME = "X";
inline constexpr const char* DONATION_X_URL = "https://x.com/rreeves5";
inline constexpr const char* SUPPORT_TEXT =
    "SuperPing is free and built by one developer. If it's useful to you, please help support me "
    "so I can keep building it.\n"
    "Support SuperPing:\n"
    "  Cash App: https://cash.app/$RichardReeves5\n"
    "  X:        https://x.com/rreeves5\n";
}  // namespace sp
