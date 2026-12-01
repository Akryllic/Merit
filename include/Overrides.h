#pragma once

namespace Overrides
{
    struct Rule
    {
        std::optional<float> baseXP;
        float mult{ 1.0f };
    };

    struct Summary
    {
        std::size_t fileCount{ 0 };
        std::size_t pluginRuleCount{ 0 };
        std::size_t formRuleCount{ 0 };
    };

    void Load();

    [[nodiscard]] float PluginMultiplier(const RE::TESForm* a_form);
    [[nodiscard]] std::optional<Rule> LookupActor(const RE::TESForm* a_actorBase);
    [[nodiscard]] std::optional<Rule> LookupRace(const RE::TESRace* a_race);
    [[nodiscard]] std::optional<Rule> LookupFaction(const RE::TESFaction* a_faction);
    [[nodiscard]] std::optional<Rule> LookupQuest(const RE::TESQuest* a_quest);

    [[nodiscard]] Summary GetSummary() noexcept;
}
