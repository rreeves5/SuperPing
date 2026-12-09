// CSV ping log: written by the CLI (--log) and GUI ("Log to file"), read back by the outage analysis.
//   timestamp,epoch_ms,seq,host,ip,status,bytes,ttl,latency_ms
//   2026-12-01 14:22:06.120,1764616926120,1201,8.8.8.8,8.8.8.8,timeout,0,0,
// The reader is header-driven and tolerant: columns may be in any order, only a time column (epoch_ms or
// timestamp) and a status column (status, or an empty latency meaning lost) are required.
#pragma once
#include <cstdio>
#include <string>
#include <vector>

#include "sample.hpp"

namespace sp {

std::string csv_header();
std::string csv_row(const Sample& s);

class CsvWriter {
public:
    CsvWriter() = default;
    ~CsvWriter() { close(); }
    CsvWriter(const CsvWriter&) = delete;
    CsvWriter& operator=(const CsvWriter&) = delete;
    // Opens for append; writes the header when the file is new or empty.
    bool open(const std::string& path, std::string& err);
    void write(const Sample& s);
    void close();
    bool is_open() const { return f_ != nullptr; }
    const std::string& path() const { return path_; }

private:
    std::FILE* f_ = nullptr;
    std::string path_;
    int unflushed_ = 0;
};

struct CsvReadResult {
    std::vector<Sample> samples;
    long skipped_lines = 0;
    std::string error;        // non-empty when nothing could be read
};

CsvReadResult parse_csv(const std::string& text);
CsvReadResult read_csv_file(const std::string& path);

// Splits one CSV line (RFC 4180 quotes supported).
std::vector<std::string> split_csv_line(const std::string& line);

// ---- log file names: superping-<cli|gui>-YYYYMMDD-HHMMSS.csv (local time) ----
enum class LogSource { Cli, Gui };
const char* log_source_name(LogSource s);   // "cli" / "gui"

// "superping-cli-20261209-043000.csv" for the given wall-clock time (local time).
std::string default_log_filename(LogSource source, std::int64_t t_ms);

// True for a name this function generated: superping-cli-... or superping-gui-... (either source).
bool is_default_log_filename(const std::string& filename);

// Works out the CSV log file to write for one run:
//   requested empty            -> <default_dir>/superping-<source>-<stamp>.csv
//   requested is a directory   -> <that directory>/superping-<source>-<stamp>.csv
//   requested is a file path   -> used exactly as given (explicit path)
// A directory is a path that exists and is a directory, or that ends with a path separator.
std::string resolve_log_path(const std::string& requested, LogSource source, const std::string& default_dir,
                             std::int64_t t_ms);

// The directory part of a path ("" when there is none). Accepts / and \ separators.
std::string log_path_dir(const std::string& path);
// The file-name part of a path.
std::string log_path_name(const std::string& path);

// GUI "Log to file": the folder auto-named logs go to. The path box holds a folder, or the file written by an
// earlier run (superping-gui-*.csv) or the old default (ping.csv); all of those mean "auto-name in this folder".
// default_dir is used when the box is empty or has no folder part.
std::string gui_log_folder(const std::string& box_path, const std::string& default_dir);
// True when the GUI path box asks for auto-named files rather than one explicit file.
bool gui_log_is_auto(const std::string& box_path);

std::FILE* open_utf8(const std::string& path, const char* mode);

}  // namespace sp
