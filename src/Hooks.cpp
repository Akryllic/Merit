#include "PCH.h"
#include "Hooks.h"

#include "CallSite.h"
#include "Curve.h"
#include "Settings.h"
#include "Sources.h"
#include "XPManager.h"

namespace Hooks
{
    namespace
    {
        RE::Setting* g_fXPPerSkillRank{ nullptr };
        float g_baseFXPPerSkillRank{ 1.0f };

        [[nodiscard]] std::uintptr_t PlayerSingletonAddress()
        {
            return REL::Relocation<std::uintptr_t>{ RELOCATION_ID(517014, 403521) }.address();
        }

        [[nodiscard]] float RestingSkillRankFactor(const Settings::Config& a_cfg)
        {
            if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                if (a_cfg.maxPlayerLevel > 0 && static_cast<int>(player->GetLevel()) >= a_cfg.maxPlayerLevel) {
                    return 0.0f;
                }
            }
            return g_baseFXPPerSkillRank * a_cfg.skillXPWeight * a_cfg.globalXPMult;
        }

        // Main::Update ticks the startup grace clock, drains cross-thread XP requests, and flushes coalesced HUD bursts (Ghidra 1.6.1170 @ 0x140646ac6).
        struct MainUpdateHook
        {
            using Func = void();
            static inline REL::Relocation<Func> orig;

            static void Thunk()
            {
                orig();
                Sources::TickGraceClock();
                XPManager::Update();
            }
        };

        // Both skill advancement paths funnel through ModSkillPoints, which multiplies skill-rank delta by fXPPerSkillRank (Ghidra 1.6.1170 decomp @ 0x14077ae60).
        template <std::size_t Index>
        struct ModSkillPointsHook
        {
            using Func = void(
                RE::PlayerCharacter::PlayerSkills*,
                RE::ActorValue,
                float,
                RE::TESForm*,
                std::uint32_t,
                bool,
                bool);
            static inline REL::Relocation<Func> orig;

            static void Thunk(
                RE::PlayerCharacter::PlayerSkills* a_skills,
                RE::ActorValue a_skill,
                float a_amount,
                RE::TESForm* a_source,
                std::uint32_t a_unk5,
                bool a_silent,
                bool a_preventXP)
            {
                const float xpBefore = (a_skills && a_skills->data) ? a_skills->data->xp : 0.0f;

                const auto cfg = Settings::Snapshot();
                const float resting = RestingSkillRankFactor(cfg);
                float activeFactor = 0.0f;
                if (const auto idx = Settings::SkillIndex(a_skill)) {
                    activeFactor = resting * cfg.perSkillWeights[*idx];
                }

                if (g_fXPPerSkillRank) {
                    g_fXPPerSkillRank->data.f = activeFactor;
                }

                orig(a_skills, a_skill, a_amount, a_source, a_unk5, a_silent, a_preventXP);

                if (g_fXPPerSkillRank) {
                    g_fXPPerSkillRank->data.f = resting;
                }

                const float xpAfter = (a_skills && a_skills->data) ? a_skills->data->xp : xpBefore;
                if (xpAfter > xpBefore) {
                    XPManager::RecordSkillXP(a_skill, xpAfter - xpBefore);
                }
            }
        };

        // Vanilla GetLevelProgress ignores PlayerSkills::Data::levelThreshold and recomputes from GMSTs for all 9 UI/save callers (Ghidra 1.6.1170 decomp @ 0x14077ae10).
        template <std::size_t Index>
        struct GetLevelProgressHook
        {
            using Func = void(RE::PlayerCharacter::PlayerSkills*, float*, float*);
            static inline REL::Relocation<Func> orig;

            static void Thunk(RE::PlayerCharacter::PlayerSkills* a_skills, float* a_outXP, float* a_outThreshold)
            {
                orig(a_skills, a_outXP, a_outThreshold);
                if (!a_skills || !a_skills->data) return;

                auto* player = RE::PlayerCharacter::GetSingleton();
                const std::uint16_t level = player ? player->GetLevel() : 1;
                if (a_skills->data->levelThreshold <= 0.0f) {
                    a_skills->data->levelThreshold = Curve::GetThreshold(level);
                }

                // Report 0 XP at MaxPlayerLevel so HUDNotifications::Update (0x1409211cc) never fires the 5-minute level-up reminder.
                const bool capped = Curve::IsAtLevelCap(level);
                if (a_outXP) *a_outXP = capped ? 0.0f : a_skills->data->xp;
                if (a_outThreshold) *a_outThreshold = a_skills->data->levelThreshold;
            }
        };

