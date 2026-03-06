#include "datac/double_array_aho_corasick.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <queue>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace datac {
namespace {

struct TrieNode {
    std::vector<std::pair<std::uint16_t, std::uint32_t>> children;
    std::vector<std::uint32_t> output_pattern_ids;
    std::uint32_t fail = 0;
    std::uint32_t depth = 0;
};

}  // namespace

class AutomatonBuilder {
public:
    DoubleArrayAhoCorasick Build(const std::vector<std::string>& patterns,
                                 const BuildOptions& options) {
        options_ = options;
        patterns_ = patterns;
        pattern_lengths_.assign(patterns.size(), 0);
        trie_.clear();
        trie_.emplace_back();
        pending_base_.clear();
        transition_count_ = 0;
        max_pattern_length_ = 0;

        InsertPatterns();
        BuildFailureLinks();
        AssignDoubleArrayIndices();
        return MaterializeAutomaton();
    }

private:
    void InsertPatterns() {
        for (std::uint32_t pattern_id = 0; pattern_id < patterns_.size(); ++pattern_id) {
            const std::string& pattern = patterns_[pattern_id];
            if (pattern.empty()) {
                throw std::invalid_argument("empty patterns are not supported");
            }

            pattern_lengths_[pattern_id] = static_cast<std::uint32_t>(pattern.size());
            max_pattern_length_ = std::max(max_pattern_length_, pattern.size());

            std::uint32_t node = 0;
            for (unsigned char byte : pattern) {
                const std::uint16_t code = static_cast<std::uint16_t>(byte) + 1U;
                node = InsertEdge(node, code);
            }
            trie_[node].output_pattern_ids.push_back(pattern_id);
        }
    }

    std::uint32_t InsertEdge(std::uint32_t node, std::uint16_t code) {
        const auto& current_children = trie_[node].children;
        auto it = std::lower_bound(
            current_children.begin(), current_children.end(), code,
            [](const std::pair<std::uint16_t, std::uint32_t>& item, std::uint16_t value) {
                return item.first < value;
            });

        if (it != current_children.end() && it->first == code) {
            return it->second;
        }

        const std::size_t insert_index =
            static_cast<std::size_t>(std::distance(current_children.begin(), it));

        const std::uint32_t next = static_cast<std::uint32_t>(trie_.size());
        trie_.push_back(TrieNode{});
        trie_.back().depth = trie_[node].depth + 1U;
        auto& children = trie_[node].children;
        children.insert(children.begin() + static_cast<std::ptrdiff_t>(insert_index), {code, next});
        ++transition_count_;
        return next;
    }

    void BuildFailureLinks() {
        std::queue<std::uint32_t> queue;

        for (const auto& child : trie_[0].children) {
            trie_[child.second].fail = 0;
            queue.push(child.second);
        }

        while (!queue.empty()) {
            const std::uint32_t current = queue.front();
            queue.pop();

            for (const auto& edge : trie_[current].children) {
                const std::uint16_t code = edge.first;
                const std::uint32_t child = edge.second;

                std::uint32_t failure = trie_[current].fail;
                while (failure != 0 && FindChild(failure, code) == 0) {
                    failure = trie_[failure].fail;
                }

                const std::uint32_t next = FindChild(failure, code);
                if (next != 0) {
                    trie_[child].fail = next;
                } else {
                    trie_[child].fail = 0;
                }
                queue.push(child);
            }
        }
    }

    std::uint32_t FindChild(std::uint32_t node, std::uint16_t code) const {
        const auto& children = trie_[node].children;
        auto it = std::lower_bound(
            children.begin(), children.end(), code,
            [](const std::pair<std::uint16_t, std::uint32_t>& item, std::uint16_t value) {
                return item.first < value;
            });

        if (it != children.end() && it->first == code) {
            return it->second;
        }
        return 0;
    }

