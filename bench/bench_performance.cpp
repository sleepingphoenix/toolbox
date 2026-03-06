/// @file bench_performance.cpp
/// Performance benchmarks for the Double-Array Trie Aho-Corasick automaton.
///
/// Metrics reported:
///   - Build time (ms)
///   - Memory usage (KB / MB)
///   - Search throughput (MB/s)
///   - Comparison: COMPACT vs SPEED mode
///   - Comparison: AC vs naive brute-force

#include "dat_ac/aho_corasick.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <random>
#include <string>
#include <vector>

using Clock = std::chrono::high_resolution_clock;

// ── Helpers ──────────────────────────────────────────────────────────────

static double elapsed_ms(Clock::time_point t0, Clock::time_point t1) {
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
}

static std::string random_string(std::mt19937& rng, int len, int alphabet = 26) {
    std::uniform_int_distribution<int> dist(0, alphabet - 1);
    std::string s(len, ' ');
    for (auto& c : s) c = 'a' + dist(rng);
    return s;
}

static std::vector<std::string>
random_patterns(std::mt19937& rng, int count, int min_len, int max_len,
                int alphabet = 26) {
    std::uniform_int_distribution<int> len_dist(min_len, max_len);
    std::vector<std::string> pats;
    pats.reserve(count);
    for (int i = 0; i < count; ++i)
        pats.push_back(random_string(rng, len_dist(rng), alphabet));
    return pats;
}

static size_t naive_search_count(const std::vector<std::string>& patterns,
                                 std::string_view text) {
    size_t count = 0;
    for (auto& p : patterns) {
        size_t pos = 0;
        while ((pos = text.find(p, pos)) != std::string_view::npos) {
            ++count;
            ++pos;
        }
    }
    return count;
}

struct BenchResult {
    double build_ms;
    double search_ms;
    double throughput_mbs;
    size_t match_count;
    size_t memory_kb;
    size_t states;
};

static BenchResult run_bench(const std::vector<std::string>& patterns,
                             std::string_view text,
                             dat_ac::BuildMode mode,
                             int search_iters = 3) {
    BenchResult r{};

    auto t0 = Clock::now();
    dat_ac::AhoCorasick ac;
    ac.build(patterns, mode);
    auto t1 = Clock::now();
    r.build_ms = elapsed_ms(t0, t1);
    r.memory_kb = ac.memory_usage() / 1024;
    r.states = ac.state_count();

    // Warm up
    ac.search(text);

    double best_ms = 1e18;
    size_t match_count = 0;
    for (int i = 0; i < search_iters; ++i) {
        auto s0 = Clock::now();
        size_t cnt = 0;
        ac.search(text, [&](const dat_ac::MatchResult&) { ++cnt; });
        auto s1 = Clock::now();
        double ms = elapsed_ms(s0, s1);
        if (ms < best_ms) best_ms = ms;
        match_count = cnt;
    }

    r.search_ms = best_ms;
    r.match_count = match_count;
    double text_mb = static_cast<double>(text.size()) / (1024.0 * 1024.0);
    r.throughput_mbs = text_mb / (best_ms / 1000.0);

    return r;
}

static void print_header(const char* title) {
    std::cout << "\n╔════════════════════════════════════════════════════════════════╗\n"
              << "║  " << std::left << std::setw(62) << title << "║\n"
              << "╠════════════════════════════════════════════════════════════════╣\n";
}

static void print_row(const char* label, const BenchResult& r, const char* mode) {
    std::cout << "║  " << std::left << std::setw(18) << label
              << std::setw(8) << mode
              << "Build: " << std::right << std::setw(8) << std::fixed << std::setprecision(2) << r.build_ms << " ms  "
              << "Search: " << std::setw(8) << r.search_ms << " ms  "
              << std::setw(8) << r.throughput_mbs << " MB/s"
              << "  ║\n";
}

static void print_detail(const BenchResult& r) {
    std::cout << "║    States: " << std::left << std::setw(10) << r.states
              << "Memory: " << std::setw(8) << r.memory_kb << " KB"
              << "  Matches: " << std::setw(10) << r.match_count
              << "          ║\n";
}

