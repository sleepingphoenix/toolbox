#pragma once
/// @file aho_corasick.h
/// @brief Production-grade Aho-Corasick automaton built on a Double-Array Trie.
///
/// Features:
///   - Byte-level (0-255) alphabet for full UTF-8 / binary support
///   - Two search modes: COMPACT (memory-efficient) and SPEED (precomputed goto)
///   - Callback and vector-based search APIs
///   - Binary serialization / deserialization
///   - Thread-safe read access after build()
///   - Zero external dependencies (C++17 standard library only)

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <functional>
#include <limits>
#include <numeric>
#include <queue>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dat_ac {

inline constexpr int kAlphabetSize = 256;
inline constexpr int32_t kEmptyCheck = -1;
inline constexpr int32_t kRootState = 0;

/// Match result returned by search operations.
struct MatchResult {
    size_t start;       ///< Start byte offset in text (inclusive).
    size_t end;         ///< End byte offset in text (exclusive).
    size_t pattern_id;  ///< Index of the matched pattern.
};

/// Build mode controlling the time/space trade-off.
enum class BuildMode {
    COMPACT,  ///< DAT + failure links. Lower memory, slightly slower search.
    SPEED,    ///< Precomputed full transition table. ~states*1KB extra memory.
};

/// @class AhoCorasick
/// @brief Multi-pattern string matcher using Double-Array Trie + AC automaton.
///
/// Usage:
/// @code
///   dat_ac::AhoCorasick ac;
///   ac.build({"he", "she", "his", "hers"});
///   auto matches = ac.search("ahishers");
///   for (auto& m : matches)
///       std::cout << ac.pattern(m.pattern_id) << " at [" << m.start << "," << m.end << ")\n";
/// @endcode
class AhoCorasick {
public:
    AhoCorasick() = default;

    // ── Construction ──────────────────────────────────────────────────────

    /// Build the automaton from a set of byte-string patterns.
    /// Empty patterns are silently skipped.
    /// @param patterns  The pattern set (may contain duplicates).
    /// @param mode      COMPACT for low memory, SPEED for fast search.
    /// @throws std::invalid_argument if build() was already called (call clear() first).
    void build(const std::vector<std::string>& patterns,
               BuildMode mode = BuildMode::SPEED) {
        if (built_)
            throw std::invalid_argument("AhoCorasick::build() called twice; call clear() first");

        mode_ = mode;
        patterns_.clear();
        pattern_lengths_.clear();
        for (auto& p : patterns) {
            if (!p.empty()) {
                pattern_lengths_.push_back(static_cast<int32_t>(p.size()));
                patterns_.push_back(p);
            }
        }
        if (patterns_.empty()) {
            built_ = true;
            return;
        }

        build_trie_and_dat();
        build_failure_links();
        flatten_output();
        if (mode_ == BuildMode::SPEED)
            build_goto_table();

        built_ = true;
    }

    // ── Search ────────────────────────────────────────────────────────────

    /// Search text and return all matches (possibly overlapping).
    [[nodiscard]]
    std::vector<MatchResult> search(std::string_view text) const {
        std::vector<MatchResult> results;
        search(text, [&](const MatchResult& m) { results.push_back(m); });
        return results;
    }

    /// Search text, invoking callback for each match.
    /// Callback signature: void(const MatchResult&).
    /// The callback may return void or bool; returning false stops the search.
    template <typename Callback>
    void search(std::string_view text, Callback&& cb) const {
        if (!built_ || patterns_.empty() || text.empty()) return;
        if (mode_ == BuildMode::SPEED)
            search_speed(text, std::forward<Callback>(cb));
        else
            search_compact(text, std::forward<Callback>(cb));
    }

    // ── Accessors ─────────────────────────────────────────────────────────

