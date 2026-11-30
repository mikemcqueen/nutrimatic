#include "clue-index.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sys/stat.h>

namespace {

bool read_text(std::filesystem::path const& path, std::string* out,
               std::string* error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        *error = path.string() + ": can't read";
        return false;
    }
    out->assign(std::istreambuf_iterator<char>(in),
                std::istreambuf_iterator<char>());
    return true;
}

// The integer after `"key": ` in metadata.json's text, -1 when missing.
long long metadata_value(std::string const& text, char const* key) {
    size_t const at = text.find(std::string("\"") + key + "\":");
    if (at == std::string::npos) return -1;
    return strtoll(text.c_str() + at + strlen(key) + 3, NULL, 10);
}

bool open_array(std::filesystem::path const& dir, std::string_view name,
                MappedFile* file, auto* array, std::string* error) {
    std::filesystem::path const path = dir / name;
    if (!file->open(path, error)) return false;
    if (npy_array(*file, array, error)) return true;
    *error = path.string() + ": " + *error;
    return false;
}

std::string upper(std::string_view text) {
    std::string out(text);
    for (char& c : out)
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    return out;
}

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}

// The longest pair, both words together, ClueIndex::pair() takes.
constexpr size_t PHRASE_MAX = 64;

// Writes `first` then `second` to `out`.
std::string_view join(std::string_view first, std::string_view second,
                      char* out) {
    first.copy(out, first.size());
    second.copy(out + first.size(), second.size());
    return std::string_view(out, first.size() + second.size());
}

bool word_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
}

// `clue`'s words as clean_words() splits them.
void clue_words(std::string_view clue, std::vector<std::string>* words) {
    words->clear();
    std::string text;
    for (char c : clue)
        if (c != '\'') text += char(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    for (size_t i = 0; i < text.size();) {
        if (!word_char(text[i])) { ++i; continue; }
        size_t j = i;
        while (j < text.size() && word_char(text[j])) ++j;
        words->push_back(text.substr(i, j - i));
        i = j;
    }
}

// The ids in both sorted lists, the smaller galloping through the larger.
void intersect(NpyArray<uint32_t> small, NpyArray<uint32_t> big,
               std::vector<uint32_t>* out) {
    out->clear();
    if (small.size > big.size) std::swap(small, big);
    uint32_t const* from = big.begin();
    for (uint32_t id : small) {
        size_t step = 1;
        uint32_t const* high = from;
        while (high < big.end() && *high < id) {
            from = high;
            high = from + std::min<size_t>(step, size_t(big.end() - from));
            step *= 2;
        }
        from = std::lower_bound(from, high == big.end() ? high : high + 1, id);
        if (from == big.end()) return;
        if (*from == id) out->push_back(id);
    }
}

// `part`'s words, split on single spaces, appended to `out`.
void append_words(std::string_view part,
                  std::vector<std::string_view>* out) {
    for (size_t i = 0;;) {
        size_t const end = std::min(part.find(' ', i), part.size());
        out->push_back(part.substr(i, end - i));
        if (end == part.size()) return;
        i = end + 1;
    }
}

bool contains_run(std::vector<std::string> const& words,
                  std::vector<std::string_view> const& run) {
    for (size_t i = 0; i + run.size() <= words.size(); ++i)
        if (std::equal(run.begin(), run.end(), words.begin() + i))
            return true;
    return false;
}

}  // namespace