static void print_footer() {
    std::cout << "╚════════════════════════════════════════════════════════════════╝\n";
}

// ── Benchmark scenarios ──────────────────────────────────────────────────

static void bench_varying_pattern_count() {
    print_header("Benchmark 1: Varying Pattern Count (text=1MB, plen=5-15)");

    std::mt19937 rng(123);
    std::string text = random_string(rng, 1 * 1024 * 1024, 4);

    for (int n : {10, 100, 1000, 5000, 10000}) {
        auto pats = random_patterns(rng, n, 5, 15, 4);
        std::string label = std::to_string(n) + " patterns";

        auto rc = run_bench(pats, text, dat_ac::BuildMode::COMPACT);
        auto rs = run_bench(pats, text, dat_ac::BuildMode::SPEED);

        print_row(label.c_str(), rc, "COMPACT");
        print_detail(rc);
        print_row(label.c_str(), rs, "SPEED");
        print_detail(rs);
        std::cout << "║                                                                ║\n";
    }
    print_footer();
}

static void bench_varying_text_size() {
    print_header("Benchmark 2: Varying Text Size (100 patterns, plen=5-10)");

    std::mt19937 rng(456);
    auto pats = random_patterns(rng, 100, 5, 10, 4);

    for (int mb : {1, 2, 4, 8, 16}) {
        std::string text = random_string(rng, mb * 1024 * 1024, 4);
        std::string label = std::to_string(mb) + " MB text";

        auto rs = run_bench(pats, text, dat_ac::BuildMode::SPEED);

        print_row(label.c_str(), rs, "SPEED");
        print_detail(rs);
    }
    print_footer();
}

static void bench_varying_alphabet() {
    print_header("Benchmark 3: Varying Alphabet Size (100 pats, 1MB text)");

    std::mt19937 rng(789);
    for (int alpha : {2, 4, 10, 26, 52, 128, 256}) {
        auto pats = random_patterns(rng, 100, 5, 10, alpha);
        std::string text = random_string(rng, 1 * 1024 * 1024, alpha);
        std::string label = "alpha=" + std::to_string(alpha);

        auto rc = run_bench(pats, text, dat_ac::BuildMode::COMPACT);
        auto rs = run_bench(pats, text, dat_ac::BuildMode::SPEED);

        print_row(label.c_str(), rc, "COMPACT");
        print_row(label.c_str(), rs, "SPEED");
    }
    print_footer();
}

static void bench_vs_naive() {
    print_header("Benchmark 4: AC vs Naive Brute-Force (100 pats, plen=5-10)");

    std::mt19937 rng(321);
    auto pats = random_patterns(rng, 100, 5, 10, 4);

    for (int kb : {64, 256, 1024}) {
        std::string text = random_string(rng, kb * 1024, 4);
        std::string label = std::to_string(kb) + " KB text";

        // AC (SPEED)
        auto rs = run_bench(pats, text, dat_ac::BuildMode::SPEED);

        // Naive
        auto t0 = Clock::now();
        size_t naive_count = naive_search_count(pats, text);
        auto t1 = Clock::now();
        double naive_ms = elapsed_ms(t0, t1);
        double text_mb = static_cast<double>(text.size()) / (1024.0 * 1024.0);
        double naive_mbs = text_mb / (naive_ms / 1000.0);

        std::cout << "║  " << std::left << std::setw(18) << label
                  << "AC-SPEED  Search: " << std::right << std::setw(8) << std::fixed << std::setprecision(2) << rs.search_ms
                  << " ms  " << std::setw(8) << rs.throughput_mbs << " MB/s"
                  << "              ║\n";
        std::cout << "║  " << std::left << std::setw(18) << ""
                  << "Naive     Search: " << std::right << std::setw(8) << naive_ms
                  << " ms  " << std::setw(8) << naive_mbs << " MB/s"
                  << "              ║\n";
        double speedup = naive_ms / std::max(rs.search_ms, 0.001);
        std::cout << "║  " << std::left << std::setw(18) << ""
                  << "Speedup: " << std::setw(6) << std::setprecision(1) << speedup << "x"
                  << "  (matches: AC=" << rs.match_count << " naive=" << naive_count << ")"
                  << std::string(std::max(0, 18 - static_cast<int>(std::to_string(rs.match_count).size()) - static_cast<int>(std::to_string(naive_count).size())), ' ')
                  << "║\n";
        std::cout << "║                                                                ║\n";
    }
    print_footer();
}

