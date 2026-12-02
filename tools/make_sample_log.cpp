// Writes the synthetic sample week (tests/sample_data.hpp) as a SuperPing CSV log, for the ctest analysis smoke
// test and for GUI screenshots:   superping_sample_log out.csv [interval_s]
#include <cstdio>
#include <cstdlib>
#include <string>

#include "../tests/sample_data.hpp"
#include "csvlog.hpp"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: superping_sample_log out.csv [interval_s]\n");
        return 2;
    }
    double iv = argc > 2 ? std::atof(argv[2]) : 2.0;
    std::FILE* f = sp::open_utf8(argv[1], "wb");
    if (!f) return 1;
    std::string h = sp::csv_header() + "\n";
    std::fputs(h.c_str(), f);
    for (const auto& s : sp::testdata::sample_week(iv)) {
        std::string r = sp::csv_row(s) + "\n";
        std::fputs(r.c_str(), f);
    }
    std::fclose(f);
    return 0;
}
