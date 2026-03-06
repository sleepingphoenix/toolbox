#include "ac/double_array_aho_corasick.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <queue>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

class ClassicAhoCorasick {
public:
    bool Build(const std::vector<std::string>& patterns) {
        patterns_ = patterns;
        nodes_.clear();
        nodes_.emplace_back();
        transition_count_ = 0;

        for (std::size_t pattern_id = 0; pattern_id < patterns.size(); ++pattern_id) {
            const std::string& pattern = patterns[pattern_id];
            if (pattern.empty()) {
                return false;
            }
            int node = 0;
            for (unsigned char byte : pattern) {
                const std::uint16_t code = static_cast<std::uint16_t>(byte) + 1U;
                auto it = nodes_[node].children.find(code);
                if (it == nodes_[node].children.end()) {
                    const int new_node = static_cast<int>(nodes_.size());
                    nodes_[node].children.emplace(code, new_node);
                    nodes_.emplace_back();
                    node = new_node;
                    ++transition_count_;
                } else {
                    node = it->second;
                }
            }
            nodes_[node].outputs.push_back(static_cast<std::uint32_t>(pattern_id));
        }

        std::queue<int> q;
        for (const auto& [code, child] : nodes_[0].children) {
            (void)code;
            nodes_[child].fail = 0;
            nodes_[child].output_link = 0;
            q.push(child);
        }

        while (!q.empty()) {
            const int state = q.front();
            q.pop();

            for (const auto& [code, child] : nodes_[state].children) {
                q.push(child);
                int fallback = nodes_[state].fail;
                while (fallback != 0 && nodes_[fallback].children.find(code) == nodes_[fallback].children.end()) {
                    fallback = nodes_[fallback].fail;
                }

                const auto it = nodes_[fallback].children.find(code);
                if (it != nodes_[fallback].children.end() && it->second != child) {
                    nodes_[child].fail = it->second;
                } else {
                    nodes_[child].fail = 0;
                }

                const int f = nodes_[child].fail;
                if (!nodes_[f].outputs.empty()) {
                    nodes_[child].output_link = f;
                } else {
                    nodes_[child].output_link = nodes_[f].output_link;
                }
            }
        }
        return true;
    }

    std::size_t FindCount(std::string_view text) const {
        std::size_t count = 0;
        int state = 0;
        for (unsigned char byte : text) {
            const std::uint16_t code = static_cast<std::uint16_t>(byte) + 1U;
            while (state != 0 && nodes_[state].children.find(code) == nodes_[state].children.end()) {
                state = nodes_[state].fail;
            }

            const auto it = nodes_[state].children.find(code);
            if (it != nodes_[state].children.end()) {
                state = it->second;
            } else {
                state = 0;
            }

            count += nodes_[state].outputs.size();
            int out = nodes_[state].output_link;
            while (out != 0) {
                count += nodes_[out].outputs.size();
                out = nodes_[out].output_link;
            }
        }
        return count;
    }

    std::size_t StateCount() const { return nodes_.size(); }
    std::size_t TransitionCount() const { return transition_count_; }

private:
    struct Node {
        std::unordered_map<std::uint16_t, int> children;
        std::vector<std::uint32_t> outputs;
        int fail = 0;
        int output_link = 0;
    };

    std::vector<Node> nodes_;
    std::vector<std::string> patterns_;
    std::size_t transition_count_ = 0;
};

std::vector<std::string> GeneratePatterns(
    std::size_t count,
    int min_len,
    int max_len,
    int alphabet_size,
    std::mt19937_64* rng) {
    std::uniform_int_distribution<int> len_dist(min_len, max_len);
    std::uniform_int_distribution<int> ch_dist(0, alphabet_size - 1);
    std::vector<std::string> patterns;
    patterns.reserve(count);

    for (std::size_t i = 0; i < count; ++i) {
        const int len = len_dist(*rng);
        std::string pattern;
        pattern.reserve(static_cast<std::size_t>(len));
        for (int j = 0; j < len; ++j) {
            pattern.push_back(static_cast<char>('a' + ch_dist(*rng)));
        }
        patterns.push_back(std::move(pattern));
    }
    return patterns;
}

std::string GenerateText(
    std::size_t bytes,
    int alphabet_size,
    const std::vector<std::string>& patterns,
    std::size_t injection_interval,
    std::mt19937_64* rng) {
    std::uniform_int_distribution<int> ch_dist(0, alphabet_size - 1);
    std::uniform_int_distribution<std::size_t> pat_dist(0, patterns.size() - 1);

    std::string text(bytes, 'a');
    for (std::size_t i = 0; i < bytes; ++i) {
        text[i] = static_cast<char>('a' + ch_dist(*rng));
    }

    for (std::size_t pos = 0; pos < bytes; pos += injection_interval) {
        const std::string& pat = patterns[pat_dist(*rng)];
        if (pos + pat.size() <= text.size()) {
            std::copy(pat.begin(), pat.end(), text.begin() + static_cast<std::ptrdiff_t>(pos));
        }
    }
    return text;
}

