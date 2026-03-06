/// @file test_functional.cpp
/// Comprehensive functional tests for the Double-Array Trie Aho-Corasick automaton.

#include "dat_ac/aho_corasick.h"

#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

// ---------------------------------------------------------------------------
// Minimal test harness
// ---------------------------------------------------------------------------
static int g_tests_run = 0;
static int g_tests_passed = 0;
static int g_tests_failed = 0;

#define TEST(name)                                                          \
    static void test_##name();                                              \
    struct Register_##name {                                                \
        Register_##name() { test_registry().push_back({#name, test_##name}); } \
    } reg_##name;                                                           \
    static void test_##name()

struct TestEntry { const char* name; void (*fn)(); };
static std::vector<TestEntry>& test_registry() {
    static std::vector<TestEntry> r;
    return r;
}

#define ASSERT_TRUE(expr)                                                   \
    do {                                                                    \
        if (!(expr)) {                                                      \
            std::cerr << "  FAIL: " << #expr                                \
                      << " (" << __FILE__ << ":" << __LINE__ << ")\n";      \
            throw std::runtime_error("assertion failed");                   \
        }                                                                   \
    } while (0)

#define ASSERT_EQ(a, b)                                                     \
    do {                                                                    \
        if (!((a) == (b))) {                                                \
            std::cerr << "  FAIL: " << #a << " == " << #b                   \
                      << " (" << __FILE__ << ":" << __LINE__ << ")\n";      \
            throw std::runtime_error("assertion failed");                   \
        }                                                                   \
    } while (0)

// Helper: brute-force reference matcher (find all overlapping occurrences).
static std::vector<dat_ac::MatchResult>
brute_force_search(const std::vector<std::string>& patterns,
                   std::string_view text) {
    std::vector<dat_ac::MatchResult> results;
    for (size_t pid = 0; pid < patterns.size(); ++pid) {
        if (patterns[pid].empty()) continue;
        size_t pos = 0;
        while ((pos = text.find(patterns[pid], pos)) != std::string_view::npos) {
            results.push_back({pos, pos + patterns[pid].size(), pid});
            ++pos;
        }
    }
    return results;
}

// Canonicalize a match set so we can compare order-independently.
static std::set<std::tuple<size_t,size_t,size_t>>
match_set(const std::vector<dat_ac::MatchResult>& v) {
    std::set<std::tuple<size_t,size_t,size_t>> s;
    for (auto& m : v) s.emplace(m.start, m.end, m.pattern_id);
    return s;
}

// Run a test for both COMPACT and SPEED modes.
template <typename Fn>
static void for_both_modes(Fn fn) {
    fn(dat_ac::BuildMode::COMPACT);
    fn(dat_ac::BuildMode::SPEED);
}

// ===========================================================================
// Test cases
// ===========================================================================

TEST(empty_patterns) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        ac.build({}, mode);
        ASSERT_TRUE(ac.is_built());
        ASSERT_EQ(ac.pattern_count(), 0u);
        auto res = ac.search("hello world");
        ASSERT_TRUE(res.empty());
    });
}

TEST(empty_text) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        ac.build({"hello"}, mode);
        auto res = ac.search("");
        ASSERT_TRUE(res.empty());
    });
}

TEST(single_pattern_single_match) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        ac.build({"hello"}, mode);
        auto res = ac.search("say hello world");
        ASSERT_EQ(res.size(), 1u);
        ASSERT_EQ(res[0].start, 4u);
        ASSERT_EQ(res[0].end, 9u);
        ASSERT_EQ(res[0].pattern_id, 0u);
    });
}

TEST(single_pattern_multiple_matches) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        ac.build({"ab"}, mode);
        auto res = ac.search("ababab");
        ASSERT_EQ(res.size(), 3u);
    });
}

TEST(overlapping_matches) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        ac.build({"aba"}, mode);
        auto res = ac.search("ababa");
        ASSERT_EQ(res.size(), 2u);
        ASSERT_EQ(res[0].start, 0u);
        ASSERT_EQ(res[0].end, 3u);
        ASSERT_EQ(res[1].start, 2u);
        ASSERT_EQ(res[1].end, 5u);
    });
}