    void AssignDoubleArrayIndices() {
        trie_to_dat_.assign(trie_.size(), 0);
        occupied_.assign(2, false);
        occupied_[DoubleArrayAhoCorasick::kRootIndex] = true;

        trie_to_dat_[0] = DoubleArrayAhoCorasick::kRootIndex;
        max_dat_index_ = DoubleArrayAhoCorasick::kRootIndex;
        next_base_hint_ = 1;

        std::queue<std::uint32_t> queue;
        queue.push(0);

        while (!queue.empty()) {
            const std::uint32_t trie_node = queue.front();
            queue.pop();

            const std::uint32_t dat_index = trie_to_dat_[trie_node];
            const auto& children = trie_[trie_node].children;
            if (children.empty()) {
                continue;
            }

            std::vector<std::uint16_t> codes;
            codes.reserve(children.size());
            for (const auto& edge : children) {
                codes.push_back(edge.first);
            }

            const std::uint32_t base = FindBase(codes);
            EnsureArraySize(base + codes.back());
            pending_base_.push_back({dat_index, base});

            for (const auto& edge : children) {
                const std::uint32_t child_index = base + edge.first;
                occupied_[child_index] = true;
                trie_to_dat_[edge.second] = child_index;
                max_dat_index_ = std::max(max_dat_index_, child_index);
                queue.push(edge.second);
            }
        }
    }

    std::uint32_t FindBase(const std::vector<std::uint16_t>& codes) {
        if (codes.empty()) {
            return 0;
        }

        std::uint32_t candidate = std::max<std::uint32_t>(1, next_base_hint_);
        while (true) {
            candidate = FindNextAvailableSlot(candidate, codes.front());
            EnsureArraySize(candidate + codes.back());

            bool fits = true;
            for (std::uint16_t code : codes) {
                if (occupied_[candidate + code]) {
                    fits = false;
                    break;
                }
            }
            if (fits) {
                next_base_hint_ = candidate;
                return candidate;
            }
            ++candidate;
        }
    }

    std::uint32_t FindNextAvailableSlot(std::uint32_t candidate, std::uint16_t first_code) {
        EnsureArraySize(candidate + first_code);
        while (occupied_[candidate + first_code]) {
            ++candidate;
            EnsureArraySize(candidate + first_code);
        }
        return candidate;
    }

    void EnsureArraySize(std::uint32_t index) {
        if (index < occupied_.size()) {
            return;
        }

        const std::size_t new_size =
            std::max<std::size_t>(occupied_.size() * 2, static_cast<std::size_t>(index) + 1U);
        occupied_.resize(new_size, false);
    }