    [[nodiscard]] size_t pattern_count() const noexcept { return patterns_.size(); }
    [[nodiscard]] const std::string& pattern(size_t id) const { return patterns_.at(id); }
    [[nodiscard]] const std::vector<std::string>& patterns() const noexcept { return patterns_; }
    [[nodiscard]] bool is_built() const noexcept { return built_; }
    [[nodiscard]] BuildMode mode() const noexcept { return mode_; }

    [[nodiscard]] size_t state_count() const noexcept { return base_.size(); }

    /// Approximate heap memory usage in bytes.
    [[nodiscard]] size_t memory_usage() const noexcept {
        size_t m = 0;
        m += vec_bytes(base_);
        m += vec_bytes(check_);
        m += vec_bytes(fail_);
        m += vec_bytes(out_begin_);
        m += vec_bytes(out_count_);
        m += vec_bytes(out_pool_);
        m += vec_bytes(goto_table_);
        m += vec_bytes(pattern_lengths_);
        for (auto& s : patterns_) m += s.capacity();
        return m;
    }

    // ── Serialization ─────────────────────────────────────────────────────

    void save(std::ostream& os) const {
        if (!built_) throw std::logic_error("save() on unbuilt automaton");
        write_val(os, static_cast<uint32_t>(0x44415441)); // magic "DATA"
        write_val(os, static_cast<uint32_t>(1));          // version
        write_val(os, static_cast<uint32_t>(mode_));
        write_vec(os, base_);
        write_vec(os, check_);
        write_vec(os, fail_);
        write_vec(os, out_begin_);
        write_vec(os, out_count_);
        write_vec(os, out_pool_);
        write_vec(os, goto_table_);
        write_vec(os, pattern_lengths_);
        write_val(os, static_cast<uint32_t>(patterns_.size()));
        for (auto& p : patterns_) {
            write_val(os, static_cast<uint32_t>(p.size()));
            os.write(p.data(), static_cast<std::streamsize>(p.size()));
        }
    }

    void load(std::istream& is) {
        clear();
        uint32_t magic = read_val<uint32_t>(is);
        if (magic != 0x44415441)
            throw std::runtime_error("invalid magic number in AhoCorasick data");
        uint32_t ver = read_val<uint32_t>(is);
        if (ver != 1)
            throw std::runtime_error("unsupported version");
        mode_ = static_cast<BuildMode>(read_val<uint32_t>(is));
        read_vec(is, base_);
        read_vec(is, check_);
        read_vec(is, fail_);
        read_vec(is, out_begin_);
        read_vec(is, out_count_);
        read_vec(is, out_pool_);
        read_vec(is, goto_table_);
        read_vec(is, pattern_lengths_);
        uint32_t n = read_val<uint32_t>(is);
        patterns_.resize(n);
        for (uint32_t i = 0; i < n; ++i) {
            uint32_t len = read_val<uint32_t>(is);
            patterns_[i].resize(len);
            is.read(patterns_[i].data(), len);
        }
        built_ = true;
    }

    void save(const std::string& path) const {
        std::ofstream ofs(path, std::ios::binary);
        if (!ofs) throw std::runtime_error("cannot open file for writing: " + path);
        save(ofs);
    }

    void load(const std::string& path) {
        std::ifstream ifs(path, std::ios::binary);
        if (!ifs) throw std::runtime_error("cannot open file for reading: " + path);
        load(ifs);
    }

    // ── Reset ─────────────────────────────────────────────────────────────

    void clear() noexcept {
        base_.clear();
        check_.clear();
        fail_.clear();
        out_begin_.clear();
        out_count_.clear();
        out_pool_.clear();
        goto_table_.clear();
        patterns_.clear();
        pattern_lengths_.clear();
        built_ = false;
        next_check_pos_ = 0;
    }

private:
    // ── Data ──────────────────────────────────────────────────────────────
    std::vector<int32_t> base_;
    std::vector<int32_t> check_;
    std::vector<int32_t> fail_;

    std::vector<int32_t> out_begin_;   // per-state: start index in out_pool_
    std::vector<int32_t> out_count_;   // per-state: count of pattern ids
    std::vector<int32_t> out_pool_;    // flat pool of pattern ids