static void bench_build_time_scaling() {
    print_header("Benchmark 5: Build Time Scaling");

    std::mt19937 rng(555);
    for (int n : {100, 500, 1000, 5000, 10000, 50000}) {
        auto pats = random_patterns(rng, n, 5, 15, 26);

        auto t0 = Clock::now();
        dat_ac::AhoCorasick ac_c;
        ac_c.build(pats, dat_ac::BuildMode::COMPACT);
        auto t1 = Clock::now();
        double compact_ms = elapsed_ms(t0, t1);
        size_t compact_mem = ac_c.memory_usage() / 1024;
        size_t compact_states = ac_c.state_count();

        ac_c.clear();

        auto t2 = Clock::now();
        dat_ac::AhoCorasick ac_s;
        ac_s.build(pats, dat_ac::BuildMode::SPEED);
        auto t3 = Clock::now();
        double speed_ms = elapsed_ms(t2, t3);
        size_t speed_mem = ac_s.memory_usage() / 1024;

        std::cout << "║  " << std::right << std::setw(6) << n << " patterns"
                  << "  COMPACT build: " << std::setw(8) << std::fixed << std::setprecision(2) << compact_ms << " ms"
                  << "  mem: " << std::setw(7) << compact_mem << " KB"
                  << "  states: " << std::setw(7) << compact_states
                  << "  ║\n";
        std::cout << "║  " << std::setw(6) << "" << "         "
                  << "  SPEED   build: " << std::setw(8) << speed_ms << " ms"
                  << "  mem: " << std::setw(7) << speed_mem / 1024 << " MB"
                  << "                      ║\n";
    }
    print_footer();
}

static void bench_serialization() {
    print_header("Benchmark 6: Serialization / Deserialization");

    std::mt19937 rng(777);
    auto pats = random_patterns(rng, 1000, 5, 15, 26);

    for (auto mode : {dat_ac::BuildMode::COMPACT, dat_ac::BuildMode::SPEED}) {
        const char* mode_str = mode == dat_ac::BuildMode::COMPACT ? "COMPACT" : "SPEED";
        dat_ac::AhoCorasick ac;
        ac.build(pats, mode);

        // Save
        auto t0 = Clock::now();
        ac.save("/tmp/dat_ac_bench.bin");
        auto t1 = Clock::now();
        double save_ms = elapsed_ms(t0, t1);

        // Load
        dat_ac::AhoCorasick ac2;
        auto t2 = Clock::now();
        ac2.load("/tmp/dat_ac_bench.bin");
        auto t3 = Clock::now();
        double load_ms = elapsed_ms(t2, t3);

        std::cout << "║  " << std::left << std::setw(10) << mode_str
                  << "Save: " << std::right << std::setw(8) << std::fixed << std::setprecision(2) << save_ms << " ms"
                  << "  Load: " << std::setw(8) << load_ms << " ms"
                  << "  Mem: " << std::setw(7) << ac.memory_usage() / 1024 << " KB"
                  << "          ║\n";
    }
    print_footer();
}

// ── Main ──────────────────────────────────────────────────────────────────

int main() {
    std::cout << "═══════════════════════════════════════════════════════════════════\n"
              << "  DAT-AC Performance Benchmark Suite\n"
              << "═══════════════════════════════════════════════════════════════════\n";

    bench_varying_pattern_count();
    bench_varying_text_size();
    bench_varying_alphabet();
    bench_vs_naive();
    bench_build_time_scaling();
    bench_serialization();

    std::cout << "\nAll benchmarks complete.\n";
    return 0;
}