    DoubleArrayAhoCorasick MaterializeAutomaton() {
        DoubleArrayAhoCorasick automaton;
        automaton.options_ = options_;
        automaton.patterns_ = patterns_;
        automaton.pattern_lengths_ = pattern_lengths_;

        const std::size_t array_size = static_cast<std::size_t>(max_dat_index_) + 1U;
        automaton.base_.assign(array_size, 0);
        automaton.check_.assign(array_size, 0);
        automaton.fail_.assign(array_size, 0);
        automaton.output_links_.assign(array_size, 0);
        automaton.terminal_offsets_.assign(array_size, 0);
        automaton.terminal_counts_.assign(array_size, 0);

        for (const auto& base_entry : pending_base_) {
            automaton.base_[base_entry.first] = base_entry.second;
        }

        for (std::uint32_t trie_node = 0; trie_node < trie_.size(); ++trie_node) {
            const std::uint32_t dat_index = trie_to_dat_[trie_node];
            for (const auto& edge : trie_[trie_node].children) {
                const std::uint32_t child_index = trie_to_dat_[edge.second];
                automaton.check_[child_index] = dat_index;
            }
        }

        std::uint32_t output_cursor = 0;
        for (std::uint32_t trie_node = 0; trie_node < trie_.size(); ++trie_node) {
            const std::uint32_t dat_index = trie_to_dat_[trie_node];
            automaton.fail_[dat_index] = trie_to_dat_[trie_[trie_node].fail];

            if (!trie_[trie_node].output_pattern_ids.empty()) {
                automaton.terminal_offsets_[dat_index] = output_cursor;
                automaton.terminal_counts_[dat_index] =
                    static_cast<std::uint32_t>(trie_[trie_node].output_pattern_ids.size());
                output_cursor += automaton.terminal_counts_[dat_index];
                automaton.terminal_pattern_ids_.insert(
                    automaton.terminal_pattern_ids_.end(),
                    trie_[trie_node].output_pattern_ids.begin(),
                    trie_[trie_node].output_pattern_ids.end());
            }

            std::uint32_t suffix = trie_[trie_node].fail;
            while (suffix != 0 && trie_[suffix].output_pattern_ids.empty()) {
                suffix = trie_[suffix].fail;
            }
            if (suffix != 0) {
                automaton.output_links_[dat_index] = trie_to_dat_[suffix];
            }
        }

        if (options_.enable_dense_dfa) {
            const std::size_t stride = DoubleArrayAhoCorasick::kAlphabetSize;
            automaton.dense_dfa_.assign(array_size * stride, DoubleArrayAhoCorasick::kRootIndex);

            std::vector<std::uint32_t> order;
            order.reserve(trie_.size());
            std::queue<std::uint32_t> queue;
            queue.push(0);
            while (!queue.empty()) {
                const std::uint32_t trie_node = queue.front();
                queue.pop();
                order.push_back(trie_to_dat_[trie_node]);
                for (const auto& edge : trie_[trie_node].children) {
                    queue.push(edge.second);
                }
            }

            for (std::uint32_t state : order) {
                for (std::uint32_t byte = 0; byte < DoubleArrayAhoCorasick::kAlphabetSize; ++byte) {
                    const std::uint32_t direct = automaton.DirectChild(
                        state, static_cast<std::uint8_t>(byte));
                    const std::size_t index = static_cast<std::size_t>(state) * stride + byte;
                    if (direct != 0) {
                        automaton.dense_dfa_[index] = direct;
                    } else if (state == DoubleArrayAhoCorasick::kRootIndex) {
                        automaton.dense_dfa_[index] = DoubleArrayAhoCorasick::kRootIndex;
                    } else {
                        automaton.dense_dfa_[index] = automaton.dense_dfa_[
                            static_cast<std::size_t>(automaton.fail_[state]) * stride + byte];
                    }
                }
            }
        }

        automaton.stats_.pattern_count = patterns_.size();
        automaton.stats_.state_count = trie_.size();
        automaton.stats_.array_size = array_size;
        automaton.stats_.transition_count = transition_count_;
        automaton.stats_.max_pattern_length = max_pattern_length_;
        automaton.stats_.base_bytes = automaton.base_.size() * sizeof(std::uint32_t);
        automaton.stats_.check_bytes = automaton.check_.size() * sizeof(std::uint32_t);
        automaton.stats_.fail_bytes = automaton.fail_.size() * sizeof(std::uint32_t);
        automaton.stats_.output_bytes =
            automaton.output_links_.size() * sizeof(std::uint32_t) +
            automaton.terminal_offsets_.size() * sizeof(std::uint32_t) +
            automaton.terminal_counts_.size() * sizeof(std::uint32_t) +
            automaton.terminal_pattern_ids_.size() * sizeof(std::uint32_t);
        automaton.stats_.dfa_bytes = automaton.dense_dfa_.size() * sizeof(std::uint32_t);

        return automaton;
    }

    BuildOptions options_;
    std::vector<std::string> patterns_;
    std::vector<std::uint32_t> pattern_lengths_;
    std::vector<TrieNode> trie_;
    std::vector<std::uint32_t> trie_to_dat_;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> pending_base_;
    std::vector<bool> occupied_;

    std::size_t transition_count_ = 0;
    std::size_t max_pattern_length_ = 0;
    std::uint32_t max_dat_index_ = 0;
    std::uint32_t next_base_hint_ = 1;
};

DoubleArrayAhoCorasick DoubleArrayAhoCorasick::Build(const std::vector<std::string>& patterns,
                                                     const BuildOptions& options) {
    AutomatonBuilder builder;
    return builder.Build(patterns, options);
}