    std::vector<int32_t> goto_table_;  // SPEED mode: state * 256 + c → next state

    std::vector<std::string> patterns_;
    std::vector<int32_t> pattern_lengths_;

    BuildMode mode_ = BuildMode::SPEED;
    bool built_ = false;
    int32_t next_check_pos_ = 0;

    // ── Temporary trie used during construction ───────────────────────────
    struct TrieNode {
        std::array<int32_t, kAlphabetSize> children;
        std::vector<int32_t> output;
        TrieNode() { children.fill(-1); }
    };

    // ── Phase 1 & 2: Build trie then convert to DAT ──────────────────────
    void build_trie_and_dat() {
        // Phase 1: construct temporary trie
        std::vector<TrieNode> trie;
        trie.reserve(patterns_.size() * 8); // heuristic
        trie.emplace_back();

        for (int32_t i = 0; i < static_cast<int32_t>(patterns_.size()); ++i) {
            int32_t cur = 0;
            for (uint8_t c : patterns_[i]) {
                if (trie[cur].children[c] == -1) {
                    trie[cur].children[c] = static_cast<int32_t>(trie.size());
                    trie.emplace_back();
                }
                cur = trie[cur].children[c];
            }
            trie[cur].output.push_back(i);
        }

        // Phase 2: convert trie → DAT via BFS
        int32_t trie_size = static_cast<int32_t>(trie.size());
        int32_t init_size = trie_size + kAlphabetSize + 1;

        base_.assign(init_size, 0);
        check_.assign(init_size, kEmptyCheck);
        next_check_pos_ = 0;

        // Temporary per-state output (indexed by DAT state id)
        temp_output_.resize(init_size);

        std::vector<int32_t> mapping(trie_size, -1);
        mapping[0] = kRootState;
        check_[kRootState] = kRootState;

        std::queue<int32_t> q;
        q.push(0);

        while (!q.empty()) {
            int32_t tn = q.front();
            q.pop();
            int32_t dn = mapping[tn];

            temp_output_[dn] = trie[tn].output;

            // collect child codes
            children_buf_.clear();
            for (int c = 0; c < kAlphabetSize; ++c)
                if (trie[tn].children[c] != -1)
                    children_buf_.push_back(static_cast<int32_t>(c));

            if (children_buf_.empty()) continue;

            int32_t bv = find_base(children_buf_);
            base_[dn] = bv;

            for (int32_t c : children_buf_) {
                int32_t next = bv + c;
                check_[next] = dn;
                int32_t child_tn = trie[tn].children[c];
                mapping[child_tn] = next;
                q.push(child_tn);
            }
        }
    }

    // ── Phase 3: failure links via BFS ────────────────────────────────────
    void build_failure_links() {
        int32_t sz = static_cast<int32_t>(base_.size());
        fail_.assign(sz, kRootState);

        std::queue<int32_t> q;
        // Enqueue root's direct children
        for (int c = 0; c < kAlphabetSize; ++c) {
            int32_t next = base_[kRootState] + c;
            if (next > 0 && next < sz && check_[next] == kRootState) {
                fail_[next] = kRootState;
                q.push(next);
            }
        }

        while (!q.empty()) {
            int32_t u = q.front();
            q.pop();

            for (int c = 0; c < kAlphabetSize; ++c) {
                int32_t v = base_[u] + c;
                if (v <= 0 || v >= sz || check_[v] != u) continue;

                // find failure for v
                int32_t f = fail_[u];
                while (f != kRootState) {
                    int32_t fn = base_[f] + c;
                    if (fn > 0 && fn < sz && check_[fn] == f) {
                        fail_[v] = fn;
                        goto fail_found;
                    }
                    f = fail_[f];
                }
                {
                    int32_t rn = base_[kRootState] + c;
                    if (rn > 0 && rn < sz && check_[rn] == kRootState && rn != v)
                        fail_[v] = rn;
                    else
                        fail_[v] = kRootState;
                }
            fail_found:

                // merge output from failure state
                auto& fo = temp_output_[fail_[v]];
                if (!fo.empty()) {
                    auto& vo = temp_output_[v];
                    vo.insert(vo.end(), fo.begin(), fo.end());
                }

                q.push(v);
            }
        }
    }

