#include "PCH.h"
#include "Sources.h"
#include "SourcesInternal.h"

#include "Settings.h"

#include <cctype>

namespace Sources
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        enum class SessionKind : int
        {
            kNone = 0,
            kNewGame = 1,
            kLoadedGame = 2
        };

        Detail::CachedForms g_forms{};

        std::atomic<int> g_sessionKind{ static_cast<int>(SessionKind::kNone) };
        std::atomic<double> g_unpausedSeconds{ 0.0 };
        std::atomic<double> g_graceTargetSeconds{ 0.0 };
        std::atomic<bool> g_graceDone{ true };
        Clock::time_point g_lastMainTick{};
        bool g_hasLastMainTick{ false };

        template <class T>
        [[nodiscard]] T* LookupSkyrimForm(RE::FormID a_localID, std::string_view a_modName = "Skyrim.esm"sv)
        {
            auto* dh = RE::TESDataHandler::GetSingleton();
            return dh ? dh->LookupForm<T>(a_localID, a_modName) : nullptr;
        }

        void ResolveCachedForms()
        {
            g_forms.locClearable = LookupSkyrimForm<RE::BGSKeyword>(0x000F5E80);
            g_forms.locDraugrCrypt = LookupSkyrimForm<RE::BGSKeyword>(0x000130E2);
            g_forms.locDwemer = LookupSkyrimForm<RE::BGSKeyword>(0x000130E3);
            g_forms.locDragonLair = LookupSkyrimForm<RE::BGSKeyword>(0x000130E0);
            g_forms.locMilitaryFort = LookupSkyrimForm<RE::BGSKeyword>(0x000130E7);
            g_forms.locBanditCamp = LookupSkyrimForm<RE::BGSKeyword>(0x000130DF);
            g_forms.locGiantCamp = LookupSkyrimForm<RE::BGSKeyword>(0x000130E5);
            g_forms.locOrcStronghold = LookupSkyrimForm<RE::BGSKeyword>(0x000130E9);

            g_forms.vendorSpellTome = LookupSkyrimForm<RE::BGSKeyword>(0x000937A5);
            g_forms.vendorRecipe = LookupSkyrimForm<RE::BGSKeyword>(0x000F5CB0);
            g_forms.vendorScroll = LookupSkyrimForm<RE::BGSKeyword>(0x000A0E57);

            g_forms.actorNPC = LookupSkyrimForm<RE::BGSKeyword>(0x00013794);
            g_forms.actorCreature = LookupSkyrimForm<RE::BGSKeyword>(0x00013795);
            g_forms.actorUndead = LookupSkyrimForm<RE::BGSKeyword>(0x00013796);
            g_forms.actorDaedra = LookupSkyrimForm<RE::BGSKeyword>(0x00013797);
            g_forms.actorAnimal = LookupSkyrimForm<RE::BGSKeyword>(0x00013798);
            g_forms.actorDwarven = LookupSkyrimForm<RE::BGSKeyword>(0x0001397A);
            g_forms.actorDragon = LookupSkyrimForm<RE::BGSKeyword>(0x00035D59);
            g_forms.actorVampire = LookupSkyrimForm<RE::BGSKeyword>(0x000A82BB);
            g_forms.actorGhost = LookupSkyrimForm<RE::BGSKeyword>(0x000D205E);
            g_forms.actorGiant = LookupSkyrimForm<RE::BGSKeyword>(0x0010E984);

            g_forms.bossRefType = LookupSkyrimForm<RE::BGSLocationRefType>(0x000130F7);

            g_forms.dragonPriestRace = LookupSkyrimForm<RE::TESRace>(0x000131EF);
            g_forms.acolyteDragonPriestRace = LookupSkyrimForm<RE::TESRace>(0x0003911A, "Dragonborn.esm"sv);
            g_forms.giantRace = LookupSkyrimForm<RE::TESRace>(0x000131F9);
            g_forms.whiterunGiantRace = LookupSkyrimForm<RE::TESRace>(0x000CAE13);
            g_forms.frostGiantRace = LookupSkyrimForm<RE::TESRace>(0x0001CAD8, "Dragonborn.esm"sv);
            g_forms.lurkerRace = LookupSkyrimForm<RE::TESRace>(0x00014495, "Dragonborn.esm"sv);
            g_forms.spectralDragonRace = LookupSkyrimForm<RE::TESRace>(0x0001F98F, "Dragonborn.esm"sv);
        }

        [[nodiscard]] double GraceWindowForKind(SessionKind a_kind, const Settings::Config& a_cfg) noexcept
        {
            if (a_kind == SessionKind::kNewGame) {
                return std::max(0.0, static_cast<double>(a_cfg.quests.newGameGraceSeconds));
            }
            if (a_kind == SessionKind::kLoadedGame) {
                return std::max(0.0, static_cast<double>(a_cfg.quests.postLoadGraceSeconds));
            }
            return 0.0;
        }

        void StartGraceSession(SessionKind a_kind)
        {
            const double target = GraceWindowForKind(a_kind, Settings::Snapshot());
            g_unpausedSeconds.store(0.0, std::memory_order_relaxed);
            g_graceTargetSeconds.store(target, std::memory_order_relaxed);
            g_hasLastMainTick = false;
            g_graceDone.store(target <= 0.0, std::memory_order_release);
            g_sessionKind.store(static_cast<int>(a_kind), std::memory_order_release);
        }
    }

    namespace Detail
    {
        const CachedForms& Forms() noexcept
        {
            return g_forms;
        }

        bool InGraceForConfig(const Settings::Config& a_cfg) noexcept
        {
            const auto kind = static_cast<SessionKind>(g_sessionKind.load(std::memory_order_acquire));
            if (kind == SessionKind::kNone) return true;
            if (g_graceDone.load(std::memory_order_acquire)) return false;

            const double window = GraceWindowForKind(kind, a_cfg);
            return g_unpausedSeconds.load(std::memory_order_relaxed) < window;
        }

        bool ContainsIgnoreCase(std::string_view a_haystack, std::string_view a_needle) noexcept
        {
            if (a_needle.empty() || a_haystack.size() < a_needle.size()) return false;
            for (std::size_t i = 0; i + a_needle.size() <= a_haystack.size(); ++i) {
                bool match = true;
                for (std::size_t j = 0; j < a_needle.size(); ++j) {
                    if (std::tolower(static_cast<unsigned char>(a_haystack[i + j])) !=
                        std::tolower(static_cast<unsigned char>(a_needle[j]))) {
                        match = false;
                        break;
                    }
                }
                if (match) return true;
            }
            return false;
        }

        bool EqualsIgnoreCase(std::string_view a_lhs, std::string_view a_rhs) noexcept
        {
            if (a_lhs.size() != a_rhs.size()) return false;
            for (std::size_t i = 0; i < a_lhs.size(); ++i) {
                if (std::tolower(static_cast<unsigned char>(a_lhs[i])) !=
                    std::tolower(static_cast<unsigned char>(a_rhs[i]))) {
                    return false;
                }
            }
            return true;
        }
    }

    void InstallSinks()
    {
        static bool s_installed = false;
        if (s_installed) return;
        s_installed = true;

        ResolveCachedForms();

        Detail::InstallQuestSinks();
        Detail::InstallExplorationSinks();
        Detail::InstallBookSinks();
        Detail::InstallKillSinks();

        logger::info("Installed Merit Phase 2 event sinks (Quests, Objectives, Discovery, Clearing, Books, Combat).");
    }

    void OnNewGame()
    {
        Detail::ClearCombatState();
        StartGraceSession(SessionKind::kNewGame);
    }

    void OnPreLoadGame()
    {
        Detail::ClearCombatState();
        g_sessionKind.store(static_cast<int>(SessionKind::kNone), std::memory_order_release);
        g_unpausedSeconds.store(0.0, std::memory_order_relaxed);
        g_graceTargetSeconds.store(0.0, std::memory_order_relaxed);
        g_graceDone.store(true, std::memory_order_release);
        g_hasLastMainTick = false;
    }

    void OnPostLoadGame()
    {
        StartGraceSession(SessionKind::kLoadedGame);
    }

    void ResetSessionState()
    {
        Detail::ClearCombatState();
        g_sessionKind.store(static_cast<int>(SessionKind::kNone), std::memory_order_release);
        g_unpausedSeconds.store(0.0, std::memory_order_relaxed);
        g_graceTargetSeconds.store(0.0, std::memory_order_relaxed);
        g_graceDone.store(true, std::memory_order_release);
        g_hasLastMainTick = false;
    }

    void SyncGraceTarget()
    {
        if (g_graceDone.load(std::memory_order_relaxed)) {
            return;
        }
        const auto kind = static_cast<SessionKind>(g_sessionKind.load(std::memory_order_acquire));
        if (kind == SessionKind::kNone) {
            g_graceDone.store(true, std::memory_order_release);
            g_hasLastMainTick = false;
            return;
        }

        const double target = GraceWindowForKind(kind, Settings::Snapshot());
        g_graceTargetSeconds.store(target, std::memory_order_relaxed);
        if (g_unpausedSeconds.load(std::memory_order_relaxed) >= target) {
            g_graceDone.store(true, std::memory_order_release);
            g_hasLastMainTick = false;
        }
    }

    void TickGraceClock()
    {
        // Latch done once the startup window elapses so idle frames skip clock and menu checks.
        if (g_graceDone.load(std::memory_order_relaxed)) {
            return;
        }

        const auto now = Clock::now();
        if (!g_hasLastMainTick) {
            g_lastMainTick = now;
            g_hasLastMainTick = true;
            return;
        }

        const double dt = std::clamp(std::chrono::duration<double>(now - g_lastMainTick).count(), 0.0, 0.25);
        g_lastMainTick = now;

        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* ui = RE::UI::GetSingleton();
        if (!player || !ui) return;

        if (ui->GameIsPaused() ||
            ui->IsMenuOpen(RE::MainMenu::MENU_NAME) ||
            ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME) ||
            ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
            return;
        }

        const double next = g_unpausedSeconds.load(std::memory_order_relaxed) + dt;
        g_unpausedSeconds.store(next, std::memory_order_relaxed);
        if (next >= g_graceTargetSeconds.load(std::memory_order_relaxed)) {
            g_graceDone.store(true, std::memory_order_release);
            g_hasLastMainTick = false;
            logger::info("Startup grace window elapsed ({:.1f}s); idle tick latched.", next);
        }
    }

    bool InStartupGraceWindow()
    {
        return Detail::InGraceForConfig(Settings::Snapshot());
    }

    double SessionUnpausedSeconds() noexcept
    {
        return g_unpausedSeconds.load(std::memory_order_relaxed);
    }
}
