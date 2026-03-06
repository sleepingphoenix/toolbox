#include "ac/double_array_aho_corasick.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace {

using ac::DoubleArrayAhoCorasick;

struct MatchKey {
    std::size_t pattern_id;
    std::size_t start;
    std::size_t end;

    bool operator==(const MatchKey& other) const {
        return std::tie(pattern_id, start, end) == std::tie(other.pattern_id, other.start, other.end);
    }
    bool operator<(const MatchKey& other) const {
        return std::tie(end, start, pattern_id) < std::tie(other.end, other.start, other.pattern_id);
    }
};

std::vector<MatchKey> Normalize(const std::vector<DoubleArrayAhoCorasick::Match>& matches) {
    std::vector<MatchKey> keys;
    keys.reserve(matches.size());
    for (const auto& match : matches) {
        keys.push_back(MatchKey{match.pattern_id, match.start, match.end});
    }
    std::sort(keys.begin(), keys.end());
    return keys;
}

std::vector<MatchKey> NaiveFindAll(const std::vector<std::string>& patterns, std::string_view text) {
    std::vector<MatchKey> expected;
    for (std::size_t pattern_id = 0; pattern_id < patterns.size(); ++pattern_id) {
        const auto& pattern = patterns[pattern_id];
        if (pattern.empty() || pattern.size() > text.size()) {
            continue;
        }

        for (std::size_t start = 0; start + pattern.size() <= text.size(); ++start) {
            if (std::memcmp(text.data() + start, pattern.data(), pattern.size()) == 0) {
                expected.push_back(MatchKey{pattern_id, start, start + pattern.size()});
            }
        }
    }
    std::sort(expected.begin(), expected.end());
    return expected;
}