    // ── Phase 4: flatten output into pool ─────────────────────────────────
    void flatten_output() {
        int32_t sz = static_cast<int32_t>(base_.size());
        out_begin_.resize(sz, 0);
        out_count_.resize(sz, 0);
        out_pool_.clear();

        for (int32_t s = 0; s < sz; ++s) {
            auto& o = temp_output_[s];
            if (o.empty()) {
                out_begin_[s] = 0;
                out_count_[s] = 0;
            } else {
                out_begin_[s] = static_cast<int32_t>(out_pool_.size());
                out_count_[s] = static_cast<int32_t>(o.size());
                out_pool_.insert(out_pool_.end(), o.begin(), o.end());
            }
        }

        // release temporary output
        temp_output_.clear();
        temp_output_.shrink_to_fit();
    }

    // ── Phase 5 (SPEED mode): precompute full transition table ────────────
    void build_goto_table() {
        int32_t sz = static_cast<int32_t>(base_.size());
        goto_table_.resize(static_cast<size_t>(sz) * kAlphabetSize, kRootState);

        // Root transitions
        for (int c = 0; c < kAlphabetSize; ++c) {
            int32_t next = base_[kRootState] + c;
            if (next > 0 && next < sz && check_[next] == kRootState)
                goto_table_[c] = next;
            else
                goto_table_[c] = kRootState;
        }

        // BFS order guarantees fail[s] is already processed
        std::queue<int32_t> q;
        for (int c = 0; c < kAlphabetSize; ++c) {
            int32_t s = goto_table_[c];
            if (s != kRootState) q.push(s);
        }

        while (!q.empty()) {
            int32_t u = q.front();
            q.pop();
            int32_t u_off = u * kAlphabetSize;
            int32_t f_off = fail_[u] * kAlphabetSize;

            for (int c = 0; c < kAlphabetSize; ++c) {
                int32_t next = base_[u] + c;
                if (next > 0 && next < sz && check_[next] == u) {
                    goto_table_[u_off + c] = next;
                    q.push(next);
                } else {
                    goto_table_[u_off + c] = goto_table_[f_off + c];
                }
            }
        }
    }

    // ── Search (SPEED mode) ───────────────────────────────────────────────
    template <typename Callback>
    void search_speed(std::string_view text, Callback&& cb) const {
        int32_t state = kRootState;
        for (size_t i = 0; i < text.size(); ++i) {
            uint8_t c = static_cast<uint8_t>(text[i]);
            state = goto_table_[static_cast<size_t>(state) * kAlphabetSize + c];

            if (out_count_[state] > 0) {
                int32_t b = out_begin_[state];
                int32_t cnt = out_count_[state];
                for (int32_t j = 0; j < cnt; ++j) {
                    int32_t pid = out_pool_[b + j];
                    size_t plen = static_cast<size_t>(pattern_lengths_[pid]);
                    if constexpr (std::is_invocable_r_v<bool, Callback, const MatchResult&>) {
                        if (!cb(MatchResult{i + 1 - plen, i + 1, static_cast<size_t>(pid)}))
                            return;
                    } else {
                        cb(MatchResult{i + 1 - plen, i + 1, static_cast<size_t>(pid)});
                    }
                }
            }
        }
    }

