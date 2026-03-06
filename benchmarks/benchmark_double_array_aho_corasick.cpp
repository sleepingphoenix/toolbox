#include "datac/double_array_aho_corasick.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using datac::BuildOptions;
using datac::DoubleArrayAhoCorasick;
using datac::Match;

struct Scenario {
    std::string name;
    std::size_t pattern_count = 0;
    int min_length = 0;
    int max_length = 0;
    int alphabet_size = 0;
    std::size_t text_size = 0;
    std::uint32_t seed = 0;
};

struct BenchmarkResult {
    double build_ms = 0.0;
    double scan_ms = 0.0;
    double throughput_mib_per_s = 0.0;
    std::size_t matches = 0;
    datac::AutomatonStats stats;
};

std::vector<std::string> GeneratePatterns(const Scenario& scenario) {
    std::mt19937 rng(scenario.seed);
    std::uniform_int_distribution<int> length_dist(scenario.min_length, scenario.max_length);
    std::uniform_int_distribution<int> byte_dist(0, scenario.alphabet_size - 1);

    std::vector<std::string> patterns;
    patterns.reserve(scenario.pattern_count);
    for (std::size_t i = 0; i < scenario.pattern_count; ++i) {
        const int length = length_dist(rng);
        std::string pattern;
        pattern.reserve(static_cast<std::size_t>(length));

        if (i % 7 == 0) {
            const int shared = std::max(1, length / 2);
            for (int j = 0; j < shared; ++j) {
                pattern.push_back(static_cast<char>('a' + (j % scenario.alphabet_size)));
            }
            for (int j = shared; j < length; ++j) {
                pattern.push_back(static_cast<char>('a' + byte_dist(rng)));
            }
        } else {
            for (int j = 0; j < length; ++j) {
                pattern.push_back(static_cast<char>('a' + byte_dist(rng)));
            }
        }
        patterns.push_back(std::move(pattern));
    }
    return patterns;
}

std::string GenerateText(const Scenario& scenario) {
    std::mt19937 rng(scenario.seed + 99U);
    std::uniform_int_distribution<int> byte_dist(0, scenario.alphabet_size - 1);

    std::string text;
    text.reserve(scenario.text_size);
    for (std::size_t i = 0; i < scenario.text_size; ++i) {
        text.push_back(static_cast<char>('a' + byte_dist(rng)));
    }
    return text;
}

template <typename Fn>
double MeasureMs(Fn&& fn, int rounds) {
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < rounds; ++i) {
        fn();
    }
    const auto end = std::chrono::steady_clock::now();
    const std::chrono::duration<double, std::milli> elapsed = end - start;
    return elapsed.count() / static_cast<double>(rounds);
}

BenchmarkResult RunScenario(const Scenario& scenario, bool dense) {
    BenchmarkResult result;
    const auto patterns = GeneratePatterns(scenario);
    const auto text = GenerateText(scenario);

    DoubleArrayAhoCorasick automaton;
    result.build_ms = MeasureMs(
        [&]() { automaton = DoubleArrayAhoCorasick::Build(patterns, BuildOptions{dense}); }, 1);

    volatile std::size_t sink = 0;
    result.scan_ms = MeasureMs(
        [&]() {
            std::size_t local_matches = 0;
            automaton.Scan(text, [&local_matches](const Match&) { ++local_matches; });
            sink += local_matches;
            result.matches = local_matches;
        },
        5);
    (void)sink;

    result.throughput_mib_per_s =
        (static_cast<double>(text.size()) / (1024.0 * 1024.0)) / (result.scan_ms / 1000.0);
    result.stats = automaton.stats();
    return result;
}

std::string FormatBytes(std::size_t bytes) {
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(2)
           << (static_cast<double>(bytes) / (1024.0 * 1024.0)) << " MiB";
    return stream.str();
}

void PrintResult(const Scenario& scenario,
                 const std::string& mode,
                 const BenchmarkResult& result) {
    std::cout << mode << " | "
              << "build=" << std::fixed << std::setprecision(2) << result.build_ms << " ms"
              << " | scan=" << result.scan_ms << " ms"
              << " | throughput=" << result.throughput_mib_per_s << " MiB/s"
              << " | matches=" << result.matches
              << " | states=" << result.stats.state_count
              << " | array=" << result.stats.array_size
              << " | core_mem="
              << FormatBytes(result.stats.base_bytes + result.stats.check_bytes +
                             result.stats.fail_bytes + result.stats.output_bytes)
              << " | dfa_mem=" << FormatBytes(result.stats.dfa_bytes)
              << '\n';
}

}  // namespace

int main() {
    const std::vector<Scenario> scenarios = {
        {"lowercase-small-alpha", 5000, 4, 16, 26, 8U * 1024U * 1024U, 1001U},
        {"shared-prefix-heavy", 10000, 5, 18, 6, 8U * 1024U * 1024U, 2002U},
        {"wider-alpha", 4000, 6, 20, 52, 8U * 1024U * 1024U, 3003U},
    };

    std::cout << "Double-array trie Aho-Corasick benchmark\n";
    std::cout << "Text size per scenario: 8 MiB, scan average over 5 rounds\n\n";

    for (const auto& scenario : scenarios) {
        std::cout << "Scenario: " << scenario.name << '\n';
        std::cout << "  patterns=" << scenario.pattern_count << ", length=[" << scenario.min_length
                  << ", " << scenario.max_length << "], alphabet=" << scenario.alphabet_size
                  << ", text=" << (scenario.text_size / (1024U * 1024U)) << " MiB\n";

        const auto dense = RunScenario(scenario, true);
        const auto sparse = RunScenario(scenario, false);

        PrintResult(scenario, "  dense ", dense);
        PrintResult(scenario, "  sparse", sparse);

        const double speedup =
            sparse.scan_ms > 0.0 ? sparse.scan_ms / std::max(0.000001, dense.scan_ms) : 0.0;
        std::cout << "  dense_speedup_vs_sparse=" << std::fixed << std::setprecision(2) << speedup
                  << "x\n\n";
    }

    return 0;
}
