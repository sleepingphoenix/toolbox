#include "datac/double_array_aho_corasick.h"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <functional>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using datac::BuildOptions;
using datac::DoubleArrayAhoCorasick;
using datac::Match;

std::vector<Match> NaiveFindAll(const std::vector<std::string>& patterns, std::string_view text) {
    std::vector<Match> matches;
    for (std::uint32_t pattern_id = 0; pattern_id < patterns.size(); ++pattern_id) {
        const auto& pattern = patterns[pattern_id];
        if (pattern.empty() || pattern.size() > text.size()) {
            continue;
        }

        for (std::size_t start = 0; start + pattern.size() <= text.size(); ++start) {
            if (std::equal(pattern.begin(), pattern.end(), text.begin() + start)) {
                matches.push_back(Match{pattern_id, start, start + pattern.size()});
            }
        }
    }

    std::sort(matches.begin(), matches.end(), [](const Match& lhs, const Match& rhs) {
        if (lhs.end != rhs.end) {
            return lhs.end < rhs.end;
        }
        if (lhs.start != rhs.start) {
            return lhs.start < rhs.start;
        }
        return lhs.pattern_id < rhs.pattern_id;
    });
    return matches;
}

std::vector<Match> Sorted(std::vector<Match> matches) {
    std::sort(matches.begin(), matches.end(), [](const Match& lhs, const Match& rhs) {
        if (lhs.end != rhs.end) {
            return lhs.end < rhs.end;
        }
        if (lhs.start != rhs.start) {
            return lhs.start < rhs.start;
        }
        return lhs.pattern_id < rhs.pattern_id;
    });
    return matches;
}

std::string MatchVectorToString(const std::vector<Match>& matches) {
    std::ostringstream stream;
    for (const auto& match : matches) {
        stream << "{id=" << match.pattern_id << ",start=" << match.start << ",end=" << match.end
               << "}";
    }
    return stream.str();
}

struct TestFailure : public std::runtime_error {
    using std::runtime_error::runtime_error;
};

void Require(bool condition, const std::string& message) {
    if (!condition) {
        throw TestFailure(message);
    }
}

void RequireMatches(const std::vector<Match>& actual, const std::vector<Match>& expected) {
    if (actual != expected) {
        throw TestFailure("match vector mismatch\nactual: " + MatchVectorToString(actual) +
                          "\nexpected: " + MatchVectorToString(expected));
    }
}

void TestClassicExample() {
    const std::vector<std::string> patterns = {"he", "she", "his", "hers"};
    const std::string text = "ushers";

    const auto automaton = DoubleArrayAhoCorasick::Build(patterns);
    Require(automaton.Validate(), "classic example validation failed");

    const auto actual = Sorted(automaton.FindAll(text));
    const auto expected = Sorted(std::vector<Match>{
        {1, 1, 4},
        {0, 2, 4},
        {3, 2, 6},
    });
    RequireMatches(actual, expected);
    Require(automaton.ContainsAny(text), "classic example should contain matches");
    Require(!automaton.ContainsAny("zzzz"), "classic example should not match unrelated text");
}

void TestDuplicatePatterns() {
    const std::vector<std::string> patterns = {"abc", "abc", "bc"};
    const std::string text = "zabc";

    const auto automaton = DoubleArrayAhoCorasick::Build(patterns);
    const auto actual = Sorted(automaton.FindAll(text));
    const auto expected = Sorted(std::vector<Match>{
        {0, 1, 4},
        {1, 1, 4},
        {2, 2, 4},
    });
    RequireMatches(actual, expected);
}

void TestBinaryData() {
    const std::vector<std::string> patterns = {
        std::string("a\0b", 3),
        std::string("\xff\x00", 2),
        std::string("\x00b", 2),
    };
    const std::string text = std::string("zz", 2) + std::string("\xff\x00", 2) +
                             std::string("a\0b", 3) + "x";

    const auto automaton = DoubleArrayAhoCorasick::Build(patterns);
    Require(automaton.Validate(), "binary data validation failed");

    const auto actual = Sorted(automaton.FindAll(std::string_view(text.data(), text.size())));
    const auto expected = Sorted(NaiveFindAll(patterns, std::string_view(text.data(), text.size())));
    RequireMatches(actual, expected);
}

