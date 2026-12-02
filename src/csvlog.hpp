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

std::FILE* open_utf8(const std::string& path, const char* mode);

}  // namespace sp