void Assert(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void TestClassicExample() {
    DoubleArrayAhoCorasick ac;
    const std::vector<std::string> patterns = {"he", "she", "his", "hers"};
    std::string error;
    Assert(ac.Build(patterns, &error), "Build failed: " + error);

    const auto got = Normalize(ac.FindAll("ahishers"));
    const std::vector<MatchKey> expected = {
        {2, 1, 4},  // his
        {1, 3, 6},  // she
        {0, 4, 6},  // he
        {3, 4, 8}   // hers
    };
    Assert(got == expected, "Classic example does not match expected output.");
}

void TestOverlappingPatterns() {
    DoubleArrayAhoCorasick ac;
    const std::vector<std::string> patterns = {"a", "aa", "aaa"};
    std::string error;
    Assert(ac.Build(patterns, &error), "Build failed: " + error);

    const auto got = ac.FindAll("aaaaa");
    Assert(got.size() == 12, "Overlapping patterns expected 12 matches.");
}

void TestDuplicatePatterns() {
    DoubleArrayAhoCorasick ac;
    const std::vector<std::string> patterns = {"abc", "abc", "bc"};
    std::string error;
    Assert(ac.Build(patterns, &error), "Build failed: " + error);

    const auto got = Normalize(ac.FindAll("zabc"));
    const std::vector<MatchKey> expected = {
        {0, 1, 4},
        {1, 1, 4},
        {2, 2, 4},
    };
    Assert(got == expected, "Duplicate pattern IDs should be preserved.");
}

void TestBinaryBytes() {
    DoubleArrayAhoCorasick ac;
    const std::vector<std::string> patterns = {
        std::string("a\0b", 3),
        std::string("\0b", 2),
    };
    std::string error;
    Assert(ac.Build(patterns, &error), "Build failed: " + error);

    const std::string text = std::string("xxa\0b\0b", 7);
    const auto got = Normalize(ac.FindAll(text));
    const std::vector<MatchKey> expected = {
        {0, 2, 5},
        {1, 3, 5},
        {1, 5, 7},
    };
    Assert(got == expected, "Binary byte sequence matching failed.");
}

void TestRejectEmptyPattern() {
    DoubleArrayAhoCorasick ac;
    std::string error;
    Assert(!ac.Build({"abc", ""}, &error), "Build should reject empty patterns.");
    Assert(!error.empty(), "Error message should be set when build fails.");
}

void TestRebuildAndReset() {
    DoubleArrayAhoCorasick ac;
    std::string error;
    Assert(ac.Build({"foo", "bar"}, &error), "Initial build failed: " + error);
    auto got = Normalize(ac.FindAll("xxfoobar"));
    Assert(!got.empty(), "Expected matches after first build.");

    Assert(ac.Build({"baz"}, &error), "Second build failed: " + error);
    got = Normalize(ac.FindAll("foobarbaz"));
    const std::vector<MatchKey> expected = {{0, 6, 9}};
    Assert(got == expected, "Rebuild should fully replace previous automaton.");
}

void TestRandomDifferential() {
    std::mt19937_64 rng(123456789ULL);
    std::uniform_int_distribution<int> alpha_dist(0, 5);
    std::uniform_int_distribution<int> length_dist(1, 10);

    for (int round = 0; round < 60; ++round) {
        std::vector<std::string> patterns;
        patterns.reserve(80);
        for (int i = 0; i < 80; ++i) {
            const int length = length_dist(rng);
            std::string pattern;
            pattern.reserve(static_cast<std::size_t>(length));
            for (int j = 0; j < length; ++j) {
                pattern.push_back(static_cast<char>('a' + alpha_dist(rng)));
            }
            patterns.push_back(std::move(pattern));
        }

        std::string text;
        text.reserve(2000);
        for (int i = 0; i < 2000; ++i) {
            text.push_back(static_cast<char>('a' + alpha_dist(rng)));
        }

        DoubleArrayAhoCorasick ac;
        std::string error;
        Assert(ac.Build(patterns, &error), "Random differential build failed: " + error);

        const auto expected = NaiveFindAll(patterns, text);
        const auto got = Normalize(ac.FindAll(text));
        if (expected != got) {
            std::ostringstream oss;
            oss << "Random differential mismatch at round " << round
                << ", expected=" << expected.size() << ", got=" << got.size();
            throw std::runtime_error(oss.str());
        }
    }
}

void TestLargeScaleStability() {
    std::mt19937_64 rng(42424242ULL);
    std::uniform_int_distribution<int> alpha_dist(0, 25);
    std::uniform_int_distribution<int> length_dist(6, 14);

    std::vector<std::string> patterns;
    patterns.reserve(30000);
    for (int i = 0; i < 30000; ++i) {
        const int length = length_dist(rng);
        std::string pattern;
        pattern.reserve(static_cast<std::size_t>(length));
        for (int j = 0; j < length; ++j) {
            pattern.push_back(static_cast<char>('a' + alpha_dist(rng)));
        }
        patterns.push_back(std::move(pattern));
    }

    DoubleArrayAhoCorasick ac;
    std::string error;
    Assert(ac.Build(patterns, &error), "Large-scale build failed: " + error);
    Assert(ac.StateCount() > patterns.size(), "Unexpectedly low state count.");
    Assert(ac.MemoryBytes() > 0, "Memory usage should be non-zero after build.");

    std::string text;
    text.reserve(1U << 20U);
    for (std::size_t i = 0; i < (1U << 20U); ++i) {
        text.push_back(static_cast<char>('a' + alpha_dist(rng)));
    }

    const auto matches = ac.FindAll(text);
    for (const auto& m : matches) {
        Assert(m.end > m.start, "Match end must be greater than start.");
        Assert(m.pattern_id < patterns.size(), "Invalid pattern id in result.");
    }
}

}  // namespace

int main() {
    const std::vector<std::pair<std::string, void (*)()>> tests = {
        {"ClassicExample", TestClassicExample},
        {"OverlappingPatterns", TestOverlappingPatterns},
        {"DuplicatePatterns", TestDuplicatePatterns},
        {"BinaryBytes", TestBinaryBytes},
        {"RejectEmptyPattern", TestRejectEmptyPattern},
        {"RebuildAndReset", TestRebuildAndReset},
        {"RandomDifferential", TestRandomDifferential},
        {"LargeScaleStability", TestLargeScaleStability},
    };

    int failed = 0;
    for (const auto& [name, fn] : tests) {
        try {
            fn();
            std::cout << "[PASS] " << name << '\n';
        } catch (const std::exception& ex) {
            ++failed;
            std::cout << "[FAIL] " << name << " => " << ex.what() << '\n';
        } catch (...) {
            ++failed;
            std::cout << "[FAIL] " << name << " => unknown exception\n";
        }
    }

    if (failed == 0) {
        std::cout << "\nAll tests passed.\n";
        return 0;
    }
    std::cout << "\nFailed tests: " << failed << '\n';
    return 1;
}

