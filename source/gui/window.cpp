#include "window.h"

#include <SDL.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app-state.h"
#include "letter-bag.h"
#include "log.h"
#include "widgets.h"

namespace {

constexpr Uint32 judge_flash_ms = 200;

Uint32 end_judge_flash(Uint32, void*) {
  SDL_Event event = {};
  event.type = SDL_USEREVENT;
  SDL_PushEvent(&event);
  return 0;
}

// Calls `draw` with a red frame border around its widgets while `invalid`.
template <typename F>
bool framed_red(bool invalid, F draw) {
  if (invalid) {
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(255, 96, 96, 255));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
  }
  bool const result = draw();
  if (invalid) {
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
  }
  return result;
}

std::string_view seed_root(std::string_view name) {
  return name.substr(0, name.find('.'));
}

// The a: dropdown's entries.
struct AnswerMatch {
  char const* name;
  std::optional<ClueMatch> match;
};
constexpr std::array<AnswerMatch, 4> ANSWER_MATCHES = {{
    {"none", std::nullopt},
    {"all", ClueMatch::together},
    {"adjacent", ClueMatch::adjacent},
    {"exact", ClueMatch::exact},
}};

}  // namespace

Window::Window()
    : seed_max_length_(app_state().seed_max_length),
      sentence_(app_state().sentence) {
  AppState const& state = app_state();
  std::snprintf(seed_, sizeof seed_, "%s", state.seed_name.c_str());
  seed_root_ = seed_root(seed_);
  list_seeds();
  std::snprintf(letters_, sizeof letters_, "%s", state.visual_letters.c_str());
  std::snprintf(used_letters_, sizeof used_letters_, "%s",
                state.used_letters.c_str());
  std::snprintf(new_used_letters_, sizeof new_used_letters_, "%s",
                state.new_used_letters.c_str());
}

void Window::list_seeds() {
  seed_names_.clear();
  if (sentence_ == CLASSIFIED_NO_SENTENCE || seed_root_.empty()) return;
  std::string const prefix = seed_root_ + ".s" + std::to_string(sentence_);
  std::error_code error;
  for (std::filesystem::directory_iterator
           it(app_state().seed_directory, error), end;
       !error && it != end; it.increment(error)) {
    std::string name = it->path().filename().string();
    if (name == prefix || name.starts_with(prefix + "."))
      seed_names_.push_back(std::move(name));
  }
  std::ranges::sort(seed_names_);
}