bool ClueIndex::open(std::filesystem::path const& cluedata,
                     std::string* error) {
    std::filesystem::path const dir = cluedata.parent_path() / "index";
    std::string metadata;
    if (!read_text(dir / "metadata.json", &metadata, error)) return false;
    if (metadata_value(metadata, "version") != CLUE_INDEX_VERSION) {
        *error = dir.string() + " isn't a version " +
            std::to_string(CLUE_INDEX_VERSION) +
            " clue index; rebuild it with cluer/build_index.py";
        return false;
    }
    struct stat info;
    if (stat(cluedata.c_str(), &info) != 0) {
        *error = cluedata.string() + ": can't stat";
        return false;
    }
    long long const mtime_ns =
        (long long)info.st_mtim.tv_sec * 1000000000LL + info.st_mtim.tv_nsec;
    if (metadata_value(metadata, "source_size") != (long long)info.st_size ||
        metadata_value(metadata, "source_mtime_ns") != mtime_ns) {
        *error = dir.string() + " wasn't built from " + cluedata.string() +
            "; rebuild it with cluer/build_index.py";
        return false;
    }

    if (!data_.open(cluedata, error) ||
        !open_array(dir, "postings.npy", &postings_file_, &postings_, error) ||
        !open_array(dir, "postings_start.npy", &postings_start_file_,
                    &postings_start_, error) ||
        !open_array(dir, "clue_off.npy", &clue_off_file_, &clue_off_, error) ||
        !open_array(dir, "ref_start.npy", &ref_start_file_, &ref_start_,
                    error) ||
        !open_array(dir, "refs.npy", &refs_file_, &refs_, error) ||
        !open_array(dir, "clue_words.npy", &clue_words_file_, &clue_words_,
                    error) ||
        !open_array(dir, "pair_start.npy", &pair_start_file_, &pair_start_,
                    error) ||
        !open_array(dir, "pair_high.npy", &pair_high_file_, &pair_high_,
                    error) ||
        !open_array(dir, "pair_together.npy", &pair_together_file_,
                    &pair_together_, error) ||
        !open_array(dir, "pair_adjacent.npy", &pair_adjacent_file_,
                    &pair_adjacent_, error) ||
        !open_array(dir, "pair_adjacent_short.npy",
                    &pair_adjacent_short_file_, &pair_adjacent_short_,
                    error) ||
        !open_array(dir, "pair_min_words.npy", &pair_min_words_file_,
                    &pair_min_words_, error) ||
        !open_array(dir, "pair_exact.npy", &pair_exact_file_, &pair_exact_,
                    error))
        return false;

    std::string tokens;
    std::string answers;
    if (!read_text(dir / "tokens.txt", &tokens, error) ||
        !read_text(dir / "answers.txt", &answers, error))
        return false;
    words_ = WordTable(
        size_t(std::count(tokens.begin(), tokens.end(), '\n')) + 1);
    for (size_t i = 0; i < tokens.size();) {
        size_t const end = std::min(tokens.find('\n', i), tokens.size());
        words_.add(std::string_view(tokens).substr(i, end - i));
        i = end + 1;
    }
    auto const disagree = [&] {
        *error = dir.string() + ": arrays don't agree; rebuild it";
        return false;
    };
    if (words_.size() + 1 != postings_start_.size ||
        ref_start_.size != clue_off_.size + 1 ||
        postings_start_[0] != 0 || ref_start_[0] != 0 ||
        postings_start_[words_.size()] != postings_.size ||
        ref_start_[clue_off_.size] != refs_.size)
        return disagree();
    for (size_t i = 0; i < words_.size(); ++i)
        if (postings_start_[i] > postings_start_[i + 1]) return disagree();
    for (size_t c = 0; c < clue_off_.size; ++c)
        if (ref_start_[c] > ref_start_[c + 1] ||
            clue_off_[c] >= data_.size() ||
            clue_off_[c] + 1 + uint8_t(data_.data()[clue_off_[c]]) >
                data_.size())
            return disagree();
    for (uint32_t clue : postings_)
        if (clue >= clue_off_.size) return disagree();
    size_t const pairs = pair_high_.size;
    if (clue_words_.size != clue_off_.size ||
        pair_start_.size != words_.size() + 1 || pair_start_[0] != 0 ||
        pair_start_[words_.size()] != pairs ||
        pair_together_.size != pairs || pair_adjacent_.size != pairs ||
        pair_adjacent_short_.size != pairs ||
        pair_min_words_.size != pairs || pair_exact_.size != pairs)
        return disagree();
    for (size_t i = 0; i < words_.size(); ++i)
        if (pair_start_[i] > pair_start_[i + 1]) return disagree();
    for (uint32_t high : pair_high_)
        if (high >= words_.size()) return disagree();

    group_.clear();
    answers_ = WordTable(
        size_t(std::count(answers.begin(), answers.end(), '\n')) + 1);
    answer_names_.clear();
    for (size_t i = 0; i < answers.size();) {
        size_t const end = std::min(answers.find('\n', i), answers.size());
        std::string_view const answer =
            std::string_view(answers).substr(i, end - i);
        uint32_t const id = answers_.add(lower(answer));
        if (id == answer_names_.size()) answer_names_.push_back(upper(answer));
        group_.push_back(id);
        i = end + 1;
    }
    answer_start_.assign(answers_.size() + 1, 0);
    for (uint32_t ref : refs_) {
        if ((ref >> 1) >= group_.size()) {
            *error = dir.string() + ": a reference past the answers";
            return false;
        }
        ++answer_start_[group_[ref >> 1] + 1];
    }
    for (size_t i = 1; i < answer_start_.size(); ++i)
        answer_start_[i] += answer_start_[i - 1];
    std::vector<uint32_t> next(answer_start_.begin(), answer_start_.end() - 1);
    answer_clues_.assign(refs_.size, 0);
    for (uint32_t c = 0; c < clue_off_.size; ++c)
        for (uint32_t r = ref_start_[c]; r < ref_start_[c + 1]; ++r)
            answer_clues_[next[group_[refs_[r] >> 1]]++] = c;
    std::vector<uint32_t> compact;
    std::vector<uint32_t> starts{0};
    for (size_t a = 0; a + 1 < answer_start_.size(); ++a) {
        for (uint32_t i = answer_start_[a]; i < answer_start_[a + 1]; ++i)
            if (compact.size() == starts.back() ||
                compact.back() != answer_clues_[i])
                compact.push_back(answer_clues_[i]);
        starts.push_back(uint32_t(compact.size()));
    }
    answer_clues_ = std::move(compact);
    answer_start_ = std::move(starts);
    return true;
}

NpyArray<uint32_t> ClueIndex::postings(std::string_view word) const {
    return word_postings(words_.find(word));
}

