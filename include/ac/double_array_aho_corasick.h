#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ac {

class DoubleArrayAhoCorasick {
public:
    struct Match {
        std::size_t pattern_id;
        std::size_t start;
        std::size_t end;  // end is exclusive.
    };

    DoubleArrayAhoCorasick() = default;

    // Build automaton from byte patterns. Empty patterns are rejected.
    bool Build(const std::vector<std::string>& patterns, std::string* error_message = nullptr);

    // Find all matches in text. The returned order is by text scan order.
    std::vector<Match> FindAll(std::string_view text) const;

    bool IsBuilt() const noexcept { return built_; }
    std::size_t PatternCount() const noexcept { return patterns_.size(); }
    std::size_t StateCount() const noexcept { return state_count_; }
    std::size_t TransitionCount() const noexcept { return transition_count_; }
    std::size_t MemoryBytes() const noexcept;

    const std::vector<std::string>& Patterns() const noexcept { return patterns_; }

private:
    static constexpr int kRootIndex = 1;

    bool HasTransition(int state, std::uint16_t code) const noexcept;
    int NextTransition(int state, std::uint16_t code) const noexcept;
    void EnsureCapacity(std::size_t index);
    int FindBase(const std::vector<std::uint16_t>& codes, std::size_t* next_search_pos);
    void Reset();

    std::vector<int32_t> base_;
    std::vector<int32_t> check_;
    std::vector<int32_t> fail_;
    std::vector<int32_t> output_link_;
    std::vector<std::vector<std::uint32_t>> outputs_;

    std::vector<std::string> patterns_;
    std::vector<std::uint32_t> pattern_lengths_;

    std::size_t state_count_ = 0;
    std::size_t transition_count_ = 0;
    bool built_ = false;
};

}  // namespace ac

