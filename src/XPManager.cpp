#include "PCH.h"
#include "XPManager.h"

#include "Curve.h"
#include "Notify.h"
#include "Settings.h"

namespace XPManager
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        struct PendingGrant
        {
            float rawPoints{ 0.0f };
            std::string sourceTag;
            std::string label;
            bool applyGlobalMult{ true };
            bool showHud{ true };
            std::string breakdown;
        };

        struct StoredEvent
        {
            Clock::time_point timestamp;
            float rawPoints{ 0.0f };
            float finalPoints{ 0.0f };
            std::string sourceTag;
            std::string label;
            std::string breakdown;
        };

        std::mutex g_queueMutex;
        std::vector<PendingGrant> g_pending;
        std::atomic<bool> g_hasPending{ false };
        std::atomic<bool> g_menuOpen{ false };

        std::mutex g_historyMutex;
        std::vector<StoredEvent> g_history;

        float g_coalescedXP{ 0.0f };
        std::uint32_t g_coalescedCount{ 0 };
        std::string g_coalescedLabel;
        Clock::time_point g_burstStart{};

        std::atomic<std::uint16_t> g_snapLevel{ 1 };
        std::atomic<float> g_snapXP{ 0.0f };
        std::atomic<float> g_snapThreshold{ 100.0f };
        std::atomic<bool> g_snapAtCap{ false };
        std::atomic<bool> g_snapValid{ false };

        void PushHistory(
            float a_raw,
            float a_final,
            std::string_view a_tag,
            std::string_view a_label,
            std::string_view a_breakdown)
        {
            const std::lock_guard<std::mutex> lock(g_historyMutex);
            if (g_history.size() >= kMaxRecentEvents) {
                g_history.erase(g_history.begin());
            }
            g_history.push_back(StoredEvent{
                Clock::now(),
                a_raw,
                a_final,
                std::string(a_tag),
                std::string(a_label),
                std::string(a_breakdown) });
        }

        [[nodiscard]] std::string FormatXPText(float a_amount, std::uint32_t a_count, std::string_view a_label)
        {
            const std::string amt = (std::abs(a_amount - std::round(a_amount)) < 0.05f) ?
                                        std::format("+{:.0f} XP", a_amount) :
                                        std::format("+{:.1f} XP", a_amount);
            if (a_count == 1 && !a_label.empty() && a_label != "Console" && a_label != "Test") {
                return std::format("{} ({})", amt, a_label);
            }
            return amt;
        }

        void RefreshAtomicSnapshot()
        {
            Curve::UpdateVanillaGMSTCache();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                g_snapValid.store(false, std::memory_order_relaxed);
                return;
            }
            const auto* skills = player->GetInfoRuntimeData().skills;
            if (!skills || !skills->data) {
                g_snapValid.store(false, std::memory_order_relaxed);
                return;
            }

            const std::uint16_t lvl = player->GetLevel();
            g_snapLevel.store(lvl, std::memory_order_relaxed);
            g_snapXP.store(skills->data->xp, std::memory_order_relaxed);
            {
                const auto guard = Settings::Lock();
                const auto& cfg = Settings::Mutable();
                g_snapThreshold.store(Curve::GetThresholdForConfig(lvl, cfg), std::memory_order_relaxed);
                g_snapAtCap.store(cfg.maxPlayerLevel > 0 && static_cast<int>(lvl) >= cfg.maxPlayerLevel, std::memory_order_relaxed);
            }
            g_snapValid.store(true, std::memory_order_relaxed);
        }

        void FlushCoalescedHUD(const Settings::Config& a_cfg)
        {
            if (g_coalescedXP <= 0.0f) return;

            const std::string text = FormatXPText(g_coalescedXP, g_coalescedCount, g_coalescedLabel);
            auto* player = RE::PlayerCharacter::GetSingleton();
            const float currentXP = (player && player->GetInfoRuntimeData().skills && player->GetInfoRuntimeData().skills->data) ?
                                        player->GetInfoRuntimeData().skills->data->xp :
                                        0.0f;

            switch (a_cfg.hudFeedback) {
            case Settings::HudFeedbackMode::kAnimatedMeter:
                // HUDNotifications::Update animates LevelUpMeter from levelPoints to currentXP and updates levelPoints on kSkillIncrease (Ghidra 1.6.1170 decomp @ 0x140920de9-0x1409210b0).
                Notify::ShowBanner(RE::HUD_MESSAGE_TYPE::kSkillIncrease, text.c_str());
                break;

            case Settings::HudFeedbackMode::kTopLeftNotification:
                Notify::Show(text.c_str());
                Curve::SyncHUDMeterPoints(currentXP);
                break;

            case Settings::HudFeedbackMode::kSilent:
            default:
                Curve::SyncHUDMeterPoints(currentXP);
                break;
            }

            logger::info("Flushed coalesced XP burst: {} ({} event(s)).", text, g_coalescedCount);
            g_coalescedXP = 0.0f;
            g_coalescedCount = 0;
            g_coalescedLabel.clear();
        }
    }

    void EnqueueGrant(
        float a_rawPoints,
        std::string a_sourceTag,
        std::string a_label,
        bool a_applyGlobalMult,
        bool a_showHud,
        std::string a_breakdown)
    {
        const std::lock_guard<std::mutex> lock(g_queueMutex);
        g_pending.push_back(PendingGrant{
            a_rawPoints,
            std::move(a_sourceTag),
            std::move(a_label),
            a_applyGlobalMult,
            a_showHud,
            std::move(a_breakdown) });
        g_hasPending.store(true, std::memory_order_release);
    }

    float GrantImmediate(
        float a_rawPoints,
        std::string_view a_sourceTag,
        std::string_view a_label,
        bool a_applyGlobalMult,
        bool a_showHud,
        std::string_view a_breakdown)
    {
        if (!std::isfinite(a_rawPoints) || a_rawPoints == 0.0f) return 0.0f;

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return 0.0f;

        auto* skills = player->GetInfoRuntimeData().skills;
        if (!skills || !skills->data) return 0.0f;

        const auto cfg = Settings::Snapshot();
        const std::uint16_t level = player->GetLevel();
        if (a_rawPoints > 0.0f && cfg.maxPlayerLevel > 0 && static_cast<int>(level) >= cfg.maxPlayerLevel) {
            logger::info("Suppressed {:.2f} XP ({}) at MaxPlayerLevel {}.", a_rawPoints, a_sourceTag, cfg.maxPlayerLevel);
            return 0.0f;
        }

        const float finalPoints = a_applyGlobalMult ? (a_rawPoints * cfg.globalXPMult) : a_rawPoints;
        if (!std::isfinite(finalPoints) || finalPoints == 0.0f) return 0.0f;

        auto* data = skills->data;
        if (data->levelThreshold <= 0.0f) {
            data->levelThreshold = Curve::GetThresholdForConfig(level, cfg);
        }

        const float oldXP = data->xp;
        data->xp = std::max(0.0f, oldXP + finalPoints);
        const float applied = data->xp - oldXP;

        std::string fullBreakdown;
        if (!a_breakdown.empty()) {
            if (a_applyGlobalMult && std::abs(cfg.globalXPMult - 1.0f) >= 0.001f) {
                fullBreakdown = std::format("{} x Global {:.2f} = {:+.1f} XP", a_breakdown, cfg.globalXPMult, applied);
            } else {
                fullBreakdown = std::format("{} = {:+.1f} XP", a_breakdown, applied);
            }
        } else if (a_applyGlobalMult && std::abs(cfg.globalXPMult - 1.0f) >= 0.001f) {
            fullBreakdown = std::format("Base {:.1f} x Global {:.2f} = {:+.1f} XP", a_rawPoints, cfg.globalXPMult, applied);
        } else {
            fullBreakdown = std::format("Base {:.1f} = {:+.1f} XP", a_rawPoints, applied);
        }

        PushHistory(a_rawPoints, applied, a_sourceTag, a_label, fullBreakdown);
        logger::info(
            "Awarded {:.2f} XP (raw {:.2f}, source={}, label='{}', math='{}'): {:.2f} -> {:.2f} / {:.2f}.",
            applied,
            a_rawPoints,
            a_sourceTag,
            a_label,
            fullBreakdown,
            oldXP,
            data->xp,
            data->levelThreshold);

        if (a_showHud && applied > 0.0f) {
            if (g_coalescedCount == 0) {
                g_burstStart = Clock::now();
            }
            g_coalescedXP += applied;
            ++g_coalescedCount;
            g_coalescedLabel = std::string(a_label);

            if (cfg.coalesceWindow <= 0.0f) {
                FlushCoalescedHUD(cfg);
            }
        } else if (g_coalescedCount == 0) {
            Curve::SyncHUDMeterPoints(data->xp);
        }

        RefreshAtomicSnapshot();
        return applied;
    }

    void RecordSkillXP(RE::ActorValue a_skill, float a_xpDelta)
    {
        if (!std::isfinite(a_xpDelta) || a_xpDelta <= 0.0f) return;

        std::string_view skillLabel = "Skill";
        if (const auto idx = Settings::SkillIndex(a_skill)) {
            skillLabel = Settings::kSkills[*idx].label;
        }
        PushHistory(
            a_xpDelta,
            a_xpDelta,
            "Skill",
            skillLabel,
            std::format("{} rank-up = {:+.1f} XP", skillLabel, a_xpDelta));
        RefreshAtomicSnapshot();
    }

    void Update()
    {
        if (g_hasPending.load(std::memory_order_acquire)) {
            std::vector<PendingGrant> drained;
            {
                const std::lock_guard<std::mutex> lock(g_queueMutex);
                if (!g_pending.empty()) {
                    drained.swap(g_pending);
                }
                g_hasPending.store(false, std::memory_order_relaxed);
            }

            for (const auto& req : drained) {
                (void)GrantImmediate(req.rawPoints, req.sourceTag, req.label, req.applyGlobalMult, req.showHud, req.breakdown);
            }
        }

        if (g_menuOpen.load(std::memory_order_relaxed)) {
            RefreshAtomicSnapshot();
        }

        if (g_coalescedXP <= 0.0f) return;

        auto* ui = RE::UI::GetSingleton();
        if (!ui || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME) || ui->IsMenuOpen(RE::MainMenu::MENU_NAME)) {
            return;
        }

        const auto cfg = Settings::Snapshot();
        const double elapsed = std::chrono::duration<double>(Clock::now() - g_burstStart).count();
        if (elapsed >= static_cast<double>(cfg.coalesceWindow)) {
            FlushCoalescedHUD(cfg);
        }
    }

    void ResetTransientState()
    {
        {
            const std::lock_guard<std::mutex> lock(g_queueMutex);
            g_pending.clear();
            g_hasPending.store(false, std::memory_order_relaxed);
        }
        {
            const std::lock_guard<std::mutex> lock(g_historyMutex);
            g_history.clear();
        }
        g_coalescedXP = 0.0f;
        g_coalescedCount = 0;
        g_coalescedLabel.clear();
        g_snapValid.store(false, std::memory_order_relaxed);
    }

    void RefreshSnapshot()
    {
        RefreshAtomicSnapshot();
    }

    void SetMenuOpen(bool a_open) noexcept
    {
        g_menuOpen.store(a_open, std::memory_order_relaxed);
    }

    std::vector<XPEventRecord> RecentEventsSnapshot()
    {
        const std::lock_guard<std::mutex> lock(g_historyMutex);
        const auto now = Clock::now();
        std::vector<XPEventRecord> out;
        out.reserve(g_history.size());
        for (auto it = g_history.rbegin(); it != g_history.rend(); ++it) {
            out.push_back(XPEventRecord{
                std::chrono::duration<double>(now - it->timestamp).count(),
                it->rawPoints,
                it->finalPoints,
                it->sourceTag,
                it->label,
                it->breakdown });
        }
        return out;
    }

    PlayerStatusSnapshot StatusSnapshot() noexcept
    {
        return PlayerStatusSnapshot{
            g_snapLevel.load(std::memory_order_relaxed),
            g_snapXP.load(std::memory_order_relaxed),
            g_snapThreshold.load(std::memory_order_relaxed),
            g_snapAtCap.load(std::memory_order_relaxed),
            g_snapValid.load(std::memory_order_relaxed) };
    }
}
