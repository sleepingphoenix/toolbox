#ifndef DATAC_DOUBLE_ARRAY_AHO_CORASICK_H_
#define DATAC_DOUBLE_ARRAY_AHO_CORASICK_H_

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace datac {

struct BuildOptions {
    bool enable_dense_dfa = false;
};

struct Match {
    std::uint32_t pattern_id = 0;
    std::size_t start = 0;
    std::size_t end = 0;

    bool operator==(const Match& other) const {
        return pattern_id == other.pattern_id && start == other.start && end == other.end;
    }
};

struct AutomatonStats {
    std::size_t pattern_count = 0;
    std::size_t state_count = 0;
    std::size_t array_size = 0;
    std::size_t transition_count = 0;
    std::size_t max_pattern_length = 0;
    std::size_t base_bytes = 0;
    std::size_t check_bytes = 0;
    std::size_t fail_bytes = 0;
    std::size_t output_bytes = 0;
    std::size_t dfa_bytes = 0;
};

class DoubleArrayAhoCorasick {
public:
    static constexpr std::uint32_t kRootIndex = 1;
    static constexpr std::uint32_t kAlphabetSize = 256;

    static DoubleArrayAhoCorasick Build(const std::vector<std::string>& patterns,
                                        const BuildOptions& options = {});

    DoubleArrayAhoCorasick() = default;

    [[nodiscard]] std::vector<Match> FindAll(std::string_view text) const;
    [[nodiscard]] bool ContainsAny(std::string_view text) const;
    [[nodiscard]] bool Validate() const;

    [[nodiscard]] std::uint32_t pattern_count() const noexcept {
        return static_cast<std::uint32_t>(patterns_.size());
    }

    [[nodiscard]] const std::string& pattern(std::uint32_t pattern_id) const {
        if (pattern_id >= patterns_.size()) {
            throw std::out_of_range("pattern_id is out of range");
        }
        return patterns_[pattern_id];
    }

    [[nodiscard]] const AutomatonStats& stats() const noexcept {
        return stats_;
    }

    [[nodiscard]] bool dense_dfa_enabled() const noexcept {
        return !dense_dfa_.empty();
    }

    [[nodiscard]] std::uint32_t Step(std::uint32_t state, std::uint8_t byte) const noexcept;

    template <typename Callback>
    void Scan(std::string_view text, Callback&& callback) const {
        std::uint32_t state = root_index_;
        for (std::size_t i = 0; i < text.size(); ++i) {
            state = Step(state, static_cast<std::uint8_t>(text[i]));
            EmitMatches(state, i + 1, callback);
        }
    }

private:
    friend class AutomatonBuilder;

    [[nodiscard]] std::uint32_t DirectChild(std::uint32_t state, std::uint8_t byte) const noexcept;
    [[nodiscard]] bool IsTerminalState(std::uint32_t state) const noexcept;

    template <typename Callback>
    void EmitMatches(std::uint32_t state, std::size_t end_offset, Callback&& callback) const {
        if (state == 0 || state >= terminal_offsets_.size()) {
            return;
        }

        if (IsTerminalState(state)) {
            EmitTerminalState(state, end_offset, callback);
        }

        std::uint32_t suffix = output_links_[state];
        while (suffix != 0) {
            EmitTerminalState(suffix, end_offset, callback);
            suffix = output_links_[suffix];
        }
    }

    template <typename Callback>
    void EmitTerminalState(std::uint32_t state, std::size_t end_offset, Callback&& callback) const {
        const std::uint32_t offset = terminal_offsets_[state];
        const std::uint32_t count = terminal_counts_[state];
        for (std::uint32_t i = 0; i < count; ++i) {
            const std::uint32_t pattern_id = terminal_pattern_ids_[offset + i];
            const std::size_t length = pattern_lengths_[pattern_id];
            callback(Match{pattern_id, end_offset - length, end_offset});
        }
    }

    BuildOptions options_;
    AutomatonStats stats_;

    std::vector<std::uint32_t> base_;
    std::vector<std::uint32_t> check_;
    std::vector<std::uint32_t> fail_;
    std::vector<std::uint32_t> output_links_;

    std::vector<std::uint32_t> terminal_offsets_;
    std::vector<std::uint32_t> terminal_counts_;
    std::vector<std::uint32_t> terminal_pattern_ids_;

    std::vector<std::uint32_t> dense_dfa_;
    std::vector<std::uint32_t> pattern_lengths_;
    std::vector<std::string> patterns_;

    std::uint32_t root_index_ = kRootIndex;
};

}  // namespace datac

#endif  // DATAC_DOUBLE_ARRAY_AHO_CORASICK_H_