void TestDenseAndSparseConsistency() {
    std::mt19937 rng(20260306U);
    std::uniform_int_distribution<int> length_dist(2, 9);
    std::uniform_int_distribution<int> alphabet_dist(0, 5);

    std::vector<std::string> patterns;
    patterns.reserve(300);
    for (int i = 0; i < 300; ++i) {
        const int length = length_dist(rng);
        std::string pattern;
        pattern.reserve(static_cast<std::size_t>(length));
        for (int j = 0; j < length; ++j) {
            pattern.push_back(static_cast<char>('a' + alphabet_dist(rng)));
        }
        patterns.push_back(pattern);
    }

    std::string text;
    text.reserve(10000);
    for (int i = 0; i < 10000; ++i) {
        text.push_back(static_cast<char>('a' + alphabet_dist(rng)));
    }

    const auto dense = DoubleArrayAhoCorasick::Build(patterns, BuildOptions{true});
    const auto sparse = DoubleArrayAhoCorasick::Build(patterns, BuildOptions{false});

    Require(dense.Validate(), "dense automaton validation failed");
    Require(sparse.Validate(), "sparse automaton validation failed");

    const auto dense_matches = Sorted(dense.FindAll(text));
    const auto sparse_matches = Sorted(sparse.FindAll(text));
    const auto expected = Sorted(NaiveFindAll(patterns, text));

    RequireMatches(dense_matches, expected);
    RequireMatches(sparse_matches, expected);
}

void TestStreamingScanMatchesFindAll() {
    const std::vector<std::string> patterns = {"a", "ab", "bab", "bc", "bca", "c", "caa"};
    const std::string text = "abccab";

    const auto automaton = DoubleArrayAhoCorasick::Build(patterns);
    std::vector<Match> streamed;
    automaton.Scan(text, [&streamed](const Match& match) { streamed.push_back(match); });

    RequireMatches(Sorted(streamed), Sorted(automaton.FindAll(text)));
}

void TestEmptyDictionary() {
    const auto automaton = DoubleArrayAhoCorasick::Build({});
    Require(automaton.Validate(), "empty dictionary validation failed");
    Require(automaton.FindAll("anything").empty(), "empty dictionary should not match");
    Require(!automaton.ContainsAny("anything"), "empty dictionary should not contain matches");
    Require(automaton.stats().pattern_count == 0, "empty dictionary stats mismatch");
}

void TestRejectEmptyPattern() {
    bool threw = false;
    try {
        const auto automaton = DoubleArrayAhoCorasick::Build({"ok", ""});
        (void)automaton;
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    Require(threw, "empty pattern should throw invalid_argument");
}

void TestMetadata() {
    const std::vector<std::string> patterns = {"alpha", "alphabet", "beta"};
    const auto automaton = DoubleArrayAhoCorasick::Build(patterns, BuildOptions{true});
    const auto& stats = automaton.stats();

    Require(automaton.pattern_count() == patterns.size(), "pattern_count mismatch");
    Require(automaton.pattern(1) == "alphabet", "pattern lookup mismatch");
    Require(stats.pattern_count == patterns.size(), "stats pattern_count mismatch");
    Require(stats.state_count >= patterns.size(), "state_count should exceed pattern count");
    Require(stats.max_pattern_length == 8, "max_pattern_length mismatch");
    Require(stats.base_bytes > 0 && stats.check_bytes > 0 && stats.fail_bytes > 0,
            "core arrays should be allocated");
    Require(stats.dfa_bytes > 0, "dense automaton should allocate DFA bytes");
}

void TestLongSharedPrefixes() {
    const std::vector<std::string> patterns = {
        "aaaaaaaaab", "aaaaaaaaac", "aaaaaaa", "aaaaaaab", "aaab"};
    const std::string text = "aaaaaaaaacaaaaaaaaabaaaaaaab";

    const auto automaton = DoubleArrayAhoCorasick::Build(patterns, BuildOptions{false});
    const auto actual = Sorted(automaton.FindAll(text));
    const auto expected = Sorted(NaiveFindAll(patterns, text));
    RequireMatches(actual, expected);
}

int RunTest(const std::string& name, const std::function<void()>& test) {
    try {
        test();
        std::cout << "[PASS] " << name << '\n';
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "[FAIL] " << name << ": " << ex.what() << '\n';
        return 1;
    } catch (...) {
        std::cerr << "[FAIL] " << name << ": unknown exception\n";
        return 1;
    }
}

}  // namespace

int main() {
    const std::vector<std::pair<std::string, std::function<void()>>> tests = {
        {"classic example", TestClassicExample},
        {"duplicate patterns", TestDuplicatePatterns},
        {"binary data", TestBinaryData},
        {"dense sparse consistency", TestDenseAndSparseConsistency},
        {"streaming scan", TestStreamingScanMatchesFindAll},
        {"empty dictionary", TestEmptyDictionary},
        {"reject empty pattern", TestRejectEmptyPattern},
        {"metadata", TestMetadata},
        {"long shared prefixes", TestLongSharedPrefixes},
    };

    int failures = 0;
    for (const auto& test : tests) {
        failures += RunTest(test.first, test.second);
    }

    if (failures != 0) {
        std::cerr << failures << " test(s) failed\n";
        return 1;
    }

    std::cout << "All " << tests.size() << " tests passed\n";
    return 0;
}