NpyArray<uint32_t> ClueIndex::word_postings(int64_t id) const {
    if (id < 0) return {};
    uint32_t const start = postings_start_[id];
    return {postings_.data + start, postings_start_[id + 1] - start};
}

NpyArray<uint32_t> ClueIndex::answer_clues(std::string_view word) const {
    int64_t const id = answers_.find(word);
    if (id < 0) return {};
    uint32_t const start = answer_start_[id];
    return {answer_clues_.data() + start, answer_start_[id + 1] - start};
}

std::string_view ClueIndex::clue(uint32_t id) const {
    uint32_t const offset = clue_off_[id];
    return std::string_view(data_.data() + offset + 1,
                            uint8_t(data_.data()[offset]));
}

CluePairCounts ClueIndex::pair(std::string_view a, std::string_view b) const {
    CluePairCounts out;
    int64_t const id_a = words_.find(a);
    int64_t const id_b = words_.find(b);
    NpyArray<uint32_t> const clues_a = word_postings(id_a);
    NpyArray<uint32_t> const clues_b = word_postings(id_b);
    out.clues_a = uint32_t(clues_a.size);
    out.clues_b = uint32_t(clues_b.size);

    std::vector<uint32_t> shared;
    auto const answer_side = [&](std::string_view answer,
                                 NpyArray<uint32_t> other_clues) {
        intersect(answer_clues(answer), other_clues, &shared);
        out.answer_links += uint32_t(shared.size());
        for (uint32_t id : shared) {
            uint32_t const words = clue_words_[id];
            out.answer_exact += words == 1;
            if (out.answer_min_words == 0 || words < out.answer_min_words)
                out.answer_min_words = words;
        }
    };
    answer_side(a, clues_b);
    answer_side(b, clues_a);

    if (a.size() + b.size() > PHRASE_MAX) {
        fprintf(stderr, "clue index: pair %.*s,%.*s is over %zu letters\n",
                int(a.size()), a.data(), int(b.size()), b.data(), PHRASE_MAX);
        std::abort();
    }
    char ab_text[PHRASE_MAX];
    char ba_text[PHRASE_MAX];
    std::string_view const ab = join(a, b, ab_text);
    std::string_view const ba = join(b, a, ba_text);
    out.phrase_answer = uint32_t(answer_clues(ab).size);
    if (ba != ab) out.phrase_answer += uint32_t(answer_clues(ba).size);

    if (id_a < 0 || id_b < 0 || id_a == id_b) return out;
    size_t const low = size_t(std::min(id_a, id_b));
    uint32_t const high = uint32_t(std::max(id_a, id_b));
    uint32_t const* const first = pair_high_.begin() + pair_start_[low];
    uint32_t const* const last = pair_high_.begin() + pair_start_[low + 1];
    uint32_t const* const found = std::lower_bound(first, last, high);
    if (found == last || *found != high) return out;
    size_t const i = size_t(found - pair_high_.begin());
    out.together = pair_together_[i];
    out.adjacent = pair_adjacent_[i];
    out.adjacent_short = pair_adjacent_short_[i];
    out.min_words = pair_min_words_[i];
    out.exact = pair_exact_[i];
    return out;
}

void ClueIndex::answers(std::string_view a, std::string_view b,
                        ClueMatch match,
                        std::vector<std::string_view>* out) const {
    out->clear();
    std::vector<std::string_view> ab;
    append_words(a, &ab);
    size_t const a_words = ab.size();
    append_words(b, &ab);
    std::vector<std::string_view> ba(ab.begin() + a_words, ab.end());
    ba.insert(ba.end(), ab.begin(), ab.begin() + a_words);

    std::vector<NpyArray<uint32_t>> lists;
    for (std::string_view word : ab) {
        NpyArray<uint32_t> const list = postings(word);
        if (list.size == 0) return;
        lists.push_back(list);
    }
    std::sort(lists.begin(), lists.end(),
              [](NpyArray<uint32_t> x, NpyArray<uint32_t> y) {
                  return x.size < y.size;
              });
    std::vector<uint32_t> shared(lists[0].begin(), lists[0].end());
    std::vector<uint32_t> next;
    for (size_t i = 1; i < lists.size() && !shared.empty(); ++i) {
        intersect({shared.data(), shared.size()}, lists[i], &next);
        shared.swap(next);
    }

    std::vector<std::string> words;
    std::vector<uint32_t> found;
    for (uint32_t id : shared) {
        if (match == ClueMatch::exact) {
            clue_words(clue(id), &words);
            if (!std::equal(words.begin(), words.end(), ab.begin(), ab.end()) &&
                !std::equal(words.begin(), words.end(), ba.begin(), ba.end()))
                continue;
        } else if (match == ClueMatch::adjacent) {
            clue_words(clue(id), &words);
            if (!contains_run(words, ab) && !contains_run(words, ba))
                continue;
        }
        for (uint32_t r = ref_start_[id]; r < ref_start_[id + 1]; ++r)
            found.push_back(group_[refs_[r] >> 1]);
    }
    std::sort(found.begin(), found.end());
    found.erase(std::unique(found.begin(), found.end()), found.end());
    for (uint32_t answer : found) out->push_back(answer_names_[answer]);
}
