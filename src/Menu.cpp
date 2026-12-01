#include "PCH.h"
#include "Menu.h"

#include <FUCK_API.h>

#include "Curve.h"
#include "Hooks.h"
#include "Overrides.h"
#include "Serialization.h"
#include "Settings.h"
#include "Sources.h"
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
                Sources::SyncGraceTarget();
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
            XPManager::SetMenuOpen(true);
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([]() {
                    XPManager::RefreshSnapshot();
                });
            }
        }

        void OnClose() override
        {
            XPManager::SetMenuOpen(false);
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

            if (FUCK::BeginTabBar("MeritSettingsTabs")) {
                if (FUCK::BeginTabItem("General & Curve")) {
                    DrawGeneralAndCurveTab(status.valid ? status.level : 1);
                    FUCK::EndTabItem();
                }
                if (FUCK::BeginTabItem("XP Sources")) {
                    DrawXPSourcesTab();
                    FUCK::EndTabItem();
                }
                if (FUCK::BeginTabItem("Kill XP")) {
                    DrawKillXPTab();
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

        void DrawDragFloatCommit(const char* a_label, float* a_val, float a_speed, float a_min, float a_max, const char* a_fmt = "%.1f")
        {
            FUCK::DragFloat(a_label, a_val, a_speed, a_min, a_max, a_fmt);
            if (FUCK::IsItemDeactivatedAfterEdit()) {
                CommitConfigChange(false);
            }
        }

        void DrawSliderFloatCommit(const char* a_label, float* a_val, float a_min, float a_max, const char* a_fmt = "%.2f")
        {
            FUCK::SliderFloat(a_label, a_val, a_min, a_max, a_fmt);
            if (FUCK::IsItemDeactivatedAfterEdit()) {
                CommitConfigChange(false);
            }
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
            if (FUCK::Button("Reload Overrides")) {
                if (auto* task = SKSE::GetTaskInterface()) {
                    task->AddTask([]() {
                        Overrides::Load();
                    });
                }
                _statusBanner = "Queued Overrides/*.toml reload on the game thread.";
            }
            FUCK::SetTooltip("Reloads all Data/SKSE/Plugins/Merit/Overrides/**/*.toml files against loaded forms.");

            FUCK::SameLine();
            if (FUCK::Button("Test +50 XP")) {
                if (auto* task = SKSE::GetTaskInterface()) {
                    task->AddTask([]() {
                        (void)XPManager::GrantImmediate(50.0f, "Test", "Test", true, true, "FLICK Test Grant 50.0");
                    });
                }
                _statusBanner = "Queued +50 Merit XP test grant.";
            }
            FUCK::SetTooltip("Awards 50 base Merit XP (scaled by Global XP Multiplier) on the game thread.");

            const auto ovSummary = Overrides::GetSummary();
            FUCK::TextDisabled(
                "Drop-in Overrides: %zu file(s), %zu plugin rule(s), %zu form rule(s)  |  Co-save objectives: %zu",
                ovSummary.fileCount,
                ovSummary.pluginRuleCount,
                ovSummary.formRuleCount,
                Serialization::RewardedObjectiveCount());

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

        void DrawXPSourcesTab()
        {
            const auto guard = Settings::Lock();
            auto& cfg = Settings::Mutable();

            if (FUCK::CollapsingHeader("Quests & Objectives", ImGuiTreeNodeFlags_DefaultOpen)) {
                auto& q = cfg.quests;
                if (FUCK::Checkbox("Enable Quest & Objective XP", &q.enabled)) CommitConfigChange(false);

                FUCK::BeginDisabled(!q.enabled);
                if (FUCK::Checkbox("Award Per-Objective XP", &q.objectivesEnabled)) CommitConfigChange(false);
                if (FUCK::Checkbox("Require Journal-Displayed Objective", &q.requireDisplayedObjective)) CommitConfigChange(false);
                FUCK::SetTooltip("Ignores silent internal stage-tracking objectives that never appear in the player's journal.");
                if (FUCK::Checkbox("Honor NoStatsTracking Objective Flag", &q.honorNoStatsTrackingFlag)) CommitConfigChange(false);
                if (FUCK::Checkbox("Filter Unnamed / Zero-Objective Quests", &q.filterUnnamedOrEmpty)) CommitConfigChange(false);

                DrawSliderFloatCommit("New Game Grace Window", &q.newGameGraceSeconds, 0.0f, 60.0f, "%.1f s");
                FUCK::SetTooltip("Unpaused gameplay seconds after starting a new game during which startup utility quests grant 0 XP.");
                DrawSliderFloatCommit("Post-Load Grace Window", &q.postLoadGraceSeconds, 0.0f, 30.0f, "%.1f s");
                FUCK::SetTooltip("Unpaused gameplay seconds after loading a save during which maintenance quests grant 0 XP.");
                DrawSliderFloatCommit("Repeatable Radiant Multiplier", &q.radiantQuestMult, 0.0f, 2.0f, "%.2fx");

                DrawDragFloatCommit("Standard Objective XP", &q.objectiveXP, 0.5f, 0.0f, 500.0f, "%.1f XP");
                DrawDragFloatCommit("Misc Objective XP", &q.miscObjectiveXP, 0.5f, 0.0f, 500.0f, "%.1f XP");

                FUCK::SeparatorText("Quest Completion XP by Category");
                DrawDragFloatCommit("Main Quest", &q.mainQuestXP, 1.0f, 0.0f, 2000.0f, "%.0f XP");
                DrawDragFloatCommit("Daedric Quest", &q.daedricQuestXP, 1.0f, 0.0f, 2000.0f, "%.0f XP");
                DrawDragFloatCommit("Dawnguard", &q.dawnguardXP, 1.0f, 0.0f, 2000.0f, "%.0f XP");
                DrawDragFloatCommit("Dragonborn", &q.dragonbornXP, 1.0f, 0.0f, 2000.0f, "%.0f XP");
                DrawDragFloatCommit("Civil War", &q.civilWarXP, 1.0f, 0.0f, 2000.0f, "%.0f XP");
                DrawDragFloatCommit("College of Winterhold", &q.magesGuildXP, 1.0f, 0.0f, 2000.0f, "%.0f XP");
                DrawDragFloatCommit("Thieves Guild", &q.thievesGuildXP, 1.0f, 0.0f, 2000.0f, "%.0f XP");
                DrawDragFloatCommit("Dark Brotherhood", &q.darkBrotherhoodXP, 1.0f, 0.0f, 2000.0f, "%.0f XP");
                DrawDragFloatCommit("Companions", &q.companionsXP, 1.0f, 0.0f, 2000.0f, "%.0f XP");
                DrawDragFloatCommit("Side Quest", &q.sideQuestXP, 1.0f, 0.0f, 2000.0f, "%.0f XP");
                DrawDragFloatCommit("Misc Quest", &q.miscQuestXP, 1.0f, 0.0f, 2000.0f, "%.0f XP");
                DrawDragFloatCommit("Untyped (None)", &q.noneTypeQuestXP, 1.0f, 0.0f, 2000.0f, "%.0f XP");
                FUCK::EndDisabled();
            }

            if (FUCK::CollapsingHeader("Location Discovery & Clearing")) {
                auto& ex = cfg.exploration;
                if (FUCK::Checkbox("Enable Map Marker Discovery XP", &ex.discoveryEnabled)) CommitConfigChange(false);
                if (FUCK::Checkbox("Enable Location Clearing XP", &ex.clearingEnabled)) CommitConfigChange(false);
                DrawSliderFloatCommit("Repeat-Clear Multiplier", &ex.repeatClearMult, 0.0f, 1.0f, "%.2fx");
                FUCK::SetTooltip("Multiplier applied on subsequent clears after a dungeon respawns (first clear pays 1.00x).");

                FUCK::BeginDisabled(!ex.discoveryEnabled);
                FUCK::SeparatorText("Discovery XP");
                DrawDragFloatCommit("City##Disc", &ex.discovery.cityXP, 0.5f, 0.0f, 500.0f, "%.0f XP");
                DrawDragFloatCommit("Town##Disc", &ex.discovery.townXP, 0.5f, 0.0f, 500.0f, "%.0f XP");
                DrawDragFloatCommit("Settlement##Disc", &ex.discovery.settlementXP, 0.5f, 0.0f, 500.0f, "%.0f XP");
                DrawDragFloatCommit("Cave##Disc", &ex.discovery.caveXP, 0.5f, 0.0f, 500.0f, "%.0f XP");
                DrawDragFloatCommit("Camp##Disc", &ex.discovery.campXP, 0.5f, 0.0f, 500.0f, "%.0f XP");
                DrawDragFloatCommit("Fort##Disc", &ex.discovery.fortXP, 0.5f, 0.0f, 500.0f, "%.0f XP");
                DrawDragFloatCommit("Nordic Ruin##Disc", &ex.discovery.nordicRuinXP, 0.5f, 0.0f, 500.0f, "%.0f XP");
                DrawDragFloatCommit("Dwemer Ruin##Disc", &ex.discovery.dwemerRuinXP, 0.5f, 0.0f, 500.0f, "%.0f XP");
                DrawDragFloatCommit("Dragon Lair##Disc", &ex.discovery.dragonLairXP, 0.5f, 0.0f, 500.0f, "%.0f XP");
                DrawDragFloatCommit("Standing Stone##Disc", &ex.discovery.doomstoneXP, 0.5f, 0.0f, 500.0f, "%.0f XP");
                DrawDragFloatCommit("Shrine##Disc", &ex.discovery.shrineXP, 0.5f, 0.0f, 500.0f, "%.0f XP");
                DrawDragFloatCommit("Orc Stronghold##Disc", &ex.discovery.orcStrongholdXP, 0.5f, 0.0f, 500.0f, "%.0f XP");
                DrawDragFloatCommit("Giant Camp##Disc", &ex.discovery.giantCampXP, 0.5f, 0.0f, 500.0f, "%.0f XP");
                DrawDragFloatCommit("Grove##Disc", &ex.discovery.groveXP, 0.5f, 0.0f, 500.0f, "%.0f XP");
                DrawDragFloatCommit("Landmark##Disc", &ex.discovery.landmarkXP, 0.5f, 0.0f, 500.0f, "%.0f XP");
                DrawDragFloatCommit("Fallback Default##Disc", &ex.discovery.defaultXP, 0.5f, 0.0f, 500.0f, "%.0f XP");
                FUCK::EndDisabled();

                FUCK::BeginDisabled(!ex.clearingEnabled);
                FUCK::SeparatorText("Location Clearing XP");
                DrawDragFloatCommit("Cave##Clr", &ex.clearing.caveXP, 1.0f, 0.0f, 1000.0f, "%.0f XP");
                DrawDragFloatCommit("Camp##Clr", &ex.clearing.campXP, 1.0f, 0.0f, 1000.0f, "%.0f XP");
                DrawDragFloatCommit("Fort##Clr", &ex.clearing.fortXP, 1.0f, 0.0f, 1000.0f, "%.0f XP");
                DrawDragFloatCommit("Nordic Ruin##Clr", &ex.clearing.nordicRuinXP, 1.0f, 0.0f, 1000.0f, "%.0f XP");
                DrawDragFloatCommit("Dwemer Ruin##Clr", &ex.clearing.dwemerRuinXP, 1.0f, 0.0f, 1000.0f, "%.0f XP");
                DrawDragFloatCommit("Dragon Lair##Clr", &ex.clearing.dragonLairXP, 1.0f, 0.0f, 1000.0f, "%.0f XP");
                DrawDragFloatCommit("Shrine##Clr", &ex.clearing.shrineXP, 1.0f, 0.0f, 1000.0f, "%.0f XP");
                DrawDragFloatCommit("Orc Stronghold##Clr", &ex.clearing.orcStrongholdXP, 1.0f, 0.0f, 1000.0f, "%.0f XP");
                DrawDragFloatCommit("Giant Camp##Clr", &ex.clearing.giantCampXP, 1.0f, 0.0f, 1000.0f, "%.0f XP");
                DrawDragFloatCommit("Fallback Default##Clr", &ex.clearing.defaultXP, 1.0f, 0.0f, 1000.0f, "%.0f XP");
                FUCK::EndDisabled();
            }

            if (FUCK::CollapsingHeader("Books & Lore Reading")) {
                auto& bk = cfg.books;
                if (FUCK::Checkbox("Enable First-Time Book Reading XP", &bk.enabled)) CommitConfigChange(false);

                FUCK::BeginDisabled(!bk.enabled);
                FUCK::DragInt("Minimum Gold Value", &bk.minValue, 0.5f, 0, 1000, "%d g");
                if (FUCK::IsItemDeactivatedAfterEdit()) {
                    bk.minValue = std::clamp(bk.minValue, 0, 10000);
                    CommitConfigChange(false);
                }

                DrawDragFloatCommit("Book Base XP", &bk.baseXP, 0.25f, 0.0f, 200.0f, "%.1f XP");
                DrawSliderFloatCommit("Value Sqrt Multiplier", &bk.valueSqrtMult, 0.0f, 5.0f, "%.2f");
                DrawDragFloatCommit("Max XP per Book", &bk.maxXP, 0.5f, 1.0f, 500.0f, "%.1f XP");

                if (FUCK::Checkbox("Exclude Notes, Letters, Scrolls & Recipes", &bk.excludeNotesAndRecipes)) CommitConfigChange(false);
                if (FUCK::Checkbox("Exclude Skill Books", &bk.excludeSkillBooks)) CommitConfigChange(false);
                if (FUCK::Checkbox("Exclude Spell Tomes", &bk.excludeSpellTomes)) CommitConfigChange(false);

                auto previewBook = [&](int a_val) {
                    return std::min(bk.maxXP, bk.baseXP + std::sqrt(static_cast<float>(a_val)) * bk.valueSqrtMult);
                };
                FUCK::TextDisabled(
                    "Sample curve: 25g -> %.1f XP  |  75g -> %.1f XP  |  250g -> %.1f XP",
                    previewBook(25),
                    previewBook(75),
                    previewBook(250));
                FUCK::EndDisabled();
            }
        }

        void DrawKillXPTab()
        {
            const auto guard = Settings::Lock();
            auto& cfg = Settings::Mutable();
            auto& kl = cfg.kills;

            FUCK::SeparatorText("Kill Attribution & Anti-Cheese");
            if (FUCK::Checkbox("Enable Dynamic Kill XP", &kl.enabled)) CommitConfigChange(false);

            FUCK::BeginDisabled(!kl.enabled);
            if (FUCK::Checkbox("Hostile Enemies Only", &kl.hostileOnly)) CommitConfigChange(false);
            FUCK::SetTooltip("Suppresses XP from murdering friendly NPCs, town guards, or passive wildlife.");

            DrawSliderFloatCommit("Damage Contribution Threshold", &kl.damageThreshold, 0.0f, 1.0f, "%.2f");
            FUCK::SetTooltip("Fraction of an enemy's effective max health the player team must deal to earn Kill XP.");

            if (FUCK::Checkbox("Count Summon & Reanimated Minion Damage", &kl.countMinionDamage)) CommitConfigChange(false);
            if (FUCK::Checkbox("Count Follower Damage Toward Threshold", &kl.countFollowerDamage)) CommitConfigChange(false);
            if (FUCK::Checkbox("Award XP for Killing Enemy Summons / Reanimates", &kl.killSummonedOrReanimatedXP)) CommitConfigChange(false);
            FUCK::SetTooltip("Keep Off so self-summon or necromancer minion farming never yields XP.");

            DrawSliderFloatCommit("Environmental / Shout Tag Window", &kl.environmentalTagWindow, 0.0f, 30.0f, "%.1f s");
            FUCK::SetTooltip("Credits fall or trap kills after pushing an enemy with Unrelenting Force or a shield bash.");

            FUCK::SeparatorText("Level-Gap & Boss Scaling");
            DrawSliderFloatCommit("Level-Gap Exponent", &kl.levelFactor, 0.0f, 2.0f, "%.2f");
            FUCK::SetTooltip("Scales XP by clamp((enemyLevel / playerLevel)^Exponent, Min, Max).");
            DrawSliderFloatCommit("Min Level Multiplier", &kl.minLevelMult, 0.0f, 1.0f, "%.2fx");
            DrawSliderFloatCommit("Max Level Multiplier", &kl.maxLevelMult, 1.0f, 5.0f, "%.2fx");
            DrawSliderFloatCommit("Dungeon Boss Multiplier", &kl.bossMult, 1.0f, 5.0f, "%.2fx");
            DrawSliderFloatCommit("Unique NPC Multiplier", &kl.uniqueMult, 1.0f, 5.0f, "%.2fx");

            FUCK::SeparatorText("Engaged Party Split");
            if (FUCK::Checkbox("Enable Engaged Follower Split", &kl.partySplitEnabled)) CommitConfigChange(false);
            FUCK::BeginDisabled(!kl.partySplitEnabled);
            DrawDragFloatCommit("Engagement Radius", &kl.partyEngageRadius, 25.0f, 500.0f, 10000.0f, "%.0f u");
            FUCK::SetTooltip("Followers waiting outside this radius or passive pets/mounts never reduce your XP.");
            DrawSliderFloatCommit("Penalty per Engaged Follower", &kl.perFollowerPenalty, 0.0f, 0.50f, "%.2f");
            DrawSliderFloatCommit("Minimum Party Multiplier Floor", &kl.minPartyMult, 0.10f, 1.0f, "%.2fx");
            FUCK::EndDisabled();

            FUCK::SeparatorText("Archetype Base XP (Zero-Patcher)");
            DrawDragFloatCommit("Dragon", &kl.baseXP.dragon, 1.0f, 0.0f, 2000.0f, "%.0f XP");
            DrawDragFloatCommit("Dragon Priest", &kl.baseXP.dragonPriest, 1.0f, 0.0f, 2000.0f, "%.0f XP");
            DrawDragFloatCommit("Giant / Lurker", &kl.baseXP.giant, 1.0f, 0.0f, 2000.0f, "%.0f XP");
            DrawDragFloatCommit("Daedra", &kl.baseXP.daedra, 0.5f, 0.0f, 1000.0f, "%.0f XP");
            DrawDragFloatCommit("Dwarven Automaton", &kl.baseXP.dwarvenAutomaton, 0.5f, 0.0f, 1000.0f, "%.0f XP");
            DrawDragFloatCommit("Vampire", &kl.baseXP.vampire, 0.5f, 0.0f, 1000.0f, "%.0f XP");
            DrawDragFloatCommit("Humanoid", &kl.baseXP.humanoid, 0.5f, 0.0f, 1000.0f, "%.0f XP");
            DrawDragFloatCommit("Undead / Ghost", &kl.baseXP.undead, 0.5f, 0.0f, 1000.0f, "%.0f XP");
            DrawDragFloatCommit("Beast / Creature", &kl.baseXP.beast, 0.5f, 0.0f, 1000.0f, "%.0f XP");
            DrawDragFloatCommit("Critter", &kl.baseXP.critter, 0.25f, 0.0f, 200.0f, "%.1f XP");
            FUCK::EndDisabled();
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
            FUCK::SeparatorText("Recent XP Events (Hover Any Entry for Formula Breakdown)");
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
                    if (!ev.breakdown.empty()) FUCK::SetTooltip(ev.breakdown.c_str());

                    FUCK::TableNextColumn();
                    FUCK::Text("%s", ev.sourceTag.c_str());
                    if (!ev.breakdown.empty()) FUCK::SetTooltip(ev.breakdown.c_str());

                    FUCK::TableNextColumn();
                    FUCK::Text("%s", ev.label.c_str());
                    if (!ev.breakdown.empty()) FUCK::SetTooltip(ev.breakdown.c_str());

                    FUCK::TableNextColumn();
                    FUCK::TextColored(kAccentGold, "%+.1f XP", ev.finalPoints);
                    if (!ev.breakdown.empty()) FUCK::SetTooltip(ev.breakdown.c_str());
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
