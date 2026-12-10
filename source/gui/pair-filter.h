#ifndef NUTRIMATIC_GUI_PAIR_FILTER_H
#define NUTRIMATIC_GUI_PAIR_FILTER_H

#include <string>
#include <vector>

#include "app-state.h"
#include "input-source.h"
#include "pfilter-impl.h"
#include "review-kind.h"

// A pfilter call on one input, taking its dictionary and sentence from the
// LetterToolsParams. Its option widgets are an "rw" toggle button setting
// required, greyed out and turned off unless AppState::required_words holds the
// words of sN.required in the seed directory for the sentence N, which run()
// then hands pfilter as its required words, and whose tooltip, shown even while
// greyed out, says so; then a "u:" field with a clear button setting used,
// which the Column adds to its used letters; clearing it counts as Enter. Its
// second row has "m" and "x" fields setting min_letters and max_letters, then a
// "cv" toggle button, starting on, setting cv, then "m" and "x" fields,
// starting at 0.00 and 10.0 and greyed out unless cv is set, setting min_cv and
// max_cv, then an "X" button, greyed out like them, resetting the fields to
// those defaults (see cv_range_input()), then an "ex" toggle button setting
// exact, which requires letters. Its fields set their options when
// apply_fields() is called. While cv is set, items whose ratio lies outside
// [min_cv, max_cv] are hidden (see display_hides()). With cv, which requires
// letters, each kept line is followed by a space and the consonant/vowel ratio
// of the letters its pair leaves (see remaining_cv_ratio()), lowest ratio
// first, as pfilter --cv prints them. Without cv, the kept lines are sorted.
// Its Column's shown pairs can be reviewed, and saved, and its Column hides the
// old pairs (see Column).
struct PairFilter {
  static constexpr bool reads_pairs = true;
  static constexpr bool reads_classified = true;
  static constexpr bool uses_dictionary = true;
  static constexpr bool saveable = true;
  static constexpr bool hides_old_pairs = true;

  ReviewKind review_kind(InputSource const&) const { return ReviewKind::pairs; }

  PairFilter();

  bool run(std::vector<SharedLines> const& inputs,
           LetterToolsParams const& params, Lines* output) const;
  bool render_options(bool* entered);
  bool render_display_options(bool* entered);
  bool apply_fields();
  unsigned display_version() const { return display_version_; }
  bool display_hides(std::string const& value) const;
  std::string used_letters() const { return used; }
  bool uses_required_words() const { return required; }

  bool exact = false;  // --exact
  bool required = false;  // --rw sN.required
  bool cv = true;   // --cv
  int min_letters = PFILTER_DEFAULT_MIN_LETTERS;  // -m
  int min_letters_field = min_letters;
  int max_letters = 0;  // -x, 0 for no limit
  int max_letters_field = max_letters;
  std::string used;
  char used_text[64] = {};
  double min_cv = 0;
  double max_cv = 10;
  char min_cv_text[32];
  char max_cv_text[32];
  unsigned display_version_ = 0;
};

#endif
