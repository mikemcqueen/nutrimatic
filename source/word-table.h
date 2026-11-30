#ifndef NUTRIMATIC_WORD_TABLE_H
#define NUTRIMATIC_WORD_TABLE_H

#include "mapped-file.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// FNV-1a of the word's bytes.
uint64_t word_hash(std::string_view word);

// Words by id: word i is text[offsets[i]] to text[offsets[i + 1]]. `slots`
// is an open-addressed table of a power-of-two size, probed linearly from
// word_hash(), holding word id + 1 per slot, 0 when empty.
struct WordTableView {
    NpyArray<uint32_t> slots;
    uint32_t const* offsets = nullptr;
    char const* text = nullptr;

    std::string_view word(size_t id) const;
    // The word's id, or -1.
    int64_t find(std::string_view word) const;
};

// A WordTableView's arrays, built in memory.
class WordTable {
  public:
    // Room for at most `capacity` words; the slots are the smallest power of
    // two at least twice that.
    explicit WordTable(size_t capacity = 0);

    // The id of `word`, the next id when it's new. Aborts past capacity.
    uint32_t add(std::string_view word);
    int64_t find(std::string_view word) const { return view().find(word); }
    std::string_view word(size_t id) const { return view().word(id); }
    size_t size() const { return offsets_.size() - 1; }

    WordTableView view() const;
    std::vector<uint32_t> const& slots() const { return slots_; }
    std::vector<uint32_t> const& offsets() const { return offsets_; }
    std::string const& text() const { return text_; }

  private:
    size_t capacity_ = 0;
    std::vector<uint32_t> slots_;
    std::vector<uint32_t> offsets_{0};
    std::string text_;
};

#endif
