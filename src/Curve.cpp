#include "PCH.h"
#include "Curve.h"

#include "XPManager.h"

namespace Curve
{
    namespace
    {
        // Cached on the main thread so FLICK's render-thread curve preview never touches GameSettingCollection directly.
        std::atomic<float> g_vanillaBase{ 75.0f };
        std::atomic<float> g_vanillaMult{ 25.0f };
    }

    void UpdateVanillaGMSTCache() noexcept
    {
        if (auto* gmst = RE::GameSettingCollection::GetSingleton()) {
            if (const auto* sBase = gmst->GetSetting("fXPLevelUpBase"); sBase && std::isfinite(sBase->data.f)) {
                g_vanillaBase.store(sBase->data.f, std::memory_order_relaxed);
            }
            if (const auto* sMult = gmst->GetSetting("fXPLevelUpMult"); sMult && std::isfinite(sMult->data.f)) {
                g_vanillaMult.store(sMult->data.f, std::memory_order_relaxed);
            }
        }
    }

    float GetVanillaThreshold(std::uint16_t a_level) noexcept
    {
        const float base = g_vanillaBase.load(std::memory_order_relaxed);
        const float mult = g_vanillaMult.load(std::memory_order_relaxed);
        const float raw = base + static_cast<float>(a_level) * mult;
        return std::isfinite(raw) ? std::max(1.0f, raw) : 100.0f;
    }

    float GetThresholdForConfig(std::uint16_t a_level, const Settings::Config& a_cfg) noexcept
    {
        const float lvl = std::max(1.0f, static_cast<float>(a_level));
        switch (a_cfg.curveMode) {
        case Settings::CurveMode::kVanilla:
            return GetVanillaThreshold(a_level);

        case Settings::CurveMode::kBreakpoints: {
            if (a_cfg.breakpoints.empty()) return GetVanillaThreshold(a_level);
            const Settings::Breakpoint* active = &a_cfg.breakpoints.front();
            for (const auto& bp : a_cfg.breakpoints) {
                if (bp.level <= static_cast<int>(a_level)) {
                    active = &bp;
                } else {
                    break;
                }
            }
            const int delta = std::max(0, static_cast<int>(a_level) - active->level);
            const float raw = active->base + active->slope * static_cast<float>(delta);
            return std::isfinite(raw) ? std::max(1.0f, raw) : 100.0f;
        }

        case Settings::CurveMode::kFormula:
        default: {
            float nonLinear = 0.0f;
            if (a_cfg.formulaQuadratic != 0.0f) {
                nonLinear = a_cfg.formulaQuadratic * std::pow(lvl, a_cfg.formulaExponent);
            }
            const float raw = a_cfg.formulaBase + a_cfg.formulaLinear * lvl + nonLinear;
            return std::isfinite(raw) ? std::max(1.0f, raw) : 100.0f;
        }
        }
    }

    float GetThreshold(std::uint16_t a_level)
    {
        const auto guard = Settings::Lock();
        return GetThresholdForConfig(a_level, Settings::Mutable());
    }

    bool IsAtLevelCap(std::uint16_t a_level)
    {
        const auto guard = Settings::Lock();
        const int cap = Settings::Mutable().maxPlayerLevel;
        return cap > 0 && static_cast<int>(a_level) >= cap;
    }

    void SyncHUDMeterPoints(float a_xp)
    {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;

        auto hud = ui->GetMenu<RE::HUDMenu>(RE::HUDMenu::MENU_NAME);
        if (!hud) return;

        // Match VTABLE_HUDNotifications directly so we do not depend on RTDynamicCast across runtimes (CommonLibSSE-NG/include/RE/H/HUDNotifications.h:19,51).
        static const std::uintptr_t notifVtbl = REL::Relocation<std::uintptr_t>{ RE::VTABLE_HUDNotifications[0] }.address();
        for (auto* obj : hud->GetRuntimeData().objects) {
            if (!obj) continue;
            const auto vtbl = *reinterpret_cast<const std::uintptr_t*>(obj);
            if (vtbl == notifVtbl) {
                static_cast<RE::HUDNotifications*>(obj)->levelPoints = a_xp;
            }
        }
    }

    void RefreshPlayerThreshold(bool a_preserveProgress)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            XPManager::RefreshSnapshot();
            return;
        }

        auto* skills = player->GetInfoRuntimeData().skills;
        if (!skills || !skills->data) {
            XPManager::RefreshSnapshot();
            return;
        }

        auto* data = skills->data;
        const std::uint16_t level = player->GetLevel();
        const float newThreshold = GetThreshold(level);
        const float oldThreshold = data->levelThreshold;

        if (a_preserveProgress && oldThreshold > 0.0f && std::abs(newThreshold - oldThreshold) > 0.01f) {
            const float ratio = std::max(0.0f, data->xp / oldThreshold);
            const float rescaled = ratio * newThreshold;
            logger::info(
                "Migrated XP progress at level {}: {:.2f}/{:.2f} ({:.1f}%) -> {:.2f}/{:.2f}.",
                level,
                data->xp,
                oldThreshold,
                ratio * 100.0f,
                rescaled,
                newThreshold);
            data->xp = rescaled;
        }

        data->levelThreshold = newThreshold;
        SyncHUDMeterPoints(data->xp);
        XPManager::RefreshSnapshot();
    }
}
