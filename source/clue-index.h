#ifndef NUTRIMATIC_CLUE_INDEX_H
#define NUTRIMATIC_CLUE_INDEX_H

#include "mapped-file.h"
#include "word-table.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// The index format version ClueIndex reads.
inline constexpr int CLUE_INDEX_VERSION = 5;

// What crossword clues say about a pair of words.
struct CluePairCounts {
    // Clues containing both words.
    uint32_t together = 0;
    // Of those, the clues where the two are adjacent, consecutive words in
    // either order.
    uint32_t adjacent = 0;
    // Clues of answer A containing word B, plus clues of answer B containing
    // word A.
    uint32_t answer_links = 0;
    // Of `together`, the clues that are the two words and nothing else.
    uint32_t exact = 0;
    // Of `adjacent`, the clues of at most three words.
    uint32_t adjacent_short = 0;
    // The fewest words in a clue of `together`, 0 without one.
    uint32_t min_words = 0;
    // Clues whose answer is the two words run together, in either order.
    uint32_t phrase_answer = 0;
    // Of `answer_links`, the clues that are the other word and nothing else.
    uint32_t answer_exact = 0;
    // The fewest words in a clue of `answer_links`, 0 without one.
    uint32_t answer_min_words = 0;
    // Clues containing each word.
    uint32_t clues_a = 0;
    uint32_t clues_b = 0;
};

// How answers() matches a pair's two parts against a clue.
enum class ClueMatch {
    // The clue has every word of the two parts, anywhere, in any order.
    together,
    // The clue's words are the two parts' words, in either order, and
    // nothing else.
    exact,
    // The two parts' words are consecutive clue words, in either order.
    adjacent,
};

// cluer's whole-word clue index (../words/cluer/index.py), as build_index.py
// writes it to the `index` directory beside its cluedata. Words are compared
// as the index sees them: lower case, apostrophes deleted.
class ClueIndex {
  public:
    // Opens the index beside `cluedata`. False, with `*error` set, when it
    // can't be read, isn't CLUE_INDEX_VERSION, or was built from a different
    // cluedata.
    bool open(std::filesystem::path const& cluedata, std::string* error);

    CluePairCounts pair(std::string_view a, std::string_view b) const;

    // Sets `*out` to the distinct answers, upper-cased, of the clues where
    // `a` and `b` match as `match` says. Each part is one or more lower-case
    // words separated by single spaces.
    void answers(std::string_view a, std::string_view b, ClueMatch match,
                 std::vector<std::string_view>* out) const;

  private:
    // The sorted clue ids containing `word`, empty when no clue has it.
    NpyArray<uint32_t> postings(std::string_view word) const;
    // postings() of a word by id, empty for -1.
    NpyArray<uint32_t> word_postings(int64_t id) const;
    // The sorted clue ids whose answer is `word`, lower-case.
    NpyArray<uint32_t> answer_clues(std::string_view word) const;
    std::string_view clue(uint32_t id) const;

    MappedFile data_;
    MappedFile postings_file_;
    MappedFile postings_start_file_;
    MappedFile clue_off_file_;
    NpyArray<uint32_t> postings_;
    NpyArray<uint32_t> postings_start_;
    NpyArray<uint32_t> clue_off_;
    // Each word of tokens.txt, its id its line number.
    WordTable words_;
    // Each distinct answer, lower-cased, to its number. Its clues are
    // answer_start_[number] to answer_start_[number + 1] in answer_clues_.
    WordTable answers_;
    std::vector<uint32_t> answer_start_;
    std::vector<uint32_t> answer_clues_;
    // Each distinct answer, by its answers_ number.
    std::vector<std::string> answer_names_;
    // Clue c's answer references are ref_start_[c] to ref_start_[c + 1] in
    // refs_, each an answers.txt line number shifted left one bit; group_
    // maps that line to its answers_ number.
    MappedFile ref_start_file_;
    MappedFile refs_file_;
    NpyArray<uint32_t> ref_start_;
    NpyArray<uint32_t> refs_;
    std::vector<uint32_t> group_;
    // Each clue's word count.
    MappedFile clue_words_file_;
    NpyArray<uint8_t> clue_words_;
    // Every two words sharing a clue, by lower word id: its pairs are
    // pair_start_[low] to pair_start_[low + 1], sorted by the higher id in
    // pair_high_, each pair's counts at the same position of the arrays
    // after it.
    MappedFile pair_start_file_;
    MappedFile pair_high_file_;
    MappedFile pair_together_file_;
    MappedFile pair_adjacent_file_;
    MappedFile pair_adjacent_short_file_;
    MappedFile pair_min_words_file_;
    MappedFile pair_exact_file_;
    NpyArray<uint32_t> pair_start_;
    NpyArray<uint32_t> pair_high_;
    NpyArray<uint32_t> pair_together_;
    NpyArray<uint16_t> pair_adjacent_;
    NpyArray<uint16_t> pair_adjacent_short_;
    NpyArray<uint8_t> pair_min_words_;
    NpyArray<uint8_t> pair_exact_;
};

#endif