    // ── Search (COMPACT mode) ─────────────────────────────────────────────
    template <typename Callback>
    void search_compact(std::string_view text, Callback&& cb) const {
        int32_t state = kRootState;
        int32_t sz = static_cast<int32_t>(base_.size());

        for (size_t i = 0; i < text.size(); ++i) {
            int32_t c = static_cast<uint8_t>(text[i]);
            state = goto_compact(state, c, sz);

            if (out_count_[state] > 0) {
                int32_t b = out_begin_[state];
                int32_t cnt = out_count_[state];
                for (int32_t j = 0; j < cnt; ++j) {
                    int32_t pid = out_pool_[b + j];
                    size_t plen = static_cast<size_t>(pattern_lengths_[pid]);
                    if constexpr (std::is_invocable_r_v<bool, Callback, const MatchResult&>) {
                        if (!cb(MatchResult{i + 1 - plen, i + 1, static_cast<size_t>(pid)}))
                            return;
                    } else {
                        cb(MatchResult{i + 1 - plen, i + 1, static_cast<size_t>(pid)});
                    }
                }
            }
        }
    }

    [[nodiscard]]
    int32_t goto_compact(int32_t state, int32_t c, int32_t sz) const {
        while (state != kRootState) {
            int32_t next = base_[state] + c;
            if (next > 0 && next < sz && check_[next] == state)
                return next;
            state = fail_[state];
        }
        int32_t next = base_[kRootState] + c;
        if (next > 0 && next < sz && check_[next] == kRootState)
            return next;
        return kRootState;
    }

    // ── DAT find_base ─────────────────────────────────────────────────────
    std::vector<int32_t> children_buf_;           // reusable scratch
    std::vector<std::vector<int32_t>> temp_output_; // temporary during build

    void ensure_size(int32_t needed) {
        if (needed <= static_cast<int32_t>(base_.size())) return;
        int32_t new_sz = std::max(needed, static_cast<int32_t>(base_.size()) * 3 / 2 + 256);
        base_.resize(new_sz, 0);
        check_.resize(new_sz, kEmptyCheck);
        temp_output_.resize(new_sz);
    }

    /// Find a base value b >= 1 such that check_[b + c] is empty for all c in children.
    int32_t find_base(const std::vector<int32_t>& children) {
        int32_t first = children.front();
        int32_t b = std::max(1, next_check_pos_ - first);

        for (;;) {
            int32_t max_pos = b + children.back();
            ensure_size(max_pos + 1);

            bool ok = true;
            for (int32_t c : children) {
                if (check_[b + c] != kEmptyCheck) {
                    ok = false;
                    break;
                }
            }
            if (ok) {
                // Advance next_check_pos_ heuristically:
                // scan forward to find next free slot as a hint for future calls.
                if (b + first >= next_check_pos_) {
                    int32_t pos = b + first;
                    int32_t lim = static_cast<int32_t>(check_.size());
                    while (pos < lim && check_[pos] != kEmptyCheck) ++pos;
                    next_check_pos_ = pos;
                }
                return b;
            }
            ++b;
        }
    }

    // ── Serialization helpers ─────────────────────────────────────────────
    template <typename T>
    static void write_val(std::ostream& os, T v) {
        os.write(reinterpret_cast<const char*>(&v), sizeof(T));
    }
    template <typename T>
    static T read_val(std::istream& is) {
        T v;
        is.read(reinterpret_cast<char*>(&v), sizeof(T));
        return v;
    }
    template <typename T>
    static void write_vec(std::ostream& os, const std::vector<T>& v) {
        auto n = static_cast<uint64_t>(v.size());
        write_val(os, n);
        if (n) os.write(reinterpret_cast<const char*>(v.data()),
                        static_cast<std::streamsize>(n * sizeof(T)));
    }
    template <typename T>
    static void read_vec(std::istream& is, std::vector<T>& v) {
        uint64_t n = read_val<uint64_t>(is);
        v.resize(n);
        if (n) is.read(reinterpret_cast<char*>(v.data()),
                       static_cast<std::streamsize>(n * sizeof(T)));
    }
    template <typename T>
    static size_t vec_bytes(const std::vector<T>& v) noexcept {
        return v.capacity() * sizeof(T) + sizeof(v);
    }
};

} // namespace dat_ac
