# SuperPing

**SuperPing** is an ICMP ping tool for **Windows, macOS and Linux** with CSV logging, sub-second intervals and
a heuristic **outage analysis**. It comes as a desktop app (`SuperPing` / `superping-gui`) and a command-line
version (`superping`), both in C++17 with no runtime to install.

© 2026 Richard Reeves. **Beta 0.05** (versions go up by 0.01 per release).

![SuperPing main window, dark mode](docs/gui-main-dark.png)

## Features

- ICMP echo to a host name or IPv4 address. You set the **interval**, **packet size** and **timeout**, then press **Start**/**Stop**.
- The interval defaults to **1 s**. The dropdown also offers **0.5, 0.25, 0.1 and 0.05 s** (up to 20 pings/s). Probes overlap, so a
  fast interval keeps its pace even when the timeout is longer than the interval.
- A **live latency graph** covers the last 90 s, with timeouts and outages shaded red and a dashed average line.
- **Session stats** show sent, received, loss %, min / avg / max / jitter (ms) and elapsed time.
- A **scrolling ping log** has timestamps and tints timeout rows red. A **status bar** sits at the bottom.
- **Log to file** appends every result to a CSV file. The path box starts out as the folder `Documents/superping`, and each run then writes a new auto-named file, `superping-gui-YYYYMMDD-HHMMSS.csv` (local time), in that folder. To use one fixed file instead, type or browse to a file name (anything other than the old default `ping.csv`). After a run the box shows the file that run wrote. **File > Open CSV** (and the Open CSV button next to the path) opens the current run's log file in the system's default program on Windows, macOS and Linux. The command is disabled, with a tooltip, until a log file exists.
- **File > Advanced Options** (and the Advanced… button) is the union of every ping option the Windows, Linux and macOS CLIs support: count and deadline, stop after the first reply, Don't Fragment, TTL, TOS, reverse DNS, numeric output, Unix timestamps, source address, interface, and IPv4/IPv6. Settings are saved. Options the engine cannot honour (source address, interface, IPv6, and CLI-only quiet/verbose/outstanding) stay visible but greyed, with a tooltip explaining why.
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
  credit in Explorer > Properties > Details: © 2026 Richard Reeves, version Beta 0.05.

| Outage Analysis | About | Light mode |
|---|---|---|
| ![](docs/gui-analysis-dark.png) | ![](docs/gui-about.png) | ![](docs/gui-main-light.png) |

*The analysis screenshot uses the synthetic sample week from `tests/sample_data.hpp`, not real outages.*

## Command line

The CLI uses each operating system's native `ping` flags, chosen at compile time. SuperPing extras (`--log`, `--analyze`, `--interval`, `--min-outage`, `--color`, `--no-color`, `--dashboard`, `--no-dashboard`, `--ascii`) are long options on every platform.

```
superping <host> [native ping flags] [--log [file.csv|folder]] [--interval SEC]
superping --analyze file.csv [--min-outage N]
```

| | Windows (`ping.exe`) | Linux (iputils) | macOS (BSD ping) |
|---|---|---|---|
| Count | `-n count` (default **4**) | `-c count` (default: until Ctrl+C) | `-c count` (default: until Ctrl+C) |
| Until stopped | `-t` | (default) | (default) |
| Interval | `--interval SEC` | `-i SEC` | `-i SEC` |
| Size | `-l bytes` (default 32) | `-s bytes` (default 56) | `-s bytes` (default 56) |
| Reply timeout | `-w ms` (default 4000) | `-W sec` (default 1) | `-W ms` (default 1000) |
| Deadline | — | `-w sec` | `-t sec` |
| TTL | `-i TTL` | `-t TTL` | `-m TTL` |
| Don't fragment | `-f` | — | `-D` |
| Quiet | — | `-q` | `-q` |
| Other supported | `-a` (reverse DNS), `-v TOS`, `-4` | `-D` (timestamps), `-O` (outstanding), `-n`, `-v`, `-4`, `-V` | `-o` (stop after one reply), `-n`, `-v`, `-4` |
| IPv6 | `-6` errors (IPv4 only) | `-6` errors | `-6` errors |

### Live dashboard

**The live graph appears only on continuous pings**: Windows `superping host -t`, or Linux/macOS `superping host` with no `-c count`.
Counted and one-shot runs (Windows default 4 echoes or `-n N`; Linux/macOS `-c N`; macOS `-o`; a Linux `-w` / macOS `-t` deadline) print the plain
ping-style reply lines and the final summary, like the system `ping`.

On a continuous run, an interactive terminal draws the same two panels as the GUI, redrawn in place four times a second:

- **Live latency**: a rolling ~90 s chart (Unicode block characters, y-axis in ms, x-axis `-90 s` ... `now`) with a dashed average line, a green latency area (good pings are green everywhere) and red bands where probes timed out.
- **Session stats**: SENT, RECEIVED (green), LOSS % (green with no loss, yellow below 5 %, red from 5 %), MIN, AVG, MAX, JITTER (ms) and ELAPSED.

It adapts to the terminal size (a compact two-line stats view on small terminals) and follows resizes. Ctrl+C restores the cursor, leaves the last frame on screen and prints the usual ping summary. Piped output, `-q`, `TERM=dumb` and consoles without ANSI support get the plain ping lines instead.

| Option | Effect |
|---|---|
| `--no-dashboard` | plain ping lines, also on continuous pings |
| `--dashboard` | draw the live graph even when stdout is not a terminal (continuous pings only; ignored on counted runs) |
| `--no-color`, `--color never` | no colors (the `NO_COLOR` variable is honored too) |
| `--ascii` | plain ASCII instead of block/box characters (chosen automatically when the locale is not UTF-8) |

On Windows the CLI turns on virtual-terminal processing (`ENABLE_VIRTUAL_TERMINAL_PROCESSING`) and falls back to plain lines when the console refuses. Windows `ping.exe` sends 4 echoes by default, so use `-t` for a continuous dashboard there.

Unsupported native flags (record/source route, flood, preload, pattern, source address, and similar) print a clear error and exit. Reply and summary lines follow that OS's usual `ping` wording.

```
# Windows
C:\> superping 8.8.8.8 -n 4 -l 32
Pinging 8.8.8.8 with 32 bytes of data:
Reply from 8.8.8.8: bytes=32 time=16ms TTL=117
...
Ping statistics for 8.8.8.8:
    Packets: Sent = 4, Received = 4, Lost = 0 (0% loss),

# Linux / macOS
$ superping 8.8.8.8 -c 4 --log ping.csv
PING 8.8.8.8 (8.8.8.8) 56(84) bytes of data.
64 bytes from 8.8.8.8: icmp_seq=1 ttl=117 time=16.2 ms
...
--- 8.8.8.8 ping statistics ---
4 packets transmitted, 4 received, 0% packet loss, time 3005ms
```

The exit code is 0 when at least one reply came back, 1 when none did (or no ICMP access), and 2 for bad usage.

The desktop app also takes a few options: `superping-gui [host] [--start] [--theme dark|light] [--analyze file.csv]
[--open analysis|about] [--version]`.

## CSV log file names

Both the CLI and the desktop app name automatic logs the same way, using one shared function in the core library:

```
superping-cli-YYYYMMDD-HHMMSS.csv    CLI, bare --log (or --log <folder>)
superping-gui-YYYYMMDD-HHMMSS.csv    desktop app, when the path box holds a folder
```

The timestamp is local time, taken when the run starts.

- **CLI**: `--log` is optional. Without it nothing is logged. A bare `--log` (last on the line, or followed by another
  `--option`) writes the auto-named file in the current folder. `--log <folder>` writes it in that folder.
  `--log <file.csv>` uses that file exactly as given and appends to it.
- **Desktop app**: logging happens only while **Log to file** is checked. The default folder is `Documents/superping`.
  Each Start creates a new `superping-gui-...csv` there. If the path box names a specific file, that file is used as given.
  **Open CSV** opens the file written by the current (or last) run.

## Safety rate limit

Against any **public** (globally routable) target, SuperPing never sends more than **1 ping per second**. The limit is
enforced in the shared core engine after DNS resolution, so the CLI and the desktop app both follow it and no flag
bypasses it. A faster interval (for example Linux/macOS `-i 0.2` or `--interval 0.1`) is raised to 1 s and SuperPing
prints a one-line notice that says the limit prevents DoS/DDoS attacks on public hosts (the desktop app shows the
same notice in its status bar). Only private, loopback, link-local and CGNAT addresses may be pinged faster: IPv4 10/8,
172.16/12, 192.168/16, 127/8, 169.254/16, 100.64/10, and IPv6 ::1, fc00::/7, fe80::/10. The desktop app shows the
limit in Advanced Options and puts a notice in the status bar when it clamps.

Private targets are never held to 1 ping/s: any interval from **0.01 s** up works, in the CLI (`--interval 0.2`; on
Windows a fractional `-i 0.2` is read as the interval too, because a TTL is always a whole number) and in the desktop
app (dropdown: 1, 0.5, 0.25, 0.2, 0.1, 0.05, 0.02, 0.01 s). An interval below 0.01 s is raised to 0.01 s and a notice
says why. Both the CLI header and the desktop app's rate label show the interval actually in use.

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

Beta 0.05 supports IPv4 only.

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
src/      core library + CLI: icmp_{windows,posix,common}.cpp, engine (scheduler), stats, dashboard (CLI live chart + stats panel), csvlog, analysis, ping_options (GUI Advanced mapping), cli
gui/      wxWidgets app: main_frame, advanced_dialog, analysis_frame, widgets (graph, tables, tiles), theme, app (About)
tests/    doctest unit tests (CSV parsing, analysis heuristics, CLI, engine) + synthetic sample week
tools/    make_icon.py (app icon), make_sample_log.cpp (writes the sample week as CSV)
```

## License

MIT, © 2026 Richard Reeves. See [LICENSE](LICENSE).