TEST(classic_she_he_hers) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        std::vector<std::string> pats = {"he", "she", "his", "hers"};
        ac.build(pats, mode);
        auto res = ac.search("ahishers");
        auto expected = brute_force_search(pats, "ahishers");
        ASSERT_EQ(match_set(res), match_set(expected));
    });
}

TEST(prefix_patterns) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        std::vector<std::string> pats = {"a", "ab", "abc", "abcd"};
        ac.build(pats, mode);
        auto res = ac.search("xabcdy");
        auto expected = brute_force_search(pats, "xabcdy");
        ASSERT_EQ(match_set(res), match_set(expected));
    });
}

TEST(suffix_patterns) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        std::vector<std::string> pats = {"d", "cd", "bcd", "abcd"};
        ac.build(pats, mode);
        auto res = ac.search("xabcdy");
        auto expected = brute_force_search(pats, "xabcdy");
        ASSERT_EQ(match_set(res), match_set(expected));
    });
}

TEST(no_match) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        ac.build({"xyz", "qwerty"}, mode);
        auto res = ac.search("abcdefghij");
        ASSERT_TRUE(res.empty());
    });
}

TEST(single_char_patterns) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        ac.build({"a", "b", "c"}, mode);
        auto res = ac.search("abcabc");
        ASSERT_EQ(res.size(), 6u);
    });
}

TEST(duplicate_patterns) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        std::vector<std::string> pats = {"abc", "abc", "abc"};
        ac.build(pats, mode);
        auto res = ac.search("xabcx");
        // All three duplicate pattern ids should be reported
        ASSERT_EQ(res.size(), 3u);
        std::set<size_t> ids;
        for (auto& m : res) ids.insert(m.pattern_id);
        ASSERT_EQ(ids.size(), 3u);
    });
}

TEST(pattern_is_entire_text) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        ac.build({"hello"}, mode);
        auto res = ac.search("hello");
        ASSERT_EQ(res.size(), 1u);
        ASSERT_EQ(res[0].start, 0u);
        ASSERT_EQ(res[0].end, 5u);
    });
}

TEST(pattern_at_start) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        ac.build({"he"}, mode);
        auto res = ac.search("hello");
        ASSERT_EQ(res.size(), 1u);
        ASSERT_EQ(res[0].start, 0u);
    });
}

TEST(pattern_at_end) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        ac.build({"lo"}, mode);
        auto res = ac.search("hello");
        ASSERT_EQ(res.size(), 1u);
        ASSERT_EQ(res[0].end, 5u);
    });
}

TEST(utf8_patterns) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        std::vector<std::string> pats = {u8"你好", u8"世界"};
        ac.build(pats, mode);
        std::string text = u8"你好世界你好";
        auto res = ac.search(text);
        auto expected = brute_force_search(pats, text);
        ASSERT_EQ(match_set(res), match_set(expected));
    });
}

TEST(binary_bytes) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        std::string pat;
        pat += '\x00'; pat += '\xff'; pat += '\x80';
        ac.build({pat}, mode);
        std::string text = "abc";
        text += pat;
        text += "xyz";
        text += pat;
        auto res = ac.search(text);
        ASSERT_EQ(res.size(), 2u);
    });
}

TEST(long_pattern) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        std::string pat(1000, 'x');
        ac.build({pat}, mode);
        std::string text = std::string(500, 'y') + pat + std::string(500, 'y');
        auto res = ac.search(text);
        ASSERT_EQ(res.size(), 1u);
        ASSERT_EQ(res[0].start, 500u);
        ASSERT_EQ(res[0].end, 1500u);
    });
}

TEST(many_patterns) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        std::vector<std::string> pats;
        for (int i = 0; i < 1000; ++i)
            pats.push_back("pat" + std::to_string(i));
        ac.build(pats, mode);

        std::string text;
        for (int i = 0; i < 100; ++i)
            text += "pat" + std::to_string(i * 10) + " ";

        auto res = ac.search(text);
        auto expected = brute_force_search(pats, text);
        ASSERT_EQ(match_set(res), match_set(expected));
    });
}

