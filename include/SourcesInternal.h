#pragma once

#include "Settings.h"

namespace Sources::Detail
{
    struct CachedForms
    {
        RE::BGSKeyword* locClearable{ nullptr };
        RE::BGSKeyword* locDraugrCrypt{ nullptr };
        RE::BGSKeyword* locDwemer{ nullptr };
        RE::BGSKeyword* locDragonLair{ nullptr };
        RE::BGSKeyword* locMilitaryFort{ nullptr };
        RE::BGSKeyword* locBanditCamp{ nullptr };
        RE::BGSKeyword* locGiantCamp{ nullptr };
        RE::BGSKeyword* locOrcStronghold{ nullptr };

        RE::BGSKeyword* vendorSpellTome{ nullptr };
        RE::BGSKeyword* vendorRecipe{ nullptr };
        RE::BGSKeyword* vendorScroll{ nullptr };

        RE::BGSKeyword* actorNPC{ nullptr };
        RE::BGSKeyword* actorCreature{ nullptr };
        RE::BGSKeyword* actorUndead{ nullptr };
        RE::BGSKeyword* actorDaedra{ nullptr };
        RE::BGSKeyword* actorAnimal{ nullptr };
        RE::BGSKeyword* actorDwarven{ nullptr };
        RE::BGSKeyword* actorDragon{ nullptr };
        RE::BGSKeyword* actorVampire{ nullptr };
        RE::BGSKeyword* actorGhost{ nullptr };
        RE::BGSKeyword* actorGiant{ nullptr };

        RE::BGSLocationRefType* bossRefType{ nullptr };

        RE::TESRace* dragonPriestRace{ nullptr };
        RE::TESRace* acolyteDragonPriestRace{ nullptr };
        RE::TESRace* giantRace{ nullptr };
        RE::TESRace* whiterunGiantRace{ nullptr };
        RE::TESRace* frostGiantRace{ nullptr };
        RE::TESRace* lurkerRace{ nullptr };
        RE::TESRace* spectralDragonRace{ nullptr };
    };

    [[nodiscard]] const CachedForms& Forms() noexcept;
    [[nodiscard]] bool InGraceForConfig(const Settings::Config& a_cfg) noexcept;
    [[nodiscard]] bool ContainsIgnoreCase(std::string_view a_haystack, std::string_view a_needle) noexcept;
    [[nodiscard]] bool EqualsIgnoreCase(std::string_view a_lhs, std::string_view a_rhs) noexcept;

    void InstallQuestSinks();
    void InstallExplorationSinks();
    void InstallBookSinks();
    void InstallKillSinks();
    void ClearCombatState();
}
