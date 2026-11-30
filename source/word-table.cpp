#include "word-table.h"

#include <cstdio>
#include <cstdlib>

uint64_t word_hash(std::string_view word) {
    uint64_t hash = 14695981039346656037ULL;
    for (char c : word) hash = (hash ^ uint8_t(c)) * 1099511628211ULL;
    return hash;
}

std::string_view WordTableView::word(size_t id) const {
    return std::string_view(text + offsets[id], offsets[id + 1] - offsets[id]);
}

int64_t WordTableView::find(std::string_view target) const {
    size_t const mask = slots.size - 1;
    for (size_t slot = word_hash(target) & mask; slots[slot] != 0;
         slot = (slot + 1) & mask) {
        size_t const id = slots[slot] - 1;
        if (word(id) == target) return int64_t(id);
    }
    return -1;
}

WordTable::WordTable(size_t capacity) : capacity_(capacity) {
    size_t slots = 1;
    while (slots < 2 * capacity) slots *= 2;
    slots_.assign(slots, 0);
}

uint32_t WordTable::add(std::string_view word) {
    size_t const mask = slots_.size() - 1;
    size_t slot = word_hash(word) & mask;
    for (; slots_[slot] != 0; slot = (slot + 1) & mask) {
        uint32_t const id = slots_[slot] - 1;
        if (this->word(id) == word) return id;
    }
    if (size() == capacity_) {
        fprintf(stderr, "word table: more than %zu words\n", capacity_);
        std::abort();
    }
    uint32_t const id = uint32_t(size());
    text_ += word;
    offsets_.push_back(uint32_t(text_.size()));
    slots_[slot] = id + 1;
    return id;
}

WordTableView WordTable::view() const {
    return {{slots_.data(), slots_.size()}, offsets_.data(), text_.data()};
}