        // AdvanceLevel subtracts the old levelThreshold, then overwrites it with the vanilla GMST formula (Ghidra 1.6.1170 decomp @ 0x14077b4d0).
        template <std::size_t Index>
        struct AdvanceLevelHook
        {
            using Func = void(RE::PlayerCharacter::PlayerSkills*, bool);
            static inline REL::Relocation<Func> orig;

            static void Thunk(RE::PlayerCharacter::PlayerSkills* a_skills, bool a_addThreshold)
            {
                orig(a_skills, a_addThreshold);
                if (a_skills && a_skills->data) {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    const std::uint16_t level = player ? player->GetLevel() : 1;
                    a_skills->data->levelThreshold = Curve::GetThreshold(level);
                }
                SyncSkillXPGMST();
                XPManager::RefreshSnapshot();
            }
        };

        // InitSkills sets the level 1 threshold from vanilla GMSTs during startup and reset (Ghidra 1.6.1170 decomp @ 0x14077baf0).
        template <std::size_t Index>
        struct InitSkillsHook
        {
            using Func = void(RE::PlayerCharacter::PlayerSkills*);
            static inline REL::Relocation<Func> orig;

            static void Thunk(RE::PlayerCharacter::PlayerSkills* a_skills)
            {
                orig(a_skills);
                if (a_skills && a_skills->data) {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    const std::uint16_t level = player ? player->GetLevel() : 1;
                    a_skills->data->levelThreshold = Curve::GetThreshold(level);
                }
                SyncSkillXPGMST();
                XPManager::RefreshSnapshot();
            }
        };

        struct PlayerInitValuesVFunc
        {
            using Func = void(RE::PlayerCharacter*);
            static inline REL::Relocation<Func> orig;

            static void Thunk(RE::PlayerCharacter* a_player)
            {
                orig(a_player);
                if (!a_player) return;
                if (auto* skills = a_player->GetInfoRuntimeData().skills; skills && skills->data) {
                    skills->data->levelThreshold = Curve::GetThreshold(a_player->GetLevel());
                }
                SyncSkillXPGMST();
                XPManager::RefreshSnapshot();
            }
        };

        // CanLevelUp gates Sleep, TweenMenu, StatsMenu, and UpdateLevel; returning false enforces MaxPlayerLevel cleanly (Ghidra 1.6.1170 decomp @ 0x14077b400).
        template <std::size_t Index>
        struct CanLevelUpHook
        {
            using Func = bool(RE::PlayerCharacter::PlayerSkills*);
            static inline REL::Relocation<Func> orig;

