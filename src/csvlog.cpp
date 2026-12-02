#include "csvlog.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#include "timeutil.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace sp {

std::FILE* open_utf8(const std::string& path, const char* mode) {
#ifdef _WIN32
    auto widen = [](const std::string& s) {
        int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
        std::wstring w(static_cast<size_t>(n > 0 ? n : 1), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
        if (!w.empty() && w.back() == L'\0') w.pop_back();
        return w;
    };
    return _wfopen(widen(path).c_str(), widen(mode).c_str());
#else
    return std::fopen(path.c_str(), mode);
#endif
}

static std::string quote(const std::string& s) {
    if (s.find_first_of(",\"\r\n") == std::string::npos) return s;
    std::string o = "\"";
    for (char c : s) {
        if (c == '"') o += '"';
        o += c;
    }
    return o + "\"";
}

std::string csv_header() { return "timestamp,epoch_ms,seq,host,ip,status,bytes,ttl,latency_ms"; }

std::string csv_row(const Sample& s) {
    char ms[8];
    std::snprintf(ms, sizeof ms, ".%03d", static_cast<int>(((s.t_ms % 1000) + 1000) % 1000));
    std::string o = fmt_datetime(s.t_ms) + ms + "," + std::to_string(s.t_ms) + "," + std::to_string(s.seq) + "," +
                    quote(s.host) + "," + quote(s.ip) + "," + status_name(s.status) + ",";
    if (s.status == Status::Reply) {
        char lat[32];
        std::snprintf(lat, sizeof lat, "%.3f", s.rtt_ms);
        o += std::to_string(s.bytes) + "," + std::to_string(s.ttl) + "," + lat;
    } else {
        o += "0,0,";
    }
    return o;
}

bool CsvWriter::open(const std::string& path, std::string& err) {
    close();
    f_ = open_utf8(path, "ab");
    if (!f_) {
        err = "cannot open log file '" + path + "': " + std::strerror(errno);
        return false;
    }
    path_ = path;
    std::fseek(f_, 0, SEEK_END);
    if (std::ftell(f_) == 0) {
        std::string h = csv_header() + "\n";
        std::fwrite(h.data(), 1, h.size(), f_);
        std::fflush(f_);
    }
    return true;
}

void CsvWriter::write(const Sample& s) {
    if (!f_) return;
    std::string r = csv_row(s) + "\n";
    std::fwrite(r.data(), 1, r.size(), f_);
    // Flush about once a second at any interval so a crash loses little.
    if (++unflushed_ >= 20 || s.status != Status::Reply) {
        std::fflush(f_);
        unflushed_ = 0;
    }
}

void CsvWriter::close() {
    if (f_) {
        std::fflush(f_);
        std::fclose(f_);
        f_ = nullptr;
    }
    unflushed_ = 0;
}

std::vector<std::string> split_csv_line(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;
    bool inq = false;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (inq) {
            if (c == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') {
                    cur += '"';
                    ++i;
                } else {
                    inq = false;
                }
            } else {
                cur += c;
            }
        } else if (c == '"') {
            inq = true;
        } else if (c == ',') {
            out.push_back(cur);
            cur.clear();
        } else if (c != '\r') {
            cur += c;
        }
    }
    out.push_back(cur);
    return out;
}

static std::string lower_trim(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t')) ++b;
    s = s.substr(b);
    for (auto& c : s) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return s;
}

CsvReadResult parse_csv(const std::string& text) {
    CsvReadResult res;
    std::istringstream in(text);
    std::string line;
    int c_ts = -1, c_epoch = -1, c_seq = -1, c_host = -1, c_ip = -1, c_status = -1, c_bytes = -1, c_ttl = -1, c_lat = -1;
    bool have_header = false;
    long auto_seq = 0;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!have_header) {
            if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF) line = line.substr(3);  // BOM
            if (line.empty() || line[0] == '#') continue;
            auto cols = split_csv_line(line);
            for (int i = 0; i < static_cast<int>(cols.size()); ++i) {
                std::string h = lower_trim(cols[static_cast<size_t>(i)]);
                if (h == "timestamp" || h == "time" || h == "datetime") c_ts = i;
                else if (h == "epoch_ms" || h == "epoch") c_epoch = i;
                else if (h == "seq" || h == "sequence") c_seq = i;
                else if (h == "host") c_host = i;
                else if (h == "ip" || h == "address") c_ip = i;
                else if (h == "status" || h == "result") c_status = i;
                else if (h == "bytes" || h == "size") c_bytes = i;
                else if (h == "ttl") c_ttl = i;
                else if (h == "latency_ms" || h == "latency" || h == "rtt_ms" || h == "time_ms") c_lat = i;
            }
            if ((c_ts < 0 && c_epoch < 0) || (c_status < 0 && c_lat < 0)) {
                res.error = "not a SuperPing log: the header needs a timestamp/epoch_ms column and a status or latency_ms column";
                return res;
            }
            have_header = true;
            continue;
        }
        if (line.empty() || line[0] == '#') continue;
        auto cols = split_csv_line(line);
        auto col = [&](int i) -> std::string { return i >= 0 && i < static_cast<int>(cols.size()) ? cols[static_cast<size_t>(i)] : std::string(); };
        Sample s;
        bool ok = false;
        std::string e = col(c_epoch);
        if (!e.empty()) {
            char* end = nullptr;
            long long v = std::strtoll(e.c_str(), &end, 10);
            if (end && *end == '\0' && v > 0) {
                s.t_ms = v;
                ok = true;
            }
        }
        if (!ok && c_ts >= 0) {
            std::int64_t v = parse_local_datetime(col(c_ts));
            if (v >= 0) {
                s.t_ms = v;
                ok = true;
            }
        }
        if (!ok) {
            ++res.skipped_lines;
            continue;
        }
        std::string lat = col(c_lat);
        if (c_status >= 0) {
            if (!parse_status(lower_trim(col(c_status)), s.status)) {
                ++res.skipped_lines;
                continue;
            }
        } else {
            s.status = lat.empty() ? Status::Timeout : Status::Reply;
        }
        if (s.status == Status::Reply && !lat.empty()) s.rtt_ms = std::atof(lat.c_str());
        std::string sq = col(c_seq);
        s.seq = sq.empty() ? ++auto_seq : std::atol(sq.c_str());
        auto_seq = s.seq;
        s.host = col(c_host);
        s.ip = col(c_ip);
        s.bytes = std::atoi(col(c_bytes).c_str());
        s.ttl = std::atoi(col(c_ttl).c_str());
        res.samples.push_back(std::move(s));
    }
    if (!have_header) res.error = "the file is empty";
    // Logs appended from several sessions may interleave; analysis wants time order.
    std::stable_sort(res.samples.begin(), res.samples.end(),
                     [](const Sample& a, const Sample& b) { return a.t_ms < b.t_ms; });
    return res;
}

CsvReadResult read_csv_file(const std::string& path) {
    std::FILE* f = open_utf8(path, "rb");
    if (!f) {
        CsvReadResult r;
        r.error = "cannot open '" + path + "': " + std::strerror(errno);
        return r;
    }
    std::string text;
    char buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
    std::fclose(f);
    return parse_csv(text);
}

}  // namespace sp