template <typename Fn>
double MeasureMs(Fn&& fn, int rounds) {
    using Clock = std::chrono::steady_clock;
    double total_ms = 0.0;
    for (int i = 0; i < rounds; ++i) {
        const auto begin = Clock::now();
        fn();
        const auto end = Clock::now();
        total_ms += std::chrono::duration<double, std::milli>(end - begin).count();
    }
    return total_ms / static_cast<double>(rounds);
}

struct Workload {
    std::string name;
    std::size_t pattern_count;
    std::size_t text_bytes;
    int min_len;
    int max_len;
    int alphabet_size;
    std::size_t injection_interval;
};

}  // namespace

int main() {
    std::mt19937_64 rng(20260306ULL);
    const std::vector<Workload> workloads = {
        {"W1-medium", 30000, 8U * 1024U * 1024U, 4, 12, 26, 2048},
        {"W2-large", 80000, 16U * 1024U * 1024U, 4, 16, 26, 1024},
    };

    std::cout << "Double-Array Trie AC Benchmark\n";
    std::cout << "Compiler: C++20, recommended Release (-O3)\n\n";
    std::cout << std::left << std::setw(12) << "Workload"
              << std::setw(12) << "Impl"
              << std::setw(12) << "Build(ms)"
              << std::setw(14) << "Query(ms)"
              << std::setw(16) << "Throughput"
              << std::setw(14) << "States"
              << std::setw(14) << "Transitions"
              << std::setw(14) << "Matches"
              << '\n';

    std::cout << std::string(94, '-') << '\n';

    for (const auto& w : workloads) {
        const auto patterns = GeneratePatterns(
            w.pattern_count, w.min_len, w.max_len, w.alphabet_size, &rng);
        const auto text = GenerateText(
            w.text_bytes, w.alphabet_size, patterns, w.injection_interval, &rng);

        ac::DoubleArrayAhoCorasick dat_ac;
        std::size_t dat_matches = 0;

        std::string build_error;
        const double dat_build_ms = MeasureMs([&]() {
            if (!dat_ac.Build(patterns, &build_error)) {
                throw std::runtime_error("DAT build failed: " + build_error);
            }
        }, 3);

        const double dat_query_ms = MeasureMs([&]() {
            dat_matches = dat_ac.FindAll(text).size();
        }, 5);
        const double dat_throughput_mb_s =
            (static_cast<double>(w.text_bytes) / (1024.0 * 1024.0)) / (dat_query_ms / 1000.0);

        std::cout << std::left << std::setw(12) << w.name
                  << std::setw(12) << "DAT-AC"
                  << std::setw(12) << std::fixed << std::setprecision(2) << dat_build_ms
                  << std::setw(14) << dat_query_ms
                  << std::setw(16) << (std::to_string(static_cast<int>(dat_throughput_mb_s)) + " MB/s")
                  << std::setw(14) << dat_ac.StateCount()
                  << std::setw(14) << dat_ac.TransitionCount()
                  << std::setw(14) << dat_matches
                  << '\n';

        ClassicAhoCorasick classic_ac;
        std::size_t classic_matches = 0;
        const double classic_build_ms = MeasureMs([&]() {
            if (!classic_ac.Build(patterns)) {
                throw std::runtime_error("Classic AC build failed.");
            }
        }, 3);

        const double classic_query_ms = MeasureMs([&]() {
            classic_matches = classic_ac.FindCount(text);
        }, 5);
        const double classic_throughput_mb_s =
            (static_cast<double>(w.text_bytes) / (1024.0 * 1024.0)) / (classic_query_ms / 1000.0);

        std::cout << std::left << std::setw(12) << ""
                  << std::setw(12) << "ClassicAC"
                  << std::setw(12) << std::fixed << std::setprecision(2) << classic_build_ms
                  << std::setw(14) << classic_query_ms
                  << std::setw(16) << (std::to_string(static_cast<int>(classic_throughput_mb_s)) + " MB/s")
                  << std::setw(14) << classic_ac.StateCount()
                  << std::setw(14) << classic_ac.TransitionCount()
                  << std::setw(14) << classic_matches
                  << '\n';

        if (dat_matches != classic_matches) {
            std::cerr << "\n[WARN] Match count mismatch in " << w.name
                      << ": DAT=" << dat_matches << ", Classic=" << classic_matches << '\n';
        }
    }

    return 0;
}

