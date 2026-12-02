# SuperPing

**SuperPing** is an ICMP ping tool for **Windows, macOS and Linux** with CSV logging, sub-second intervals and
a heuristic **outage analysis**. It comes as a desktop app (`SuperPing` / `superping-gui`) and a command-line
version (`superping`), both in C++17 with no runtime to install.

© 2026 Richard Reeves. **Beta 0.01** (versions go up by 0.01 per release).

![SuperPing main window, dark mode](docs/gui-main-dark.png)

## Features

- ICMP echo to a host name or IPv4 address. You set the **interval**, **packet size** and **timeout**, then press **Start**/**Stop**.
- The interval defaults to **1 s**. The dropdown also offers **0.5, 0.25, 0.1 and 0.05 s** (up to 20 pings/s). Probes overlap, so a
  fast interval keeps its pace even when the timeout is longer than the interval.
- A **live latency graph** covers the last 90 s, with timeouts and outages shaded red and a dashed average line.
- **Session stats** show sent, received, loss %, min / avg / max / jitter (ms) and elapsed time.
- A **scrolling ping log** has timestamps and tints timeout rows red. A **status bar** sits at the bottom.
- **Log to file** appends every result to a CSV file you choose.
- The menus are **File / Edit / View / Analysis / Help**. The theme is **dark by default**, with a **Dark / Light** switch on the toolbar and under View.
- **Analysis > Outage Analysis** opens a separate window that analyzes the current session or a CSV log
  you load:
  - **outage detection**: 2 or more lost packets in a row by default, adjustable from 1 to 10; single drops are counted separately
  - **outage timeline**, an **hour-of-day × weekday heatmap**, and an **outage list** with start time, duration, packets lost and notes
  - **Findings**:
    - clustering by time of day and weekday ("Outages cluster weekdays 6–8 PM")
    - median and longest duration
    - recurring cadence ("Recurring ~every 4 h")
    - outages that repeat at the same time every day
    - whether weekdays or weekends are worse
    - short blips versus outages longer than a minute
    - total downtime and availability
  - a Range filter (all data, 24 h, 7 days, 30 days), Copy Report and Export Report
- **Help > About** shows SuperPing, the version and "by Richard Reeves". The Windows `.exe` files carry the same
  credit in Explorer > Properties > Details: © 2026 Richard Reeves, version Beta 0.01.

| Outage Analysis | About | Light mode |
|---|---|---|
| ![](docs/gui-analysis-dark.png) | ![](docs/gui-about.png) | ![](docs/gui-main-light.png) |

*The analysis screenshot uses the synthetic sample week from `tests/sample_data.hpp`, not real outages.*

## Command line

```
superping <host> [-i interval] [-s size] [-t timeout] [-c count] [--log file.csv]
superping --analyze file.csv [--min-outage N]

  -i, --interval SEC   seconds between pings (default 1; 0.5, 0.25, 0.1, 0.05 for sub-second)
  -s, --size BYTES     payload size (default 32)
  -t, --timeout MS     reply timeout in milliseconds (default 1000)
  -c, --count N        stop after N pings (default: until Ctrl+C)
  -q, --quiet          print only the summary
      --log FILE       append every result to a CSV log
      --analyze FILE   heuristic outage analysis of a CSV log (no pinging)
      --min-outage N   lost packets in a row that count as an outage (default 2)
      --color WHEN     auto | always | never
  -V, --version / -h, --help
```

```
$ superping 8.8.8.8 --log ping.csv
SuperPing Beta 0.01
© 2026 Richard Reeves

Pinging 8.8.8.8 with 32 bytes of data
Interval: 1 s (default)  Logging to ping.csv
Use -i 0.25 (or 0.1, 0.05) for sub-second intervals

14:02:01 reply from 8.8.8.8: bytes=32 time=16.2 ms ttl=117
14:02:09 request timed out
...
--- 8.8.8.8 ping statistics ---
200 packets transmitted, 198 received, 2 lost (1.0% loss)
rtt min/avg/max/jitter = 12.1 / 18.3 / 54.8 / 3.2 ms
log written to ping.csv
```

The exit code is 0 when at least one reply came back, 1 when none did (or no ICMP access), and 2 for bad usage.

The desktop app also takes a few options: `superping-gui [host] [--start] [--theme dark|light] [--analyze file.csv]
[--open analysis|about] [--version]`.

## CSV log format

```
timestamp,epoch_ms,seq,host,ip,status,bytes,ttl,latency_ms
2026-12-01 14:22:06.120,1796152926120,1201,8.8.8.8,8.8.8.8,timeout,0,0,
2026-12-01 14:22:07.120,1796152927120,1202,8.8.8.8,8.8.8.8,reply,32,117,15.834
```

`timestamp` is local time and `epoch_ms` is UTC milliseconds. `status` is one of `reply`, `timeout`, `unreachable` or `error`.
Logs are appended to, so one file can hold many sessions. The reader finds columns by their header names, so it
accepts them in any order. It also handles CRLF line endings and a BOM, reads a log that has only `timestamp` or
only `epoch_ms`, and skips bad lines.

## How ICMP is sent (and permissions)

| OS | Mechanism | Admin/root needed? |
|---|---|---|
| Windows | `IcmpSendEcho` (iphlpapi) | No |
| macOS | unprivileged `SOCK_DGRAM` ICMP socket | No |
| Linux | unprivileged `SOCK_DGRAM` ICMP socket, falling back to `SOCK_RAW` | No, if `net.ipv4.ping_group_range` includes your group (default on Ubuntu, Fedora and most current distros). Otherwise run `sudo sysctl -w net.ipv4.ping_group_range="0 2147483647"` or `sudo setcap cap_net_raw+ep superping` |

Beta 0.01 supports IPv4 only.

## Build

You need CMake 3.16+ and a C++17 compiler: MSVC 2019+, GCC 9+ or Clang 10+. The GUI uses wxWidgets, and with
`-DSUPERPING_WX_FETCH=ON` CMake downloads **wxWidgets 3.3.4** and links it statically. That version is needed for
native dark mode on Windows.

```sh
# CLI + tests
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure

# + desktop app (static wxWidgets 3.3.4)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DSUPERPING_BUILD_GUI=ON -DSUPERPING_WX_FETCH=ON
cmake --build build --parallel
```

- **Linux:** install `libgtk-3-dev libjpeg-dev libpng-dev zlib1g-dev` first. With `-DSUPERPING_WX_FETCH=OFF` the build
  uses an installed wxWidgets (`libwxgtk3.2-dev` works too). In that case the in-app theme still restyles SuperPing's
  own drawing, but native controls follow the system theme.
- **Windows (Visual Studio):** `cmake -S . -B build -A x64 -DSUPERPING_BUILD_GUI=ON -DSUPERPING_WX_FETCH=ON`, then
  `cmake --build build --config Release`.
- **Windows from Linux (mingw-w64, POSIX threads):**
  `cmake -S . -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake -DCMAKE_BUILD_TYPE=Release -DSUPERPING_BUILD_GUI=ON -DSUPERPING_WX_FETCH=ON`.
  The resulting `.exe` files are fully static and need no DLLs beyond what Windows ships.
- **macOS:** `cmake -S . -B build -DSUPERPING_BUILD_GUI=ON -DSUPERPING_WX_FETCH=ON "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64"`
  builds `SuperPing.app`.

CI (`.github/workflows/ci.yml`) builds and tests the CLI and builds the GUI on Linux, macOS and Windows.

## Layout

```
src/      core library + CLI: icmp_{windows,posix,common}.cpp, engine (scheduler), stats, csvlog, analysis, cli
gui/      wxWidgets app: main_frame, analysis_frame, widgets (graph, tables, tiles), theme, app (About)
tests/    doctest unit tests (CSV parsing, analysis heuristics, CLI, engine) + synthetic sample week
tools/    make_icon.py (app icon), make_sample_log.cpp (writes the sample week as CSV)
```

## License

MIT, © 2026 Richard Reeves. See [LICENSE](LICENSE).
