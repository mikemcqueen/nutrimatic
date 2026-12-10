#ifndef NUTRIMATIC_GUI_WINDOW_H
#define NUTRIMATIC_GUI_WINDOW_H

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "column.h"
#include "input-source.h"
#include "review.h"

// The top-level pane filling the viewport: a line of seed, letters (l),
// used-letters (u), and new used-letters (u_new) fields splitting its width
// evenly, the seed field followed by an answers (a) dropdown and a per-word max
// length (x) field, then "new" and "YES" checkboxes setting app_state()'s
// new_only and new_keep_yes, "YES" greyed out unless "new" is checked, then a
// BAD checkbox that toggles app_state()'s judged_bad_filter, a sentence (s)
// dropdown of 1-9, and a font size (p) field, then the columns side by side.
// The seed field starts from app_state()'s seed_name and is followed by a
// dropdown arrow listing the selected sentence's pair files for the root typed
// in the field (see list_seeds()), listed again whenever the root changes, then
// a refresh button. Enter in the field loads the file named there, and choosing
// a listed file puts it there and loads it, with its bad bags (see
// AppState::load_seed_and_bad_bags()), keeps only the seed views the columns'
// seed sources name and reads the pair file again when it's newer (see
// AppState::refresh_seed_files()), reloads the loaded dictionaries whose files
// are newer (see AppState::refresh_dictionaries()), and refreshes the required
// words (see AppState::refresh_required_words()); the refresh button lists the
// files again and does the same for the name in the field. The a: dropdown
// shows app_state()'s seed_answers, and choosing an entry stores it there,
// bumping seed_answers_version, and starts finding the seed pairs' answers (see
// AppState::start_seed_answered()); "filtering" is beside it while that runs,
// and "no clues" when the clue index failed to open, which the refresh button
// then lets be opened again. The x: field starts from app_state()'s
// seed_max_length, and Enter in it stores it there; its tooltip says it's the
// per-word max length. The p: field (see font_size_input()) shows ImGui's
// FontSizeBase, rounded, and Enter in it sets FontSizeBase from the next frame;
// it sizes the text everywhere but the columns' ListBoxes, which use their
// columns' p: (see Column). Ctrl+wheel steps the p: of the column whose ListBox
// has keyboard focus, or else FontSizeBase from the next frame, by 1 for each
// whole unit of wheel motion, kept from MIN_FONT_SIZE to MAX_FONT_SIZE. The
// p: label and field's tooltip says what it sizes, its range, and the
// Ctrl+wheel shortcut. Both sizes are kept across sessions (see pgui.cpp).
// The letters fields start from app_state(), and Enter in any of them, or
// toggling "new", stores all three and "new" there and validates them (see
// AppState::validate_letters()), bumping app_state()'s generation when what the
// runs read changed, or its baseline_version when only u: did while "new" is
// checked; then, while "new" is checked, it warns when u_new: holds all of u:,
// as no pair but a YES one can then be new. Toggling "YES" bumps
// baseline_version. The l:, u:, and u_new: fields are framed red while
// app_state()'s letters_valid, used_valid, and new_used_valid are false. The
// dropdown starts from app_state()'s sentence, empty when there is none, and
// choosing a number stores it there, loading its letters (see
// AppState::load_sentence_letters()), refreshing its required words (see
// AppState::refresh_required_words()), listing its pair files, and choosing the
// first of them, if any.
// Left and Right, while a column's ListBox has keyboard focus, move it to the
// ListBox of the nearest column that shows one on that side (see
// ListBox::focus()).
// Shift+R, while a column's ListBox has keyboard focus, opens a Review of the
// items it shows, when its command can review them from its source (see
// Command::review_kind()), its output is up to date, and a sentence is
// selected, and otherwise says why on stderr; once a Review of pairs records
// verdicts, app_state()'s classified_version goes up, and once a Review of
// words records them, the loaded dictionaries are refreshed (see
// AppState::refresh_dictionaries()). Keyboard focus returns to the column's
// ListBox when the Review closes. Tapping Alt doesn't move keyboard focus, so
// the Alt release that follows Alt-Tab back into the window leaves it in
// place. A request to close pgui goes through the open Review, if any (see
// Review::request_close()).
class Window {
 public:
  Window();

  void render();

  // Appends `column` and returns its identifier. References from
  // get_column() are invalidated.
  ColumnIdentifier add_column(Column column);

  // The number of columns; identifiers run from 0 to one less.
  int column_count() const { return static_cast<int>(columns_.size()); }

  // The column with identifier `id`, which must be less than column_count().
  Column& get_column(ColumnIdentifier id) { return columns_[id]; }

  // The judge column, of which there is at most one.
  std::optional<ColumnIdentifier> judge() const { return judge_; }

  // Makes column `id` the judge when there is none, or none when it is the
  // judge. When another column is the judge, leaves it so and flashes it
  // instead (see judge_flashing()).
  void toggle_judge(ColumnIdentifier id);

  // Whether the judge is flashing, which it does for a moment after a
  // refused toggle_judge().
  bool judge_flashing() const;

  // Asks to close pgui; closed() says once it may.
  void request_close();
  bool closed() const { return closed_; }

  // Whether a column or the Review is still running something.
  bool running() const;

  // Stops the columns' runs, waits for them and any SUBMIT, and closes the
  // Review.
  void stop();

 private:
  // Sets seed_names_ to the sorted names of the files in app_state()'s
  // seed_directory named R.sN or R.sN.*, R being seed_root_ and N sentence_;
  // none without a sentence or a root.
  void list_seeds();

  // Opens a Review of column `id`; see the class comment.
  void open_review(ColumnIdentifier id);

  std::vector<Column> columns_;
  char seed_[256] = {};
  // The part of seed_ before its first '.', which list_seeds() lists for.
  std::string seed_root_;
  std::vector<std::string> seed_names_;
  int seed_max_length_;
  char letters_[256] = {};
  char used_letters_[256] = {};
  char new_used_letters_[256] = {};
  int sentence_;
  // Ctrl+wheel motion not yet applied as a whole font size step, cleared when
  // Ctrl is up or the wheel turns the other way.
  float font_wheel_ = 0;
  std::optional<ColumnIdentifier> judge_;
  // When the judge stops flashing, in ImGui::GetTime() seconds.
  double judge_flash_until_ = 0;
  // The open Review, if any, and the column it reviews.
  std::unique_ptr<Review> review_;
  ColumnIdentifier reviewed_ = 0;
  bool closed_ = false;
};

// pgui's one Window, constructed on first use, which must follow
// load_app_state().
Window& main_window();

#endif
