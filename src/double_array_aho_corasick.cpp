#include "ac/double_array_aho_corasick.h"

#include <algorithm>
#include <cstdint>
#include <queue>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ac {

namespace {

struct TrieNode {
    std::unordered_map<std::uint16_t, int> children;
    std::vector<std::uint32_t> outputs;
};

}  // namespace

void DoubleArrayAhoCorasick::Reset() {
    base_.clear();
    check_.clear();
    fail_.clear();
    output_link_.clear();
    outputs_.clear();
    patterns_.clear();
    pattern_lengths_.clear();
    state_count_ = 0;
    transition_count_ = 0;
    built_ = false;
}

void DoubleArrayAhoCorasick::EnsureCapacity(std::size_t index) {
    if (index < base_.size()) {
        return;
    }
    std::size_t new_size = base_.empty() ? 1024 : base_.size();
    while (new_size <= index) {
        new_size *= 2;
    }
    base_.resize(new_size, 0);
    check_.resize(new_size, 0);
    fail_.resize(new_size, 0);
    output_link_.resize(new_size, 0);
    outputs_.resize(new_size);
}

bool DoubleArrayAhoCorasick::HasTransition(int state, std::uint16_t code) const noexcept {
    if (state <= 0 || static_cast<std::size_t>(state) >= base_.size()) {
        return false;
    }
    const std::int64_t index = static_cast<std::int64_t>(base_[state]) + code;
    return index > 0 && static_cast<std::size_t>(index) < check_.size() && check_[index] == state;
}

int DoubleArrayAhoCorasick::NextTransition(int state, std::uint16_t code) const noexcept {
    if (state <= 0 || static_cast<std::size_t>(state) >= base_.size()) {
        return 0;
    }
    const std::int64_t index = static_cast<std::int64_t>(base_[state]) + code;
    if (index > 0 && static_cast<std::size_t>(index) < check_.size() && check_[index] == state) {
        return static_cast<int>(index);
    }
    return 0;
}

int DoubleArrayAhoCorasick::FindBase(const std::vector<std::uint16_t>& codes, std::size_t* next_search_pos) {
    if (codes.empty()) {
        return 0;
    }

    const std::uint16_t min_code = codes.front();
    std::size_t pos = std::max<std::size_t>(1, *next_search_pos);
    if (pos < min_code) {
        pos = min_code;
    }

    for (;; ++pos) {
        EnsureCapacity(pos + 256);
        if (check_[pos] != 0) {
            continue;
        }

        const int base_value = static_cast<int>(pos) - static_cast<int>(min_code);
        if (base_value <= 0) {
            continue;
        }

        bool ok = true;
        for (const std::uint16_t code : codes) {
            const std::size_t index = static_cast<std::size_t>(base_value + code);
            EnsureCapacity(index);
            if (check_[index] != 0) {
                ok = false;
                break;
            }
        }

        if (ok) {
            *next_search_pos = pos + 1;
            return base_value;
        }
    }
}