TEST(callback_early_stop) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        ac.build({"a"}, mode);
        int count = 0;
        ac.search("aaaaaaaaaa", [&](const dat_ac::MatchResult&) -> bool {
            ++count;
            return count < 3; // stop after 3
        });
        ASSERT_EQ(count, 3);
    });
}

TEST(serialization_roundtrip) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        std::vector<std::string> pats = {"he", "she", "his", "hers"};
        ac.build(pats, mode);
        auto res1 = ac.search("ahishers");

        std::stringstream ss;
        ac.save(ss);

        dat_ac::AhoCorasick ac2;
        ac2.load(ss);
        auto res2 = ac2.search("ahishers");

        ASSERT_EQ(match_set(res1), match_set(res2));
        ASSERT_EQ(ac2.pattern_count(), ac.pattern_count());
        for (size_t i = 0; i < ac.pattern_count(); ++i)
            ASSERT_EQ(ac2.pattern(i), ac.pattern(i));
    });
}

TEST(serialization_file) {
    dat_ac::AhoCorasick ac;
    ac.build({"hello", "world"});
    ac.save("/tmp/dat_ac_test.bin");

    dat_ac::AhoCorasick ac2;
    ac2.load("/tmp/dat_ac_test.bin");
    auto r1 = ac.search("hello world");
    auto r2 = ac2.search("hello world");
    ASSERT_EQ(match_set(r1), match_set(r2));
}

TEST(clear_and_rebuild) {
    dat_ac::AhoCorasick ac;
    ac.build({"abc"});
    ASSERT_EQ(ac.search("abc").size(), 1u);

    ac.clear();
    ASSERT_TRUE(!ac.is_built());

    ac.build({"xyz"});
    ASSERT_TRUE(ac.search("abc").empty());
    ASSERT_EQ(ac.search("xyz").size(), 1u);
}

TEST(double_build_throws) {
    dat_ac::AhoCorasick ac;
    ac.build({"abc"});
    bool threw = false;
    try {
        ac.build({"xyz"});
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    ASSERT_TRUE(threw);
}

TEST(memory_usage_nonzero) {
    dat_ac::AhoCorasick ac;
    ac.build({"hello", "world"});
    ASSERT_TRUE(ac.memory_usage() > 0);
    ASSERT_TRUE(ac.state_count() > 0);
}

TEST(all_same_character) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        std::vector<std::string> pats = {"a", "aa", "aaa"};
        ac.build(pats, mode);
        auto res = ac.search("aaaa");
        auto expected = brute_force_search(pats, "aaaa");
        ASSERT_EQ(match_set(res), match_set(expected));
    });
}

TEST(interleaved_patterns) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        std::vector<std::string> pats = {"ab", "bc", "cd", "abc", "bcd", "abcd"};
        ac.build(pats, mode);
        auto res = ac.search("xabcdx");
        auto expected = brute_force_search(pats, "xabcdx");
        ASSERT_EQ(match_set(res), match_set(expected));
    });
}

TEST(randomized_correctness) {
    std::mt19937 rng(42);
    for (int trial = 0; trial < 50; ++trial) {
        std::uniform_int_distribution<int> npat_dist(1, 20);
        std::uniform_int_distribution<int> plen_dist(1, 8);
        std::uniform_int_distribution<int> tlen_dist(10, 200);
        std::uniform_int_distribution<int> char_dist(0, 3); // small alphabet

        int npat = npat_dist(rng);
        std::vector<std::string> pats;
        for (int i = 0; i < npat; ++i) {
            int plen = plen_dist(rng);
            std::string p;
            for (int j = 0; j < plen; ++j) p += 'a' + char_dist(rng);
            pats.push_back(p);
        }

        int tlen = tlen_dist(rng);
        std::string text;
        for (int j = 0; j < tlen; ++j) text += 'a' + char_dist(rng);

        for (auto mode : {dat_ac::BuildMode::COMPACT, dat_ac::BuildMode::SPEED}) {
            dat_ac::AhoCorasick ac;
            ac.build(pats, mode);
            auto res = ac.search(text);
            auto expected = brute_force_search(pats, text);
            if (match_set(res) != match_set(expected)) {
                std::cerr << "  Randomized failure (trial " << trial << ", mode "
                          << (mode == dat_ac::BuildMode::COMPACT ? "COMPACT" : "SPEED")
                          << ")\n  Text: " << text << "\n  Patterns:";
                for (auto& p : pats) std::cerr << " [" << p << "]";
                std::cerr << "\n  Got " << res.size() << " matches, expected "
                          << expected.size() << "\n";
                ASSERT_TRUE(false);
            }
        }
    }
}

