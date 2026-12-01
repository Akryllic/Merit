#include "PCH.h"
#include "Menu.h"

#include <FUCK_API.h>

#include "Curve.h"
#include "Hooks.h"
#include "Settings.h"
#include "XPManager.h"

namespace
{
    constexpr ImVec4 kAccentGold{ 0.88f, 0.74f, 0.38f, 1.0f };
    constexpr ImVec4 kMutedText{ 0.65f, 0.65f, 0.68f, 1.0f };
    constexpr ImVec4 kGoodGreen{ 0.42f, 0.80f, 0.48f, 1.0f };
    constexpr ImVec4 kWarnAmber{ 0.90f, 0.62f, 0.25f, 1.0f };

    void DispatchGameThreadRefresh(bool a_preserveCurveProgress)
    {
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([a_preserveCurveProgress]() {
                Curve::RefreshPlayerThreshold(a_preserveCurveProgress);
                Hooks::SyncSkillXPGMST();
            });
        }
    }

    void DrawCurvePreview(const Settings::Config& a_cfg, std::uint16_t a_playerLevel)
    {
        FUCK::SeparatorText("Live Curve Preview");

        constexpr int kSampleMaxLevel = 80;
        std::array<float, kSampleMaxLevel> vals{};
        float maxVal = 100.0f;
        for (int lvl = 1; lvl <= kSampleMaxLevel; ++lvl) {
            const float v = Curve::GetThresholdForConfig(static_cast<std::uint16_t>(lvl), a_cfg);
            vals[static_cast<std::size_t>(lvl - 1)] = v;
            if (v > maxVal) maxVal = v;
        }

        const ImVec2 avail = FUCK::GetContentRegionAvail();
        const float plotW = std::max(220.0f, avail.x);
        const float plotH = FUCK::UIScale(110.0f);
        const ImVec2 origin = FUCK::GetCursorScreenPos();
        const ImVec2 bottomRight{ origin.x + plotW, origin.y + plotH };

        FUCK::Dummy(ImVec2(plotW, plotH));
        FUCK::DrawRectFilled(origin, bottomRight, ImVec4(0.08f, 0.09f, 0.11f, 0.85f), 4.0f);
        FUCK::DrawRect(origin, bottomRight, ImVec4(0.32f, 0.34f, 0.38f, 0.80f), 4.0f, 1.0f);

        const float padX = 8.0f;
        const float padY = 8.0f;
        const float innerW = plotW - padX * 2.0f;
        const float innerH = plotH - padY * 2.0f;

        auto toScreen = [&](int a_lvl, float a_xp) -> ImVec2 {
            const float tx = static_cast<float>(a_lvl - 1) / static_cast<float>(kSampleMaxLevel - 1);
            const float ty = std::clamp(a_xp / maxVal, 0.0f, 1.0f);
            return ImVec2(origin.x + padX + tx * innerW, origin.y + padY + (1.0f - ty) * innerH);
        };

        for (int lvl = 1; lvl < kSampleMaxLevel; ++lvl) {
            const bool capped = a_cfg.maxPlayerLevel > 0 && lvl >= a_cfg.maxPlayerLevel;
            const ImVec4 col = capped ? ImVec4(0.45f, 0.45f, 0.48f, 0.65f) : kAccentGold;
            FUCK::DrawLine(
                toScreen(lvl, vals[static_cast<std::size_t>(lvl - 1)]),
                toScreen(lvl + 1, vals[static_cast<std::size_t>(lvl)]),
                col,
                2.0f);
        }

        if (a_playerLevel >= 1 && a_playerLevel <= kSampleMaxLevel) {
            const ImVec2 pt = toScreen(a_playerLevel, vals[static_cast<std::size_t>(a_playerLevel - 1)]);
            FUCK::DrawLine(ImVec2(pt.x, origin.y + padY), ImVec2(pt.x, bottomRight.y - padY), kGoodGreen, 1.5f);
        }

        constexpr std::array<int, 7> kMilestones{ 1, 5, 10, 20, 30, 50, 80 };
        if (FUCK::BeginTable("MeritCurveSamples", 3, FUCK::TableFlags::kBorders | FUCK::TableFlags::kRowBg | FUCK::TableFlags::kSizingStretchSame)) {
            FUCK::TableSetupColumn("Level");
            FUCK::TableSetupColumn("XP for Next Level");
            FUCK::TableSetupColumn("Cumulative XP");
            FUCK::TableHeadersRow();

            double cumulative = 0.0;
            int nextIdx = 0;
            for (int lvl = 1; lvl <= kMilestones.back(); ++lvl) {
                const float req = Curve::GetThresholdForConfig(static_cast<std::uint16_t>(lvl), a_cfg);
                if (nextIdx < static_cast<int>(kMilestones.size()) && lvl == kMilestones[static_cast<std::size_t>(nextIdx)]) {
                    FUCK::TableNextRow();
                    FUCK::TableNextColumn();
                    if (a_cfg.maxPlayerLevel > 0 && lvl >= a_cfg.maxPlayerLevel) {
                        FUCK::TextDisabled("Lv %d (Cap)", lvl);
                    } else {
                        FUCK::Text("Lv %d", lvl);
                    }
                    FUCK::TableNextColumn();
                    FUCK::Text("%.0f XP", req);
                    FUCK::TableNextColumn();
                    FUCK::Text("%.0f XP", cumulative);
                    ++nextIdx;
                }
                cumulative += static_cast<double>(req);
            }
            FUCK::EndTable();
        }
    }

    class MeritSettingsTool : public FUCK::ITool
    {
    public:
        const char* Name() const override
        {
            return "Settings";
        }

        const char* Group() const override
        {
            return "Merit";
        }

        void OnOpen() override
        {
            RefreshPresetList();
        }

        void Draw() override
        {
            // FLICK draws off the game thread, so hold Settings::Lock for config edits and push game-state writes through AddTask.
            const auto status = XPManager::StatusSnapshot();
            if (status.valid) {
                if (status.atCap) {
                    FUCK::TextColored(kWarnAmber, "Level %u (MaxPlayerLevel Cap Reached)  |  Stored XP: %.1f", status.level, status.xp);
                } else {
                    const float pct = status.threshold > 0.0f ? (status.xp / status.threshold) * 100.0f : 0.0f;
                    FUCK::TextColored(
                        kAccentGold,
                        "Level %u  |  XP: %.1f / %.1f (%.1f%%)",
                        status.level,
                        status.xp,
                        status.threshold,
                        pct);
                }
            } else {
                FUCK::TextColored(kMutedText, "Load a save or start a new game to inspect live player progression.");
            }

            if (!_statusBanner.empty()) {
                FUCK::TextColored(kGoodGreen, "%s", _statusBanner.c_str());
            }

            FUCK::Spacing();

            if (FUCK::BeginTabBar("MeritPhase1Tabs")) {
                if (FUCK::BeginTabItem("General & Curve")) {
                    DrawGeneralAndCurveTab(status.valid ? status.level : 1);
                    FUCK::EndTabItem();
                }
                if (FUCK::BeginTabItem("Hybrid Skill-XP")) {
                    DrawHybridSkillXPTab();
                    FUCK::EndTabItem();
                }
                if (FUCK::BeginTabItem("Recent XP Feed")) {
                    DrawRecentFeedTab();
                    FUCK::EndTabItem();
                }
                FUCK::EndTabBar();
            }
        }

    private:
        std::vector<std::string> _presets;
        int _selectedPreset{ 0 };
        char _exportName[64]{ "MyMeritPreset" };
        std::string _statusBanner;

        void RefreshPresetList()
        {
            _presets = Settings::ListPresets();
            const auto snap = Settings::Snapshot();
            _selectedPreset = 0;
            for (std::size_t i = 0; i < _presets.size(); ++i) {
                if (_presets[i] == snap.activePreset) {
                    _selectedPreset = static_cast<int>(i);
                    break;
                }
            }
        }

        void CommitConfigChange(bool a_curveChanged)
        {
            const auto guard = Settings::Lock();
            auto& cfg = Settings::Mutable();
            cfg.activePreset = "Custom";
            const bool preserve = cfg.preserveProgressOnCurveChange;
            (void)Settings::Save();
            DispatchGameThreadRefresh(a_curveChanged && preserve);
        }

        void DrawGeneralAndCurveTab(std::uint16_t a_playerLevel)
        {
            FUCK::SeparatorText("Presets & Diagnostics");

            if (_presets.empty()) {
                RefreshPresetList();
            }

            if (!_presets.empty()) {
                std::vector<const char*> ptrs;
                ptrs.reserve(_presets.size());
                for (const auto& s : _presets) ptrs.push_back(s.c_str());
                if (_selectedPreset >= static_cast<int>(ptrs.size())) _selectedPreset = 0;

                FUCK::Combo("Preset", &_selectedPreset, ptrs.data(), static_cast<int>(ptrs.size()));
                FUCK::SetTooltip("Shipped and exported presets under Data/SKSE/Plugins/Merit/Presets/*.toml.");

                if (FUCK::Button("Apply Selected Preset")) {
                    const std::string chosen = _presets[static_cast<std::size_t>(_selectedPreset)];
                    if (Settings::ApplyPreset(chosen)) {
                        const bool preserve = Settings::Snapshot().preserveProgressOnCurveChange;
                        DispatchGameThreadRefresh(preserve);
                        _statusBanner = std::format("Applied preset '{}'.", chosen);
                    }
                }
                FUCK::SameLine();
            }

            if (FUCK::Button("Reload Merit.toml")) {
                if (Settings::Load()) {
                    RefreshPresetList();
                    const bool preserve = Settings::Snapshot().preserveProgressOnCurveChange;
                    DispatchGameThreadRefresh(preserve);
                    _statusBanner = "Reloaded Merit.toml from disk.";
                }
            }
            FUCK::SameLine();
            if (FUCK::Button("Test +50 XP")) {
                if (auto* task = SKSE::GetTaskInterface()) {
                    task->AddTask([]() {
                        (void)XPManager::GrantImmediate(50.0f, "Test", "Test", true, true);
                    });
                }
                _statusBanner = "Queued +50 Merit XP test grant.";
            }
            FUCK::SetTooltip("Awards 50 base Merit XP (scaled by Global XP Multiplier) on the game thread.");

            FUCK::InputText("Export Name", _exportName, sizeof(_exportName));
            if (FUCK::Button("Export Preset TOML")) {
                std::string written;
                if (Settings::ExportPreset(_exportName, &written)) {
                    RefreshPresetList();
                    _statusBanner = std::format("Exported Data/SKSE/Plugins/Merit/Presets/{}.toml.", written);
                }
            }
            FUCK::SetTooltip("Writes current settings to Data/SKSE/Plugins/Merit/Presets/<Name>.toml ready to ship in a modlist.");

            FUCK::SeparatorText("Core Progression");

            const auto guard = Settings::Lock();
            auto& cfg = Settings::Mutable();

            FUCK::SliderFloat("Global XP Multiplier", &cfg.globalXPMult, 0.10f, 5.00f, "%.2fx");
            if (FUCK::IsItemDeactivatedAfterEdit()) {
                CommitConfigChange(false);
            }
            FUCK::SetTooltip("Scales Merit XP rewards and Hybrid Skill-XP globally without editing per-source values.");

            FUCK::SliderFloat("Coalesce Window", &cfg.coalesceWindow, 0.0f, 5.0f, "%.2f s");
            if (FUCK::IsItemDeactivatedAfterEdit()) {
                CommitConfigChange(false);
            }
            FUCK::SetTooltip("Batches rapid simultaneous XP events into one clean HUD step instead of notification spam.");

            int hudMode = static_cast<int>(cfg.hudFeedback);
            const char* hudModes[] = { "Animated Meter", "Top-Left Notification", "Silent" };
            if (FUCK::Combo("HUD Feedback", &hudMode, hudModes, 3)) {
                cfg.hudFeedback = static_cast<Settings::HudFeedbackMode>(hudMode);
                CommitConfigChange(false);
            }
            FUCK::SetTooltip(
                "Animated Meter: uses Skyrim's native XP bar banner and level-up fanfare with zero SWF edits.\n"
                "Top-Left Notification: compact corner notification only.\n"
                "Silent: awards XP with no popup.");

            FUCK::SeparatorText("Leveling Curve");

            int mode = static_cast<int>(cfg.curveMode);
            const char* curveModes[] = { "Vanilla (GMSTs)", "Formula", "Breakpoints" };
            if (FUCK::Combo("Curve Mode", &mode, curveModes, 3)) {
                cfg.curveMode = static_cast<Settings::CurveMode>(mode);
                CommitConfigChange(true);
            }
            FUCK::SetTooltip(
                "Vanilla: uses live fXPLevelUpBase + Level * fXPLevelUpMult.\n"
                "Formula: Base + Linear * Level + Quadratic * Level^Exponent.\n"
                "Breakpoints: piecewise level bands with custom Base and Slope.");

            FUCK::DragInt("Max Player Level", &cfg.maxPlayerLevel, 0.25f, 0, 999, cfg.maxPlayerLevel == 0 ? "0 (Uncapped)" : "%d");
            if (FUCK::IsItemDeactivatedAfterEdit()) {
                cfg.maxPlayerLevel = std::clamp(cfg.maxPlayerLevel, 0, 999);
                CommitConfigChange(false);
            }
            FUCK::SetTooltip("Hard character level cap. Set to 0 for no cap.");

            if (FUCK::Checkbox("Preserve % Progress on Curve Change", &cfg.preserveProgressOnCurveChange)) {
                CommitConfigChange(false);
            }
            FUCK::SetTooltip("Rescales current XP so your percentage toward the next level stays identical when changing curves mid-save.");

            if (cfg.curveMode == Settings::CurveMode::kFormula) {
                FUCK::DragFloat("Formula Base", &cfg.formulaBase, 1.0f, 0.0f, 10000.0f, "%.1f");
                if (FUCK::IsItemDeactivatedAfterEdit()) CommitConfigChange(true);

                FUCK::DragFloat("Formula Linear", &cfg.formulaLinear, 0.5f, 0.0f, 2000.0f, "%.1f");
                if (FUCK::IsItemDeactivatedAfterEdit()) CommitConfigChange(true);

                FUCK::DragFloat("Formula Quadratic", &cfg.formulaQuadratic, 0.05f, 0.0f, 200.0f, "%.2f");
                if (FUCK::IsItemDeactivatedAfterEdit()) CommitConfigChange(true);

                FUCK::SliderFloat("Formula Exponent", &cfg.formulaExponent, 1.0f, 3.5f, "%.2f");
                if (FUCK::IsItemDeactivatedAfterEdit()) CommitConfigChange(true);
            } else if (cfg.curveMode == Settings::CurveMode::kBreakpoints) {
                bool bpEdited = false;
                int removeIdx = -1;
                if (FUCK::BeginTable("MeritBreakpoints", 4, FUCK::TableFlags::kBorders | FUCK::TableFlags::kRowBg | FUCK::TableFlags::kSizingStretchProp)) {
                    FUCK::TableSetupColumn("Start Lv", FUCK::TableColumnFlags::kWidthFixed, FUCK::UIScale(90.0f));
                    FUCK::TableSetupColumn("Base XP");
                    FUCK::TableSetupColumn("Slope / Lv");
                    FUCK::TableSetupColumn("##Del", FUCK::TableColumnFlags::kWidthFixed, FUCK::UIScale(64.0f));
                    FUCK::TableHeadersRow();

                    for (std::size_t i = 0; i < cfg.breakpoints.size(); ++i) {
                        FUCK::PushID(static_cast<int>(i));
                        auto& bp = cfg.breakpoints[i];
                        FUCK::TableNextRow();

                        FUCK::TableNextColumn();
                        FUCK::SetNextItemWidth(-1.0f);
                        FUCK::DragInt("##Lv", &bp.level, 0.2f, 1, 999);
                        if (FUCK::IsItemDeactivatedAfterEdit()) bpEdited = true;

                        FUCK::TableNextColumn();
                        FUCK::SetNextItemWidth(-1.0f);
                        FUCK::DragFloat("##Base", &bp.base, 2.0f, 1.0f, 100000.0f, "%.0f");
                        if (FUCK::IsItemDeactivatedAfterEdit()) bpEdited = true;

                        FUCK::TableNextColumn();
                        FUCK::SetNextItemWidth(-1.0f);
                        FUCK::DragFloat("##Slope", &bp.slope, 0.5f, 0.0f, 10000.0f, "%.1f");
                        if (FUCK::IsItemDeactivatedAfterEdit()) bpEdited = true;

                        FUCK::TableNextColumn();
                        FUCK::BeginDisabled(cfg.breakpoints.size() <= 1);
                        if (FUCK::Button("X")) removeIdx = static_cast<int>(i);
                        FUCK::EndDisabled();

                        FUCK::PopID();
                    }
                    FUCK::EndTable();
                }

                if (removeIdx >= 0 && cfg.breakpoints.size() > 1) {
                    cfg.breakpoints.erase(cfg.breakpoints.begin() + removeIdx);
                    bpEdited = true;
                }
                if (FUCK::Button("Add Level Band")) {
                    const auto& last = cfg.breakpoints.back();
                    const int nextLv = last.level + 15;
                    const float nextBase = last.base + last.slope * 15.0f;
                    cfg.breakpoints.push_back({ nextLv, nextBase, last.slope + 10.0f });
                    bpEdited = true;
                }
                if (bpEdited) {
                    std::sort(cfg.breakpoints.begin(), cfg.breakpoints.end(), [](const Settings::Breakpoint& a, const Settings::Breakpoint& b) {
                        return a.level < b.level;
                    });
                    CommitConfigChange(true);
                }
            }

            DrawCurvePreview(cfg, a_playerLevel);
        }

        void DrawHybridSkillXPTab()
        {
            const auto guard = Settings::Lock();
            auto& cfg = Settings::Mutable();

            FUCK::SeparatorText("Skill-to-Character XP Coupling");

            FUCK::SliderFloat("Skill XP Weight", &cfg.skillXPWeight, 0.0f, 1.0f, "%.2f");
            if (FUCK::IsItemDeactivatedAfterEdit()) {
                CommitConfigChange(false);
            }
            FUCK::SetTooltip(
                "0.00: Pure decoupled RPG leveling (skills grant 0 character XP).\n"
                "0.15..0.25: Hybrid RPG (skills contribute gently alongside deeds).\n"
                "1.00: Full vanilla skill XP alongside Merit XP.");

            if (cfg.skillXPWeight <= 0.0001f) {
                FUCK::TextDisabled("Mode: Pure Decoupled (skill rank-ups never advance character level).");
            } else if (cfg.skillXPWeight < 0.9999f) {
                FUCK::TextDisabled("Mode: Hybrid (skill rank-ups contribute %.0f%% of vanilla character XP).", cfg.skillXPWeight * 100.0f);
            } else {
                FUCK::TextDisabled("Mode: Full Vanilla Skill XP (100%% skill contribution).");
            }

            if (FUCK::Button("0% Pure Decoupled")) {
                cfg.skillXPWeight = 0.0f;
                CommitConfigChange(false);
            }
            FUCK::SameLine();
            if (FUCK::Button("25% Hybrid")) {
                cfg.skillXPWeight = 0.25f;
                CommitConfigChange(false);
            }
            FUCK::SameLine();
            if (FUCK::Button("100% Vanilla")) {
                cfg.skillXPWeight = 1.0f;
                CommitConfigChange(false);
            }
            FUCK::SameLine();
            if (FUCK::Button("Reset Per-Skill Weights")) {
                cfg.perSkillWeights.fill(1.0f);
                CommitConfigChange(false);
            }

            FUCK::SeparatorText("Per-Skill Multipliers");
            FUCK::TextDisabled("Multiplies Skill XP Weight for individual skills (1.00 = neutral, 0.00 = mute skill XP).");

            FUCK::BeginDisabled(cfg.skillXPWeight <= 0.0f);
            for (std::size_t i = 0; i < Settings::kSkillCount; ++i) {
                FUCK::SliderFloat(Settings::kSkills[i].label, &cfg.perSkillWeights[i], 0.0f, 2.0f, "%.2fx");
                if (FUCK::IsItemDeactivatedAfterEdit()) {
                    CommitConfigChange(false);
                }
            }
            FUCK::EndDisabled();
        }

        void DrawRecentFeedTab()
        {
            FUCK::SeparatorText("Recent XP Events (Last 50)");
            const auto events = XPManager::RecentEventsSnapshot();
            if (events.empty()) {
                FUCK::TextDisabled("No Merit XP events recorded in this session yet.");
                return;
            }

            if (FUCK::BeginTable("MeritRecentEvents", 4, FUCK::TableFlags::kBorders | FUCK::TableFlags::kRowBg | FUCK::TableFlags::kSizingStretchProp)) {
                FUCK::TableSetupColumn("Age", FUCK::TableColumnFlags::kWidthFixed, FUCK::UIScale(75.0f));
                FUCK::TableSetupColumn("Source", FUCK::TableColumnFlags::kWidthFixed, FUCK::UIScale(95.0f));
                FUCK::TableSetupColumn("Detail");
                FUCK::TableSetupColumn("Awarded", FUCK::TableColumnFlags::kWidthFixed, FUCK::UIScale(105.0f));
                FUCK::TableHeadersRow();

                for (const auto& ev : events) {
                    FUCK::TableNextRow();
                    FUCK::TableNextColumn();
                    FUCK::TextDisabled("%.0fs ago", ev.ageSeconds);
                    FUCK::TableNextColumn();
                    FUCK::Text("%s", ev.sourceTag.c_str());
                    FUCK::TableNextColumn();
                    FUCK::Text("%s", ev.label.c_str());
                    FUCK::TableNextColumn();
                    FUCK::TextColored(kAccentGold, "%+.1f XP", ev.finalPoints);
                }
                FUCK::EndTable();
            }
        }
    };

    MeritSettingsTool g_settingsTool;
}

namespace Menu
{
    void Register()
    {
        // Pass a string literal because FUCK::Connect keeps the pointer rather than copying it, matching ItzIvy05/Show-Player-In-Inventory/src/SettingsUI.cpp:565-571.
        if (!FUCK::Connect("Merit")) {
            logger::info("FLICK not present; Merit running headless via Merit.toml.");
            return;
        }

        FUCK::RegisterTool(&g_settingsTool);
        logger::info("Registered Merit Settings tool in FLICK.");
    }
}