bool DoubleArrayAhoCorasick::Build(const std::vector<std::string>& patterns, std::string* error_message) {
    Reset();
    if (patterns.empty()) {
        if (error_message != nullptr) {
            *error_message = "Pattern list is empty.";
        }
        return false;
    }

    patterns_ = patterns;
    pattern_lengths_.reserve(patterns.size());

    std::vector<TrieNode> trie(1);
    trie.reserve(patterns.size() * 2);

    for (std::size_t pattern_id = 0; pattern_id < patterns.size(); ++pattern_id) {
        const std::string& pattern = patterns[pattern_id];
        if (pattern.empty()) {
            if (error_message != nullptr) {
                *error_message = "Empty pattern is not supported.";
            }
            Reset();
            return false;
        }
        pattern_lengths_.push_back(static_cast<std::uint32_t>(pattern.size()));

        int node = 0;
        for (unsigned char byte : pattern) {
            const std::uint16_t code = static_cast<std::uint16_t>(byte) + 1U;
            auto it = trie[node].children.find(code);
            if (it == trie[node].children.end()) {
                const int new_node = static_cast<int>(trie.size());
                trie[node].children.emplace(code, new_node);
                trie.emplace_back();
                node = new_node;
            } else {
                node = it->second;
            }
        }
        trie[node].outputs.push_back(static_cast<std::uint32_t>(pattern_id));
    }

    EnsureCapacity(1024);
    check_[kRootIndex] = kRootIndex;
    fail_[kRootIndex] = kRootIndex;
    output_link_[kRootIndex] = 0;

    std::vector<int> trie_to_dat(trie.size(), 0);
    trie_to_dat[0] = kRootIndex;

    std::queue<int> build_queue;
    build_queue.push(0);

    std::size_t max_used_index = static_cast<std::size_t>(kRootIndex);
    std::size_t next_search_pos = 2;

    while (!build_queue.empty()) {
        const int trie_node = build_queue.front();
        build_queue.pop();

        const int dat_state = trie_to_dat[trie_node];
        outputs_[dat_state] = trie[trie_node].outputs;

        if (trie[trie_node].children.empty()) {
            continue;
        }

        std::vector<std::uint16_t> codes;
        codes.reserve(trie[trie_node].children.size());
        for (const auto& [code, _] : trie[trie_node].children) {
            (void)_;
            codes.push_back(code);
        }
        std::sort(codes.begin(), codes.end());

        const int base_value = FindBase(codes, &next_search_pos);
        base_[dat_state] = base_value;

        // Traverse children in sorted order for deterministic layout.
        for (const std::uint16_t code : codes) {
            const int child_trie_node = trie[trie_node].children.at(code);
            const std::size_t child_dat_state = static_cast<std::size_t>(base_value + code);
            EnsureCapacity(child_dat_state);

            check_[child_dat_state] = dat_state;
            trie_to_dat[child_trie_node] = static_cast<int>(child_dat_state);
            max_used_index = std::max(max_used_index, child_dat_state);
            ++transition_count_;
            build_queue.push(child_trie_node);
        }
    }

    std::queue<int> fail_queue;
    for (const auto& [code, child_trie] : trie[0].children) {
        (void)code;
        const int child_dat = trie_to_dat[child_trie];
        fail_[child_dat] = kRootIndex;
        output_link_[child_dat] = 0;
        fail_queue.push(child_trie);
    }

    while (!fail_queue.empty()) {
        const int trie_node = fail_queue.front();
        fail_queue.pop();

        const int dat_state = trie_to_dat[trie_node];
        for (const auto& [code, child_trie] : trie[trie_node].children) {
            const int child_dat = trie_to_dat[child_trie];
            fail_queue.push(child_trie);

            int fallback = fail_[dat_state];
            while (fallback != kRootIndex && !HasTransition(fallback, code)) {
                fallback = fail_[fallback];
            }

            const int candidate = NextTransition(fallback, code);
            if (candidate != 0 && candidate != child_dat) {
                fail_[child_dat] = candidate;
            } else {
                fail_[child_dat] = kRootIndex;
            }

            const int f = fail_[child_dat];
            if (!outputs_[f].empty()) {
                output_link_[child_dat] = f;
            } else {
                output_link_[child_dat] = output_link_[f];
            }
        }
    }

    const std::size_t final_size = max_used_index + 257;
    if (final_size < base_.size()) {
        base_.resize(final_size);
        check_.resize(final_size);
        fail_.resize(final_size);
        output_link_.resize(final_size);
        outputs_.resize(final_size);
    }

    state_count_ = trie.size();
    built_ = true;
    return true;
}

std::vector<DoubleArrayAhoCorasick::Match> DoubleArrayAhoCorasick::FindAll(std::string_view text) const {
    std::vector<Match> matches;
    if (!built_) {
        return matches;
    }

    int state = kRootIndex;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const std::uint16_t code = static_cast<std::uint16_t>(
                                       static_cast<unsigned char>(text[i])) +
                                   1U;

        while (state != kRootIndex && !HasTransition(state, code)) {
            state = fail_[state];
        }

        const int next = NextTransition(state, code);
        if (next != 0) {
            state = next;
        } else {
            state = kRootIndex;
        }

        if (!outputs_[state].empty()) {
            for (const std::uint32_t pattern_id : outputs_[state]) {
                const std::size_t length = pattern_lengths_[pattern_id];
                matches.push_back(Match{pattern_id, i + 1 - length, i + 1});
            }
        }

        int output_state = output_link_[state];
        while (output_state != 0) {
            for (const std::uint32_t pattern_id : outputs_[output_state]) {
                const std::size_t length = pattern_lengths_[pattern_id];
                matches.push_back(Match{pattern_id, i + 1 - length, i + 1});
            }
            output_state = output_link_[output_state];
        }
    }
    return matches;
}

std::size_t DoubleArrayAhoCorasick::MemoryBytes() const noexcept {
    std::size_t bytes = 0;
    bytes += base_.capacity() * sizeof(base_[0]);
    bytes += check_.capacity() * sizeof(check_[0]);
    bytes += fail_.capacity() * sizeof(fail_[0]);
    bytes += output_link_.capacity() * sizeof(output_link_[0]);

    bytes += outputs_.capacity() * sizeof(outputs_[0]);
    for (const auto& out : outputs_) {
        bytes += out.capacity() * sizeof(std::uint32_t);
    }

    bytes += pattern_lengths_.capacity() * sizeof(pattern_lengths_[0]);
    bytes += patterns_.capacity() * sizeof(patterns_[0]);
    for (const auto& pattern : patterns_) {
        bytes += pattern.capacity();
    }
    return bytes;
}

}  // namespace ac