std::uint32_t DoubleArrayAhoCorasick::DirectChild(std::uint32_t state,
                                                  std::uint8_t byte) const noexcept {
    if (state == 0 || state >= base_.size()) {
        return 0;
    }

    const std::uint32_t base = base_[state];
    if (base == 0) {
        return 0;
    }

    const std::uint32_t index = base + static_cast<std::uint32_t>(byte) + 1U;
    if (index < check_.size() && check_[index] == state) {
        return index;
    }
    return 0;
}

bool DoubleArrayAhoCorasick::IsTerminalState(std::uint32_t state) const noexcept {
    return state < terminal_counts_.size() && terminal_counts_[state] != 0;
}

std::uint32_t DoubleArrayAhoCorasick::Step(std::uint32_t state, std::uint8_t byte) const noexcept {
    if (!dense_dfa_.empty()) {
        return dense_dfa_[static_cast<std::size_t>(state) * kAlphabetSize + byte];
    }

    if (state == 0) {
        state = root_index_;
    }

    std::uint32_t next = DirectChild(state, byte);
    while (next == 0 && state != root_index_) {
        state = fail_[state];
        next = DirectChild(state, byte);
    }

    return next == 0 ? root_index_ : next;
}

std::vector<Match> DoubleArrayAhoCorasick::FindAll(std::string_view text) const {
    std::vector<Match> matches;
    matches.reserve(text.size() / 8U + 1U);
    Scan(text, [&matches](const Match& match) { matches.push_back(match); });
    return matches;
}

bool DoubleArrayAhoCorasick::ContainsAny(std::string_view text) const {
    std::uint32_t state = root_index_;
    for (unsigned char byte : text) {
        state = Step(state, byte);
        if (IsTerminalState(state)) {
            return true;
        }
        if (state < output_links_.size() && output_links_[state] != 0) {
            return true;
        }
    }
    return false;
}

bool DoubleArrayAhoCorasick::Validate() const {
    if (root_index_ != kRootIndex || base_.size() != check_.size() || base_.size() != fail_.size() ||
        base_.size() != output_links_.size() || base_.size() != terminal_offsets_.size() ||
        base_.size() != terminal_counts_.size()) {
        return false;
    }

    if (dense_dfa_enabled() &&
        dense_dfa_.size() != base_.size() * static_cast<std::size_t>(kAlphabetSize)) {
        return false;
    }

    for (std::size_t state = 1; state < base_.size(); ++state) {
        if (state != root_index_ && check_[state] == 0 && fail_[state] != 0) {
            return false;
        }

        if (output_links_[state] != 0 && !IsTerminalState(output_links_[state])) {
            return false;
        }

        if (IsTerminalState(state)) {
            const std::uint32_t offset = terminal_offsets_[state];
            const std::uint32_t count = terminal_counts_[state];
            if (offset + count > terminal_pattern_ids_.size()) {
                return false;
            }
            for (std::uint32_t i = 0; i < count; ++i) {
                if (terminal_pattern_ids_[offset + i] >= patterns_.size()) {
                    return false;
                }
            }
        }

        if (dense_dfa_enabled() && check_[state] != 0) {
            for (std::uint32_t byte = 0; byte < kAlphabetSize; ++byte) {
                std::uint32_t sparse_state = static_cast<std::uint32_t>(state);
                std::uint32_t expected = DirectChild(sparse_state, static_cast<std::uint8_t>(byte));
                while (expected == 0 && sparse_state != root_index_) {
                    sparse_state = fail_[sparse_state];
                    expected = DirectChild(sparse_state, static_cast<std::uint8_t>(byte));
                }
                if (expected == 0) {
                    expected = root_index_;
                }
                const std::uint32_t actual =
                    dense_dfa_[state * static_cast<std::size_t>(kAlphabetSize) + byte];
                if (expected != actual) {
                    return false;
                }
            }
        }
    }

    return true;
}

}  // namespace datac
