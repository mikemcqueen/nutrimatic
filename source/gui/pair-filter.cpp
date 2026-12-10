#include "pair-filter.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <utility>

#include "dfs-cli-args.h"
#include "letter-bag.h"
#include "log.h"
#include "widgets.h"

PairFilter::PairFilter() {
  format_cv_bound(min_cv, min_cv_text, sizeof min_cv_text);
  format_cv_bound(max_cv, max_cv_text, sizeof max_cv_text);
}

bool PairFilter::run(std::vector<SharedLines> const& inputs,
                     LetterToolsParams const& params, Lines* output) const {
  if (inputs.size() != 1) {
    report("pgui: pfilter", "takes 1 input, not %zu", inputs.size());
    return false;
  }

  PfilterOptions options;
  if (!params.letters.empty()) {
    LetterBag bag;
    if (!make_letter_bag(params.letters.c_str(), params.used_letters, &bag))
      return false;
    options.bag = bag;
  } else if (!params.used_letters.empty()) {
    report("pgui: pfilter", "used letters require letters");
    return false;
  } else if (cv) {
    report("pgui: pfilter", "cv requires letters");
    return false;
  } else if (exact) {
    report("pgui: pfilter", "ex requires letters");
    return false;
  }
  options.exact = exact;
  options.min_letters = min_letters;
  options.max_letters = max_letters;
  options.sentence = params.sentence;
  if (required && params.required_words)
    options.required_words = std::cref(params.required_words->words);
  options.dictionary = std::cref(params.dictionary->words);

  Pfilter filter;
  if (!filter.load("pgui", options, app_state().classified_pairs))
    return false;

  Lines const& lines = *inputs[0];
  Lines kept;
  std::vector<std::pair<double, size_t>> ratios;
  for (size_t i = 0; i < lines.size(); ++i) {
    DfsPairRow row;
    if (!parse_pair_row(lines[i], "pair list", "pfilter input", i + 1, false,
            &row))
      return false;
    if (!filter.keep(row)) continue;
    if (cv)
      ratios.emplace_back(
          remaining_cv_ratio(*options.bag, row.left + row.right), i);
    else
      kept.push_back(lines[i]);
  }
  if (cv) {
    std::ranges::stable_sort(ratios, {},
                             &std::pair<double, size_t>::first);
    kept.reserve(ratios.size());
    for (auto const& [ratio, i] : ratios) {
      char text[32];
      snprintf(text, sizeof text, " %.2f", ratio);
      kept.push_back(lines[i] + text);
    }
  } else {
    std::ranges::sort(kept);
  }
  *output = std::move(kept);
  return true;
}

bool PairFilter::render_options(bool* entered) {
  bool const has_required = app_state().required_words.words != nullptr;
  if (!has_required) required = false;
  ImGui::BeginDisabled(!has_required);
  bool const changed = toggle_button("rw", required);
  ImGui::EndDisabled();
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip |
                           ImGuiHoveredFlags_AllowWhenDisabled)) {
    ImGui::SetTooltip(has_required
                          ? "keep pairs with a word in sN.required"
                          : "keep pairs with a word in sN.required (none "
                            "loaded)");
  }
  if (changed) required = !required;
  ImGui::SameLine();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted("u:");
  ImGui::SameLine(0, 0);
  *entered |= clearable_input("u", used_text, sizeof used_text);
  return changed;
}

bool PairFilter::render_display_options(bool* entered) {
  float const letters_width = ImGui::CalcTextSize("00").x +
                              2 * ImGui::GetStyle().FramePadding.x;
  auto const letters_field = [&](char const* label, char const* id,
                                 int* value) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(0, 0);
    ImGui::SetNextItemWidth(letters_width);
    *entered |= ImGui::InputInt(id, value, 0, 0,
                                ImGuiInputTextFlags_EnterReturnsTrue);
  };
  float const pad = ImGui::GetStyle().FramePadding.x;
  letters_field("m", "##m", &min_letters_field);
  ImGui::SameLine(0, pad);
  letters_field("x", "##x", &max_letters_field);
  ImGui::SameLine();
  bool changed = toggle_button("cv", cv);
  if (changed) {
    cv = !cv;
    ++display_version_;
  }
  ImGui::SameLine();
  static PairFilter const defaults;
  cv_range_input(min_cv_text, max_cv_text, sizeof min_cv_text,
                 defaults.min_cv_text, defaults.max_cv_text, cv, entered);
  ImGui::SameLine();
  if (toggle_button("ex", exact)) {
    exact = !exact;
    changed = true;
  }
  return changed;
}

bool PairFilter::apply_fields() {
  for (auto [text, bound] : {std::pair{min_cv_text, &min_cv},
                             std::pair{max_cv_text, &max_cv}}) {
    double parsed;
    if (parse_double(text, "cv bound", &parsed) && parsed != *bound) {
      *bound = parsed;
      ++display_version_;
    }
  }
  bool changed = false;
  for (auto [field, value] : {std::pair{&min_letters_field, &min_letters},
                              std::pair{&max_letters_field, &max_letters}}) {
    *field = std::max(*field, 0);
    if (*field != *value) {
      *value = *field;
      changed = true;
    }
  }
  if (used != used_text) {
    used = used_text;
    changed = true;
  }
  return changed;
}

bool PairFilter::display_hides(std::string const& value) const {
  if (!cv || value.empty()) return false;
  double const ratio = std::strtod(value.c_str(), nullptr);
  return ratio < min_cv || ratio > max_cv;
}