TEST(stress_many_short_patterns) {
    for_both_modes([](dat_ac::BuildMode mode) {
        std::vector<std::string> pats;
        // All 2-char combinations over {a,b,c}
        for (char a = 'a'; a <= 'c'; ++a)
            for (char b = 'a'; b <= 'c'; ++b) {
                std::string p; p += a; p += b;
                pats.push_back(p);
            }
        dat_ac::AhoCorasick ac;
        ac.build(pats, mode);
        std::string text = "abcabcabc";
        auto res = ac.search(text);
        auto expected = brute_force_search(pats, text);
        ASSERT_EQ(match_set(res), match_set(expected));
    });
}

TEST(pattern_longer_than_text) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        ac.build({"abcdefghij"}, mode);
        auto res = ac.search("abc");
        ASSERT_TRUE(res.empty());
    });
}

TEST(single_char_text) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        ac.build({"a", "b"}, mode);
        auto res = ac.search("a");
        ASSERT_EQ(res.size(), 1u);
        ASSERT_EQ(res[0].pattern_id, 0u);
    });
}

TEST(repeated_text_large) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        ac.build({"ab"}, mode);
        std::string text(10000, 'a');
        for (size_t i = 1; i < text.size(); i += 2) text[i] = 'b';
        auto res = ac.search(text);
        ASSERT_EQ(res.size(), 5000u);
    });
}

TEST(skip_empty_patterns) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        ac.build({"", "abc", "", "xyz", ""}, mode);
        ASSERT_EQ(ac.pattern_count(), 2u);
        ASSERT_EQ(ac.pattern(0), "abc");
        ASSERT_EQ(ac.pattern(1), "xyz");
    });
}

TEST(compact_vs_speed_identical_results) {
    std::vector<std::string> pats = {"he", "she", "his", "hers", "her"};
    std::string text = "ahishershehis";

    dat_ac::AhoCorasick ac1, ac2;
    ac1.build(pats, dat_ac::BuildMode::COMPACT);
    ac2.build(pats, dat_ac::BuildMode::SPEED);

    auto r1 = ac1.search(text);
    auto r2 = ac2.search(text);
    ASSERT_EQ(match_set(r1), match_set(r2));
}

TEST(alphabet_boundary_bytes) {
    for_both_modes([](dat_ac::BuildMode mode) {
        dat_ac::AhoCorasick ac;
        std::string p1(1, '\x00');
        std::string p2(1, '\x7f');
        std::string p3(1, '\x80');
        std::string p4(1, '\xff');
        ac.build({p1, p2, p3, p4}, mode);
        std::string text;
        text += '\x00'; text += '\x7f'; text += '\x80'; text += '\xff';
        auto res = ac.search(text);
        ASSERT_EQ(res.size(), 4u);
    });
}

// ===========================================================================
// main
// ===========================================================================

int main() {
    std::cout << "Running " << test_registry().size() << " functional tests...\n\n";
    for (auto& t : test_registry()) {
        ++g_tests_run;
        std::cout << "  [" << g_tests_run << "] " << t.name << " ... ";
        try {
            t.fn();
            ++g_tests_passed;
            std::cout << "PASS\n";
        } catch (const std::exception& e) {
            ++g_tests_failed;
            std::cout << "FAIL (" << e.what() << ")\n";
        }
    }

    std::cout << "\n══════════════════════════════════════════════\n"
              << "  Total: " << g_tests_run
              << "  Passed: " << g_tests_passed
              << "  Failed: " << g_tests_failed << "\n"
              << "══════════════════════════════════════════════\n";

    return g_tests_failed > 0 ? EXIT_FAILURE : EXIT_SUCCESS;
}
