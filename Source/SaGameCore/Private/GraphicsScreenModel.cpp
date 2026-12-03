// The modern graphics screen's navigation and Apply/Revert (GraphicsSettings.h). Not in the
// executable.
#include "GraphicsSettings.h"

#include <algorithm>

namespace sa::gfx {

void ScreenModel::Open(const Profile& live) {
    edited_ = live;
    open_ = true;
    confirming_ = false;
    selected_ = 0;
    footer_ = FooterButton::Apply;
}

std::vector<ScreenRow> ScreenModel::Rows() const {
    std::vector<ScreenRow> rows;
    rows.push_back({RowKind::Mode, nullptr});
    rows.push_back({RowKind::Preset, nullptr});
    for (const Setting& setting : edited_.GetRegistry().Settings()) {
        if (setting.category == TabCategory()) {
            rows.push_back({RowKind::Setting, &setting});
        }
    }
    rows.push_back({RowKind::Footer, nullptr});
    return rows;
}

void ScreenModel::SelectRow(std::int32_t row) {
    selected_ = std::clamp(row, 0, static_cast<std::int32_t>(Rows().size()) - 1);
}

void ScreenModel::SelectTab(std::int32_t tab) {
    tab_ = std::clamp(tab, 0, kCategoryCount - 1);
    selected_ = std::min(selected_, static_cast<std::int32_t>(Rows().size()) - 1);
}

bool ScreenModel::Enabled(const ScreenRow& row) const {
    if (row.kind != RowKind::Setting || !row.setting) {
        return true;
    }
    return row.setting->scope == Scope::Shared || edited_.GetMode() == Mode::Modern;
}

bool ScreenModel::Dirty(const Profile& live) const {
    if (edited_.GetMode() != live.GetMode()) {
        return true;
    }
    for (const Setting& setting : edited_.GetRegistry().Settings()) {
        if (edited_.ModernValue(setting.id) != live.ModernValue(setting.id) || edited_.Value(setting.id) != live.Value(setting.id)) {
            return true;
        }
    }
    return false;
}

void ScreenModel::ApplyTo(Profile& live) {
    if (edited_.GetMode() != live.GetMode()) {
        live.SetMode(edited_.GetMode());
    }
    for (const Setting& setting : edited_.GetRegistry().Settings()) {
        // Only what changed: an unchanged option keeps a -SaGfx= override of the run.
        if (edited_.ModernValue(setting.id) != live.ModernValue(setting.id) || edited_.Value(setting.id) != live.Value(setting.id)) {
            live.SetModernValue(setting.id, edited_.ModernValue(setting.id));
        }
    }
    edited_ = live;
}

void ScreenModel::Step(const ScreenRow& row, std::int32_t direction) {
    switch (row.kind) {
    case RowKind::Mode:
        edited_.SetMode(edited_.GetMode() == Mode::Original ? Mode::Modern : Mode::Original);
        return;
    case RowKind::Preset: {
        // From Custom, right goes to Low and left to Ultra. A preset is a modern profile.
        const Preset current = edited_.CurrentPreset();
        std::int32_t next = current == Preset::Custom ? (direction > 0 ? 0 : kPresetCount - 1)
                                                      : (static_cast<std::int32_t>(current) + direction + kPresetCount) % kPresetCount;
        edited_.ApplyPreset(static_cast<Preset>(next));
        edited_.SetMode(Mode::Modern);
        return;
    }
    case RowKind::Setting: {
        if (!row.setting || !Enabled(row)) {
            return;
        }
        const Setting& setting = *row.setting;
        const std::int32_t count = static_cast<std::int32_t>(setting.values.size());
        std::int32_t value = edited_.Value(setting.id);
        // Values that are not available, or Original's alone, are skipped; there is always the current one.
        for (std::int32_t tries = 0; tries < count; ++tries) {
            value = (value + direction + count) % count;
            if (!setting.values[static_cast<std::size_t>(value)].originalOnly && (!available_ || available_(setting, value)) &&
                ValueNeedsMet(edited_, setting, value)) {
                break;
            }
        }
        edited_.SetModernValue(setting.id, value);
        return;
    }
    case RowKind::Footer:
        footer_ = static_cast<FooterButton>((static_cast<std::int32_t>(footer_) + direction + kFooterButtonCount) % kFooterButtonCount);
        return;
    }
}

ScreenResult ScreenModel::Press(ScreenKey key, Profile& live) {
    ScreenResult result;
    if (!open_) {
        return result;
    }
    const auto close = [&] {
        open_ = false;
        confirming_ = false;
        result.closed = true;
    };
    if (confirming_) {
        // "Apply the changes?" Apply / Discard / Cancel.
        switch (key) {
        case ScreenKey::Left:
        case ScreenKey::Up:
            confirm_ = static_cast<ConfirmChoice>((static_cast<std::int32_t>(confirm_) + kConfirmChoiceCount - 1) % kConfirmChoiceCount);
            break;
        case ScreenKey::Right:
        case ScreenKey::Down:
            confirm_ = static_cast<ConfirmChoice>((static_cast<std::int32_t>(confirm_) + 1) % kConfirmChoiceCount);
            break;
        case ScreenKey::Back:
            confirming_ = false;
            break;
        case ScreenKey::Apply:
            confirm_ = ConfirmChoice::Apply;
            [[fallthrough]];
        case ScreenKey::Accept:
            if (confirm_ == ConfirmChoice::Apply) {
                ApplyTo(live);
                result.applied = true;
                close();
            } else if (confirm_ == ConfirmChoice::Discard) {
                edited_ = live;
                close();
            } else {
                confirming_ = false;
            }
            break;
        default:
            break;
        }
        return result;
    }
    const std::vector<ScreenRow> rows = Rows();
    const std::int32_t count = static_cast<std::int32_t>(rows.size());
    if (selected_ >= count) {
        selected_ = count - 1;
    }
    const ScreenRow& row = rows[static_cast<std::size_t>(selected_)];
    switch (key) {
    case ScreenKey::Up: selected_ = (selected_ + count - 1) % count; break;
    case ScreenKey::Down: selected_ = (selected_ + 1) % count; break;
    case ScreenKey::Left: Step(row, -1); break;
    case ScreenKey::Right: Step(row, 1); break;
    case ScreenKey::NextTab:
    case ScreenKey::PrevTab:
        tab_ = (tab_ + (key == ScreenKey::NextTab ? 1 : kCategoryCount - 1)) % kCategoryCount;
        // The same row when the new tab has it, else its last row (the footer).
        selected_ = std::min(selected_, static_cast<std::int32_t>(Rows().size()) - 1);
        break;
    case ScreenKey::Accept:
        if (row.kind != RowKind::Footer) {
            Step(row, 1);
            break;
        }
        switch (footer_) {
        case FooterButton::Apply:
            if (Dirty(live)) {
                ApplyTo(live);
                result.applied = true;
            }
            break;
        case FooterButton::Revert: edited_ = live; break;
        case FooterButton::Defaults:
            edited_.ResetModern();
            edited_.SetMode(Mode::Modern);
            break;
        case FooterButton::Close:
            if (Dirty(live)) {
                confirming_ = true;
                confirm_ = ConfirmChoice::Apply;
            } else {
                close();
            }
            break;
        }
        break;
    case ScreenKey::Apply:
        if (Dirty(live)) {
            ApplyTo(live);
            result.applied = true;
        }
        break;
    case ScreenKey::Revert: edited_ = live; break;
    case ScreenKey::Back:
        if (Dirty(live)) {
            confirming_ = true;
            confirm_ = ConfirmChoice::Apply;
        } else {
            close();
        }
        break;
    }
    return result;
}

}