            static bool Thunk(RE::PlayerCharacter::PlayerSkills* a_skills)
            {
                if (a_skills && a_skills->data && a_skills->data->levelThreshold <= 0.0f) {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    const std::uint16_t level = player ? player->GetLevel() : 1;
                    a_skills->data->levelThreshold = Curve::GetThreshold(level);
                }
                const bool vanillaReady = orig(a_skills);
                if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                    if (Curve::IsAtLevelCap(player->GetLevel())) {
                        return false;
                    }
                }
                return vanillaReady;
            }
        };

        // LocationCleared::Event is an empty struct, so wrapping BGSLocation::CheckCleared captures the BGSLocation* and pre-clear everCleared flag (Ghidra 1.6.1170 decomp @ 0x1402951f0).
        template <std::size_t Index>
        struct CheckClearedHook
        {
            using Func = bool(RE::BGSLocation*, std::uint32_t, bool);
            static inline REL::Relocation<Func> orig;

            static bool CallOrig(RE::BGSLocation* a_loc, std::uint32_t a_arg2, bool a_arg3)
            {
                return orig(a_loc, a_arg2, a_arg3);
            }

            static bool Thunk(RE::BGSLocation* a_loc, std::uint32_t a_arg2, bool a_arg3)
            {
                return Sources::WrapCheckCleared(a_loc, a_arg2, a_arg3, &CallOrig);
            }
        };

        // BGSLocation::SetCleared sets cleared and everCleared directly without firing LocationCleared::Event (Ghidra 1.6.1170 decomp @ 0x140294470).
        template <std::size_t Index>
        struct SetClearedHook
        {
            using Func = void(RE::BGSLocation*, bool);
            static inline REL::Relocation<Func> orig;

            static void CallOrig(RE::BGSLocation* a_loc, bool a_cleared)
            {
                orig(a_loc, a_cleared);
            }

            static void Thunk(RE::BGSLocation* a_loc, bool a_cleared)
            {
                Sources::WrapSetCleared(a_loc, a_cleared, &CallOrig);
            }
        };

        // Every health damage source funnels through Actor::DoDamage with the raw un-rewritten attacker in arg5 (Ghidra 1.6.1170 decomp @ 0x140666e71).
        struct DoDamageModAVHook
        {
            using Func = void(RE::Actor*, RE::ACTOR_VALUE_MODIFIER, RE::ActorValue, float, RE::Actor*);
            static inline REL::Relocation<Func> orig;

            static void Thunk(
                RE::Actor* a_victim,
                RE::ACTOR_VALUE_MODIFIER a_mod,
                RE::ActorValue a_av,
                float a_delta,
                RE::Actor* a_source)
            {
                Sources::OnActorHealthDamage(a_victim, a_mod, a_av, a_delta, a_source);
                orig(a_victim, a_mod, a_av, a_delta, a_source);
            }
        };

        template <class HookT>
        bool InstallCall5(
            const char* a_name,
            REL::RelocationID a_fnId,
            std::ptrdiff_t a_offset,
            REL::RelocationID a_calleeId,
            bool a_anchored)
        {
            const std::uintptr_t site = REL::Relocation<std::uintptr_t>{ a_fnId, a_offset }.address();
            const std::uintptr_t callee = REL::Relocation<std::uintptr_t>{ a_calleeId }.address();
            const std::uintptr_t dest = CallSite::Destination(site);

            if (!CallSite::Hookable(dest, callee, a_anchored)) {
                logger::error(
                    "Hook check failed for {} at 0x{:X}: dest=0x{:X}, expected=0x{:X}, anchored={}.",
                    a_name,
                    site,
                    dest,
                    callee,
                    a_anchored);
                return false;
            }

            auto& trampoline = SKSE::GetTrampoline();
            HookT::orig = trampoline.write_call<5>(site, &HookT::Thunk);
            logger::info(
                "Installed {} at 0x{:X} -> orig 0x{:X} (expected 0x{:X}).",
                a_name,
                site,
                HookT::orig.address(),
                callee);
            return true;
        }
    }

    void Install()
    {
        const bool isAE = REL::Module::IsAtLeast(SKSE::RUNTIME_SSE_1_6_629);
        const bool is1799 = REL::Module::IsAtLeast(REL::Version(1, 7, 99, 0));
        const std::uintptr_t playerPtr = PlayerSingletonAddress();

        std::size_t installed = 0;
        constexpr std::size_t kExpectedTotal = 30;

        // 1. Main::Update (1.5.97 +0x743, 1.6.1170 +0xC26, 1.7.104 +0xC38; Ghidra 1.5.97 @ 0x1405b3733, 1.6.1170 @ 0x140646ac6, 1.7.104 @ 0x1406594a8).
        {
            const std::ptrdiff_t off = !isAE ? 0x743 : (is1799 ? 0xC38 : 0xC26);
            const std::uintptr_t site = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(35565, 36564), off }.address();
            const std::uintptr_t prevCallee = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(21438, 21873) }.address();
            const std::uintptr_t prevAltCallee = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(21438, 21923) }.address();
            const std::uintptr_t nextCallee = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(76765, 78641) }.address();
            const bool anchored = CallSite::Destination(site - 5) == prevCallee ||
                                  CallSite::Destination(site - 5) == prevAltCallee ||
                                  CallSite::Destination(site + 5) == nextCallee;
            if (InstallCall5<MainUpdateHook>("Main::Update", RELOCATION_ID(35565, 36564), off, RELOCATION_ID(21400, 21873), anchored)) {
                ++installed;
            }
        }

        // 2. ModSkillPoints callers (2 sites).
        {
            const std::uintptr_t s0 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(39413, 40488), 0x25 }.address();
            const bool a0 = CallSite::BytesMatch(s0 - 4, { 0x89, 0x44, 0x24, 0x20 }) &&
                            CallSite::BytesMatch(s0 + 5, { 0x48, 0x83, 0xC4, 0x48, 0xC3 });
            if (InstallCall5<ModSkillPointsHook<0>>("AddSkillExperience->ModSkillPoints", RELOCATION_ID(39413, 40488), 0x25, RELOCATION_ID(40554, 41561), a0)) {
                ++installed;
            }

            const std::ptrdiff_t off1 = !isAE ? 0x99 : 0x98;
            const std::uintptr_t s1 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(40555, 41562), off1 }.address();
            const bool a1 = CallSite::BytesMatch(s1 - 8, { 0x49, 0x8B, 0xCF, 0x44, 0x89, 0x6C, 0x24, 0x20 }) &&
                            CallSite::BytesMatch(s1 + 5, { 0xFF, 0xC6 });
            if (InstallCall5<ModSkillPointsHook<1>>("IncrementSkill->ModSkillPoints", RELOCATION_ID(40555, 41562), off1, RELOCATION_ID(40554, 41561), a1)) {
                ++installed;
            }
        }

        // 3. GetLevelProgress callers (9 sites).
        {
            const auto callee = RELOCATION_ID(40553, 41560);

            const std::ptrdiff_t o0 = !isAE ? 0x1F1 : 0x1F4;
            const std::uintptr_t s0 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(34769, 35672), o0 }.address();
            if (InstallCall5<GetLevelProgressHook<0>>(
                    "WriteSaveFile->GetLevelProgress",
                    RELOCATION_ID(34769, 35672),
                    o0,
                    callee,
                    CallSite::MovRcxRaxSkillsEndingAt(s0) && CallSite::BytesMatch(s0 + 5, { 0x44, 0x89, 0x7C, 0x24, 0x20 }))) {
                ++installed;
            }

            const std::ptrdiff_t o1 = !isAE ? 0x493 : (is1799 ? 0x6BE : 0x6C2);
            const std::uintptr_t s1 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(50716, 51610), o1 }.address();
            if (InstallCall5<GetLevelProgressHook<1>>(
                    "HUDMenu::Ctor->GetLevelProgress",
                    RELOCATION_ID(50716, 51610),
                    o1,
                    callee,
                    CallSite::MovRcxRaxSkillsEndingAt(s1) && CallSite::BytesMatch(s1 + 5, { 0xF3, 0x0F, 0x10 }))) {
                ++installed;
            }

            const std::ptrdiff_t o2 = !isAE ? 0x217 : 0x237;
            const std::uintptr_t s2 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(50756, 51651), o2 }.address();
            if (InstallCall5<GetLevelProgressHook<2>>(
                    "HUDNotifications::CleanUp->GetLevelProgress",
                    RELOCATION_ID(50756, 51651),
                    o2,
                    callee,
                    CallSite::MovRcxRaxSkillsEndingAt(s2) && CallSite::BytesMatch(s2 + 5, { 0xF3, 0x0F, 0x10, 0x85, 0xA0, 0x00, 0x00, 0x00 }))) {
                ++installed;
            }

            const std::ptrdiff_t o3 = !isAE ? 0x4D8 : 0x4DB;
            const std::uintptr_t s3 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(50757, 51652), o3 }.address();
            if (InstallCall5<GetLevelProgressHook<3>>(
                    "HUDNotifications::Update(Meter)->GetLevelProgress",
                    RELOCATION_ID(50757, 51652),
                    o3,
                    callee,
                    CallSite::MovRcxRaxSkillsEndingAt(s3) && CallSite::RcxLoadEndingAt(s3 + 12) == playerPtr)) {
                ++installed;
            }

            const std::ptrdiff_t o4 = !isAE ? 0x67D : 0x717;
            const std::uintptr_t s4 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(50757, 51652), o4 }.address();
            if (InstallCall5<GetLevelProgressHook<4>>(
                    "HUDNotifications::Update(Reminder)->GetLevelProgress",
                    RELOCATION_ID(50757, 51652),
                    o4,
                    callee,
                    CallSite::MovRcxRaxSkillsEndingAt(s4) && CallSite::BytesMatch(s4 + 5, { 0xF3, 0x0F, 0x10, 0x85, 0xC0, 0x01, 0x00, 0x00 }))) {
                ++installed;
            }

            const std::uintptr_t s5 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(51047, 51926), 0xDE }.address();
            if (InstallCall5<GetLevelProgressHook<5>>(
                    "LevelUpMenu::Init->GetLevelProgress",
                    RELOCATION_ID(51047, 51926),
                    0xDE,
                    callee,
                    CallSite::MovRcxRaxSkillsEndingAt(s5) && CallSite::BytesMatch(s5 + 5, { 0x8B, 0x55, 0x0F, 0x4C, 0x8B, 0xD6 }))) {
                ++installed;
            }

            const std::uintptr_t s6 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(51663, 52536), 0x176 }.address();
            if (InstallCall5<GetLevelProgressHook<6>>(
                    "StatsMenu::SetPlayerInfo->GetLevelProgress",
                    RELOCATION_ID(51663, 52536),
                    0x176,
                    callee,
                    CallSite::MovRcxRaxSkillsEndingAt(s6) && CallSite::RcxLoadEndingAt(s6 + 12) == playerPtr)) {
                ++installed;
            }

            const std::uintptr_t s7 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(51843, 52715), 0x22E }.address();
            if (InstallCall5<GetLevelProgressHook<7>>(
                    "TweenMenu::StartOpenMenuAnim->GetLevelProgress",
                    RELOCATION_ID(51843, 52715),
                    0x22E,
                    callee,
                    CallSite::MovRcxRaxSkillsEndingAt(s7) && CallSite::RcxLoadEndingAt(s7 + 12) == playerPtr)) {
                ++installed;
            }

            const std::uintptr_t s8 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(52423, 53320), 0x160 }.address();
            if (InstallCall5<GetLevelProgressHook<8>>(
                    "BottomBar::UpdatePlayerInfo->GetLevelProgress",
                    RELOCATION_ID(52423, 53320),
                    0x160,
                    callee,
                    CallSite::MovRcxRaxSkillsEndingAt(s8) && CallSite::RcxLoadEndingAt(s8 + 12) == playerPtr)) {
                ++installed;
            }
        }

        // 4. AdvanceLevel callers (3 sites).
        {
            const auto callee = RELOCATION_ID(40560, 41567);

            const std::uintptr_t s0 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(51037, 51917), 0xCE }.address();
            if (InstallCall5<AdvanceLevelHook<0>>(
                    "ConfirmLevelUpAttributeCallback->AdvanceLevel",
                    RELOCATION_ID(51037, 51917),
                    0xCE,
                    callee,
                    CallSite::MovRcxRaxSkillsEndingAt(s0) && CallSite::BytesMatch(s0 - 9, { 0x33, 0xD2 }))) {
                ++installed;
            }

            const std::uintptr_t s1 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(21887, 22369), 0x40 }.address();
            if (InstallCall5<AdvanceLevelHook<1>>(
                    "UpdateLevel->AdvanceLevel",
                    RELOCATION_ID(21887, 22369),
                    0x40,
                    callee,
                    CallSite::BytesMatch(s1 - 5, { 0x33, 0xD2, 0x48, 0x8B, 0xCB }) && CallSite::BytesMatch(s1 + 5, { 0x48, 0x8B, 0xCB }))) {
                ++installed;
            }

            const std::uintptr_t s2 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(40556, 41563), 0x3E }.address();
            if (InstallCall5<AdvanceLevelHook<2>>(
                    "PlayerSkills::SetLevel->AdvanceLevel",
                    RELOCATION_ID(40556, 41563),
                    0x3E,
                    callee,
                    CallSite::BytesMatch(s2 - 5, { 0xB2, 0x01, 0x48, 0x8B, 0xCF }) && CallSite::BytesMatch(s2 + 5, { 0x48, 0x8B, 0x5C, 0x24, 0x30 }))) {
                ++installed;
            }
        }

        // 5. InitSkills callers (2 E8 sites + VTABLE_PlayerCharacter[0] slot 0x118).
        {
            const auto callee = RELOCATION_ID(40565, 41572);

            const std::ptrdiff_t o0 = !isAE ? 0x289 : 0x303;
            const std::uintptr_t s0 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(35593, 36601), o0 }.address();
            if (InstallCall5<InitSkillsHook<0>>(
                    "Main::ResetGame->InitSkills",
                    RELOCATION_ID(35593, 36601),
                    o0,
                    callee,
                    CallSite::MovRcxRaxSkillsEndingAt(s0))) {
                ++installed;
            }

            const std::uintptr_t s1 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(35620, 36630), 0xE5 }.address();
            if (InstallCall5<InitSkillsHook<1>>(
                    "PlayerStartupInit->InitSkills",
                    RELOCATION_ID(35620, 36630),
                    0xE5,
                    callee,
                    CallSite::MovRcxRaxSkillsEndingAt(s1) && CallSite::RcxLoadEndingAt(s1 + 12) == playerPtr)) {
                ++installed;
            }

            // VTABLE_PlayerCharacter[0] slot 0x118 (Func280) tail-jumps to InitSkills on all flat runtimes (Ghidra 1.6.1170 @ 0x140736e80).
            REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_PlayerCharacter[0] };
            PlayerInitValuesVFunc::orig = vtbl.write_vfunc(0x118, &PlayerInitValuesVFunc::Thunk);
            logger::info(
                "Installed PlayerCharacter::Func280 vfunc 0x118 at 0x{:X} -> orig 0x{:X}.",
                vtbl.address() + 0x118 * sizeof(void*),
                PlayerInitValuesVFunc::orig.address());
            ++installed;
        }

        // 6. CanLevelUp callers (5 sites).
        {
            const auto callee = RELOCATION_ID(40558, 41565);

            const std::uintptr_t s0 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(51843, 52715), 0x72 }.address();
            if (InstallCall5<CanLevelUpHook<0>>(
                    "TweenMenu->CanLevelUp",
                    RELOCATION_ID(51843, 52715),
                    0x72,
                    callee,
                    CallSite::MovRcxRaxSkillsEndingAt(s0) && CallSite::BytesMatch(s0 + 5, { 0x84, 0xC0, 0x74, 0x0D }))) {
                ++installed;
            }

            const std::uintptr_t s1 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(39346, 40417), 0x37 }.address();
            if (InstallCall5<CanLevelUpHook<1>>(
                    "SleepEnd->CanLevelUp",
                    RELOCATION_ID(39346, 40417),
                    0x37,
                    callee,
                    CallSite::MovRcxRaxSkillsEndingAt(s1) && CallSite::BytesMatch(s1 + 5, { 0x84, 0xC0, 0x74, 0x2F }))) {
                ++installed;
            }

            const std::ptrdiff_t o2 = !isAE ? 0xF23 : 0xFA7;
            const std::uintptr_t s2 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(51638, 52510), o2 }.address();
            if (InstallCall5<CanLevelUpHook<2>>(
                    "StatsMenu::ProcessMessage->CanLevelUp",
                    RELOCATION_ID(51638, 52510),
                    o2,
                    callee,
                    CallSite::MovRcxRaxSkillsEndingAt(s2) && CallSite::BytesMatch(s2 + 5, { 0x84, 0xC0, 0x74, 0x7D }))) {
                ++installed;
            }

            const std::uintptr_t s3 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(21887, 22369), 0x2A }.address();
            if (InstallCall5<CanLevelUpHook<3>>(
                    "UpdateLevel(Init)->CanLevelUp",
                    RELOCATION_ID(21887, 22369),
                    0x2A,
                    callee,
                    CallSite::BytesMatch(s3 - 3, { 0x48, 0x8B, 0xCB }) && CallSite::BytesMatch(s3 + 5, { 0x84, 0xC0, 0x74, 0x1E }))) {
                ++installed;
            }

            const std::uintptr_t s4 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(21887, 22369), 0x48 }.address();
            if (InstallCall5<CanLevelUpHook<4>>(
                    "UpdateLevel(Loop)->CanLevelUp",
                    RELOCATION_ID(21887, 22369),
                    0x48,
                    callee,
                    CallSite::BytesMatch(s4 - 3, { 0x48, 0x8B, 0xCB }) && CallSite::BytesMatch(s4 + 5, { 0x84, 0xC0, 0x75, 0xE2 }))) {
                ++installed;
            }
        }

        // 7. BGSLocation::CheckCleared callers (3 E8 sites; Ghidra 1.5.97 @ 0x140604c72, 1.6.1170 @ 0x1406984b8, 1.7.104 @ 0x1406ab038).
        {
            const auto callee = RELOCATION_ID(17965, 18369);

            const std::ptrdiff_t o0 = !isAE ? 0x1142 : 0x11E8;
            const std::uintptr_t s0 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(36872, 37896), o0 }.address();
            const bool a0 = !isAE ?
                                (CallSite::BytesMatch(s0 - 12, { 0x41, 0xB0, 0x01, 0x33, 0xD2, 0x49, 0x8B, 0x8F, 0x38, 0x01, 0x00, 0x00 }) &&
                                 CallSite::BytesMatch(s0 + 5, { 0x41, 0x8B, 0x87, 0xFC, 0x01, 0x00, 0x00 })) :
                                (CallSite::BytesMatch(s0 - 12, { 0x41, 0xB0, 0x01, 0x33, 0xD2, 0x49, 0x8B, 0x8F, 0x40, 0x01, 0x00, 0x00 }) &&
                                 CallSite::BytesMatch(s0 + 5, { 0x41, 0x8B, 0x87, 0x04, 0x02, 0x00, 0x00 }));
            if (InstallCall5<CheckClearedHook<0>>(
                    "Actor::KillImpl->CheckCleared",
                    RELOCATION_ID(36872, 37896),
                    o0,
                    callee,
                    a0)) {
                ++installed;
            }

            const std::uintptr_t s1 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(24526, 25055), 0x3F }.address();
            const bool a1 = CallSite::BytesMatch(s1 - 8, { 0x8B, 0xD0, 0x45, 0x33, 0xC0, 0x48, 0x8B, 0xCB }) &&
                            CallSite::BytesMatch(s1 + 5, { 0x84, 0xC0 });
            if (InstallCall5<CheckClearedHook<1>>(
                    "StoryManagerCheck1->CheckCleared",
                    RELOCATION_ID(24526, 25055),
                    0x3F,
                    callee,
                    a1)) {
                ++installed;
            }

            const std::ptrdiff_t o2 = !isAE ? 0x71 : 0xAE;
            const std::uintptr_t s2 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(24647, 25118), o2 }.address();
            const bool a2 = !isAE ?
                                (CallSite::BytesMatch(s2 - 8, { 0x8B, 0xD0, 0x45, 0x33, 0xC0, 0x48, 0x8B, 0xCF }) &&
                                 CallSite::BytesMatch(s2 + 5, { 0x84, 0xC0, 0x0F, 0x85 })) :
                                (CallSite::BytesMatch(s2 - 8, { 0x8B, 0xD0, 0x45, 0x33, 0xC0, 0x48, 0x8B, 0xCE }) &&
                                 CallSite::BytesMatch(s2 + 5, { 0x84, 0xC0, 0x74, 0x04 }));
            if (InstallCall5<CheckClearedHook<2>>(
                    "StoryManagerCheck2->CheckCleared",
                    RELOCATION_ID(24647, 25118),
                    o2,
                    callee,
                    a2)) {
                ++installed;
            }
        }

        // 8. BGSLocation::SetCleared callers (2 E8 sites + 1 Papyrus tail-jump; Ghidra 1.6.1170 @ 0x1403609be, 0x140360af1, 0x140a00957).
        {
            const auto callee = RELOCATION_ID(17953, 18357);
            const std::uintptr_t expectedAddr = REL::Relocation<std::uintptr_t>{ callee }.address();

            const std::uintptr_t s0 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(22118, 22601), 0x5E }.address();
            const bool a0 = CallSite::BytesMatch(s0 - 8, { 0x48, 0x8B, 0x4C, 0x24, 0x58, 0x0F, 0x95, 0xC2 }) &&
                            CallSite::BytesMatch(s0 + 5, { 0xB0, 0x01, 0x48, 0x83, 0xC4, 0x68, 0xC3 });
            if (InstallCall5<SetClearedHook<0>>(
                    "SetLocationCleared->SetCleared",
                    RELOCATION_ID(22118, 22601),
                    0x5E,
                    callee,
                    a0)) {
                ++installed;
            }

            const std::uintptr_t s1 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(22120, 22603), 0x91 }.address();
            const bool a1 = CallSite::BytesMatch(s1 - 6, { 0x48, 0x8B, 0xC8, 0x0F, 0x95, 0xC2 }) &&
                            CallSite::BytesMatch(s1 + 5, { 0xB0, 0x01, 0x48, 0x83, 0xC4, 0x68, 0xC3 });
            if (InstallCall5<SetClearedHook<1>>(
                    "SetLocationAliasCleared->SetCleared",
                    RELOCATION_ID(22120, 22603),
                    0x91,
                    callee,
                    a1)) {
                ++installed;
            }

            const std::uintptr_t s2 = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(54580, 55241), 0x7 }.address();
            const std::uintptr_t dest2 = CallSite::BranchDestination(s2);
            const bool a2 = CallSite::BytesMatch(s2 - 7, { 0x41, 0x0F, 0xB6, 0xD1, 0x49, 0x8B, 0xC8 });
            if (CallSite::Hookable(dest2, expectedAddr, a2)) {
                auto& trampoline = SKSE::GetTrampoline();
                // Displaces the 5-byte tail JMP to BGSLocation::SetCleared, patchsite 55241+0x7/5, 1.5.97:54580+0x7/5.
                SetClearedHook<2>::orig = trampoline.write_branch<5>(s2, &SetClearedHook<2>::Thunk);
                logger::info(
                    "Installed papyrus::Location::SetCleared->SetCleared at 0x{:X} -> orig 0x{:X} (expected 0x{:X}).",
                    s2,
                    SetClearedHook<2>::orig.address(),
                    expectedAddr);
                ++installed;
            } else {
                logger::error(
                    "Hook check failed for papyrus::Location::SetCleared at 0x{:X}: dest=0x{:X}, expected=0x{:X}, anchored={}.",
                    s2,
                    dest2,
                    expectedAddr,
                    a2);
            }
        }

        // 9. Actor::DoDamage->ModActorValue (1.5.97 +0x11D, 1.6.1170/1.7.104 +0x151; Ghidra 1.5.97 @ 0x1405d641d, 1.6.1170 @ 0x140666e71, 1.7.104 @ 0x140679911).
        {
            const std::ptrdiff_t off = !isAE ? 0x11D : 0x151;
            const std::uintptr_t site = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(36345, 37335), off }.address();
            const std::uintptr_t nextCallee = REL::Relocation<std::uintptr_t>{ RELOCATION_ID(38079, 39033) }.address();
            const bool anchored = CallSite::BytesMatch(
                                      site - 15,
                                      { 0x0F, 0x28, 0xDE, 0x48, 0x89, 0x7C, 0x24, 0x20, 0x48, 0x8B, 0xCB, 0x44, 0x8D, 0x42, 0x16 }) &&
                                  CallSite::Destination(site + 5) == nextCallee;
            if (InstallCall5<DoDamageModAVHook>(
                    "Actor::DoDamage->ModActorValue",
                    RELOCATION_ID(36345, 37335),
                    off,
                    RELOCATION_ID(37523, 38468),
                    anchored)) {
                ++installed;
            }
        }

        logger::info("Hook installation summary: {}/{} hooks installed.", installed, kExpectedTotal);
    }

    void OnDataLoaded()
    {
        Curve::UpdateVanillaGMSTCache();
        if (auto* gmst = RE::GameSettingCollection::GetSingleton()) {
            g_fXPPerSkillRank = gmst->GetSetting("fXPPerSkillRank");
            if (g_fXPPerSkillRank) {
                g_baseFXPPerSkillRank = g_fXPPerSkillRank->data.f;
                logger::info("Captured base fXPPerSkillRank = {:.4f}.", g_baseFXPPerSkillRank);
            } else {
                logger::warn("fXPPerSkillRank not found in GameSettingCollection.");
            }
        }
        SyncSkillXPGMST();
    }

    void SyncSkillXPGMST()
    {
        if (!g_fXPPerSkillRank) return;
        const auto cfg = Settings::Snapshot();
        g_fXPPerSkillRank->data.f = RestingSkillRankFactor(cfg);
    }
}