void Window::render() {
  ImGuiViewport const* vp = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(vp->WorkPos);
  ImGui::SetNextWindowSize(vp->WorkSize);
  ImGui::Begin("pgui", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
  ImGui::SetKeyOwner(ImGuiMod_Alt, ImGui::GetID("alt"));
  ImGuiStyle& style = ImGui::GetStyle();
  ImGuiIO const& io = ImGui::GetIO();
  if (!io.KeyCtrl || (io.MouseWheel != 0 && io.MouseWheel * font_wheel_ < 0))
    font_wheel_ = 0;
  if (io.KeyCtrl && io.MouseWheel != 0) {
    font_wheel_ += io.MouseWheel;
    int const steps = int(std::trunc(font_wheel_));
    if (steps != 0) {
      font_wheel_ -= float(steps);
      auto const focused = std::ranges::find_if(columns_, [](Column const& c) {
        return c.shows_list() && c.list_.focused();
      });
      if (focused != columns_.end()) {
        focused->font_size_ = std::clamp(focused->font_size_ + steps,
                                         MIN_FONT_SIZE, MAX_FONT_SIZE);
        ImGui::MarkIniSettingsDirty();
      } else {
        style._NextFrameFontSizeBase = float(
            std::clamp(int(std::lround(style.FontSizeBase)) + steps,
                       MIN_FONT_SIZE, MAX_FONT_SIZE));
        ImGui::MarkIniSettingsDirty();
      }
    }
  }

  if (ImGui::BeginTable("fields", 9)) {
    for (int i = 0; i < 9; ++i) {
      ImGui::TableSetupColumn("",
                              i == 0 || i == 2 || i == 3 || i == 4
                                  ? ImGuiTableColumnFlags_WidthStretch
                                  : ImGuiTableColumnFlags_WidthFixed,
                              i == 2 ? 0.5f : 0.0f);
    }
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("seed:");
    ImGui::SameLine(0, 0);
    float const spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    float const side = ImGui::GetFrameHeight();
    ImVec2 const seed_min = ImGui::GetCursorScreenPos();
    ImGui::SetNextItemWidth(-(2 * side + spacing));
    std::optional<std::string> seed_chosen;
    if (ImGui::InputText("##seed", seed_, sizeof seed_,
                         ImGuiInputTextFlags_EnterReturnsTrue))
      seed_chosen = seed_;
    if (std::string_view const root = seed_root(seed_); root != seed_root_) {
      seed_root_ = root;
      list_seeds();
    }
    ImGui::SameLine(0, 0);
    if (ImGui::ArrowButton("##seed_list", ImGuiDir_Down))
      ImGui::OpenPopup("seed_list");
    ImVec2 const seed_max = ImGui::GetItemRectMax();
    ImGui::SetNextWindowPos(ImVec2(seed_min.x, seed_max.y));
    ImGui::SetNextWindowSizeConstraints(ImVec2(seed_max.x - seed_min.x, 0),
                                        ImVec2(FLT_MAX, FLT_MAX));
    if (ImGui::BeginPopup("seed_list")) {
      for (std::string const& name : seed_names_) {
        bool const selected = name == seed_;
        if (ImGui::Selectable(name.c_str(), selected)) seed_chosen = name;
        if (selected) ImGui::SetItemDefaultFocus();
      }
      if (seed_names_.empty()) ImGui::TextDisabled("no pair files");
      ImGui::EndPopup();
    }
    ImGui::SameLine(0, spacing);
    bool const seed_refreshed = refresh_button("seed_refresh");
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("a:");
    ImGui::SameLine(0, 0);
    ImGui::SetNextItemWidth(ImGui::CalcTextSize("adjacent").x +
                            2 * ImGui::GetStyle().FramePadding.x +
                            ImGui::GetFrameHeight());
    char const* const answers_preview =
        std::ranges::find(ANSWER_MATCHES, app_state().seed_answers,
                          &AnswerMatch::match)
            ->name;
    if (ImGui::BeginCombo("##seed_answers", answers_preview)) {
      for (auto const& [name, match] : ANSWER_MATCHES) {
        bool const selected = match == app_state().seed_answers;
        if (ImGui::Selectable(name, selected) && !selected) {
          app_state().seed_answers = match;
          ++app_state().seed_answers_version;
          app_state().start_seed_answered();
        }
        if (selected) ImGui::SetItemDefaultFocus();
      }
      ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("keep seed pairs with clue answers, as "
                          "pair-answers -p matches them");
    ImGui::SameLine();
    if (app_state().seed_answered_pending()) {
      ImGui::TextDisabled("filtering");
      ImGui::SameLine();
    } else if (app_state().clues_failed()) {
      ImGui::TextDisabled("no clues");
      ImGui::SameLine();
    }
    float const length_width = ImGui::CalcTextSize("00").x +
                               2 * ImGui::GetStyle().FramePadding.x;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("x:");
    ImGui::SameLine(0, 0);
    ImGui::SetNextItemWidth(length_width);
    bool const max_length_entered =
        ImGui::InputInt("##seed_max", &seed_max_length_, 0, 0,
                        ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SetItemTooltip("per-word max length");
    if (!app_state().seed_pairs().readable) {
      ImGui::SameLine();
      ImGui::TextDisabled("unreadable");
    }
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("l:");
    ImGui::SameLine(0, 0);
    ImGui::SetNextItemWidth(-FLT_MIN);
    bool entered = framed_red(!app_state().letters_valid, [&] {
      return ImGui::InputText("##letters", letters_, sizeof letters_,
                              ImGuiInputTextFlags_EnterReturnsTrue);
    });
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("u:");
    ImGui::SameLine(0, 0);
    entered |= framed_red(!app_state().used_valid, [&] {
      return clearable_input("used", used_letters_, sizeof used_letters_);
    });
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("u_new:");
    ImGui::SameLine(0, 0);
    entered |= framed_red(!app_state().new_used_valid, [&] {
      return clearable_input("new_used", new_used_letters_,
                             sizeof new_used_letters_);
    });
    ImGui::TableNextColumn();
    bool new_only = app_state().new_only;
    bool const new_only_toggled = ImGui::Checkbox("new", &new_only);
    ImGui::SameLine();
    ImGui::BeginDisabled(!app_state().new_only);
    bool new_keep_yes = app_state().new_keep_yes;
    bool const new_keep_yes_toggled = ImGui::Checkbox("YES", &new_keep_yes);
    ImGui::EndDisabled();
    ImGui::TableNextColumn();
    bool judged_bad_filter = app_state().judged_bad_filter;
    bool const judged_bad_filter_toggled =
        ImGui::Checkbox("BAD", &judged_bad_filter);
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("s:");
    ImGui::SameLine(0, 0);
    ImGui::SetNextItemWidth(ImGui::CalcTextSize("0").x +
                            2 * ImGui::GetStyle().FramePadding.x +
                            ImGui::GetFrameHeight());
    std::string const sentence_preview =
        sentence_ == CLASSIFIED_NO_SENTENCE ? "" : std::to_string(sentence_);
    if (ImGui::BeginCombo("##sentence", sentence_preview.c_str())) {
      for (int i = 1; i <= 9; ++i) {
        bool const selected = sentence_ == i;
        if (ImGui::Selectable(std::to_string(i).c_str(), selected))
          sentence_ = i;
        if (selected) ImGui::SetItemDefaultFocus();
      }
      ImGui::EndCombo();
    }
    ImGui::TableNextColumn();
    int font_size = int(std::lround(style.FontSizeBase));
    static std::string const font_size_tooltip =
        "font size outside the column lists, " +
        std::to_string(MIN_FONT_SIZE) + "-" + std::to_string(MAX_FONT_SIZE) +
        "; Ctrl+wheel steps it while no column list has keyboard focus";
    if (font_size_input("font_size", &font_size, font_size_tooltip)) {
      style._NextFrameFontSizeBase = float(font_size);
      ImGui::MarkIniSettingsDirty();
    }
    ImGui::EndTable();
    AppState& state = app_state();
    if (max_length_entered) {
      seed_max_length_ = std::max(seed_max_length_, 0);
      if (seed_max_length_ != state.seed_max_length) {
        state.seed_max_length = seed_max_length_;
        ++state.seed_max_length_version;
      }
    }
    bool const letters_changed = state.visual_letters != letters_;
    bool const used_changed = state.used_letters != used_letters_;
    bool const new_used_changed = state.new_used_letters != new_used_letters_;
    if ((entered && (letters_changed || used_changed || new_used_changed)) ||
        new_only_toggled) {
      state.set_letters(letters_);
      state.used_letters = used_letters_;
      state.new_used_letters = new_used_letters_;
      state.new_only = new_only;
      state.validate_letters();
      if (letters_changed || new_only_toggled ||
          (new_only ? new_used_changed : used_changed))
        ++state.generation;
      else if (new_only && used_changed)
        ++state.baseline_version;
      if (new_only && state.letters_valid && state.used_valid &&
          state.new_used_valid &&
          fits_letter_bag(LetterBag(bag_letters(state.new_used_letters)),
                          LetterBag(bag_letters(state.used_letters))))
        warn("pgui", state.new_keep_yes
            ? "only YES pairs can be new: the u_new: bag fits inside the u: "
              "bag"
            : "no pair can be new: the u_new: bag fits inside the u: bag");
    }
    if (new_keep_yes_toggled) {
      state.new_keep_yes = new_keep_yes;
      ++state.baseline_version;
    }
    if (judged_bad_filter_toggled) {
      state.judged_bad_filter = judged_bad_filter;
      ++state.judged_bad_version;
    }
    if (state.sentence != sentence_) {
      state.sentence = sentence_;
      state.load_sentence_letters();
      state.refresh_required_words();
      state.refresh_hotspots();
      ++state.generation;
      list_seeds();
      if (!seed_names_.empty()) seed_chosen = seed_names_.front();
    }
    if (seed_refreshed) {
      if (state.clues_failed()) {
        state.clues = {};
        ++state.seed_answers_version;
      }
      list_seeds();
      seed_chosen = seed_;
    }
    if (seed_chosen) {
      std::snprintf(seed_, sizeof seed_, "%s", seed_chosen->c_str());
      state.load_seed_and_bad_bags(std::move(*seed_chosen));
      state.refresh_seed_lists();
      std::vector<SeedViewKey> keys;
      for (Column const& column : columns_) {
        if (std::optional<SeedViewKey> key = column.seed_view_key())
          keys.push_back(std::move(*key));
      }
      state.refresh_seed_files(keys);
      state.start_seed_answered();
      state.refresh_dictionaries();
      state.refresh_required_words();
      state.refresh_hotspots();
    }
  }

  if (ImGui::BeginTable("columns", column_count(),
                        ImGuiTableFlags_Resizable |
                            ImGuiTableFlags_BordersInnerV,
                        ImVec2(-FLT_MIN, -FLT_MIN))) {
    ImGui::TableNextRow();
    for (Column& column : columns_) {
      ImGui::TableNextColumn();
      column.render();
    }
    ImGui::EndTable();
  }
  for (int i = 0; i < column_count(); ++i) {
    if (!review_ && columns_[i].shows_list() &&
        columns_[i].list_.review_pressed())
      open_review(i);
    int const step =
        columns_[i].shows_list() ? columns_[i].list_.sideways_pressed() : 0;
    if (step == 0) continue;
    for (int j = i + step; j >= 0 && j < column_count(); j += step) {
      if (columns_[j].shows_list()) {
        columns_[j].list_.focus();
        break;
      }
    }
  }
  if (review_) {
    Review::Result const result =
        review_->render(columns_[reviewed_].list_.rect_min(),
                        columns_[reviewed_].list_.rect_max(),
                        float(columns_[reviewed_].font_size_));
    if (result != Review::Result::open) {
      if (result == Review::Result::submitted) {
        if (review_->kind() == ReviewKind::words)
          app_state().refresh_dictionaries();
        else
          ++app_state().classified_version;
      }
      if (result == Review::Result::closed) closed_ = true;
      review_.reset();
      columns_[reviewed_].list_.focus();
    }
  }
  ImGui::End();
}

void Window::request_close() {
  closed_ = !review_ || review_->request_close();
}

bool Window::running() const {
  if (review_ && review_->running()) return true;
  for (Column const& column : columns_)
    if (column.running()) return true;
  return false;
}

void Window::stop() {
  for (Column& column : columns_) column.stop();
  review_.reset();
}

void Window::open_review(ColumnIdentifier id) {
  Column const& column = columns_[id];
  std::optional<Command> const& command = column.commands_[column.choice_];
  int const sentence = app_state().sentence;
  ReviewKind const kind =
      command ? command->review_kind(column.source_) : ReviewKind::none;
  if (kind == ReviewKind::none) {
    report("pgui", "only pfilter columns, or freqsort columns on dict, can be "
           "reviewed");
    return;
  }
  if (column.pending()) {
    report("pgui", "can't review a column that is running");
    return;
  }
  if (sentence == CLASSIFIED_NO_SENTENCE) {
    report("pgui", "select a sentence to review");
    return;
  }
  review_ = Review::open(kind, column.output(), column.list_.values(),
                         column.list_.shown_items(), sentence);
  reviewed_ = id;
}

void Window::toggle_judge(ColumnIdentifier id) {
  if (!judge_) {
    judge_ = id;
  } else if (*judge_ == id) {
    judge_.reset();
  } else {
    judge_flash_until_ = ImGui::GetTime() + judge_flash_ms / 1000.0;
    SDL_AddTimer(judge_flash_ms, end_judge_flash, nullptr);
  }
}

bool Window::judge_flashing() const {
  return ImGui::GetTime() < judge_flash_until_;
}

ColumnIdentifier Window::add_column(Column column) {
  column.id_ = column_count();
  columns_.push_back(std::move(column));
  return static_cast<ColumnIdentifier>(columns_.size() - 1);
}

Window& main_window() {
  static Window window;
  return window;
}
