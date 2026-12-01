#pragma once

namespace Settings
{
    inline constexpr std::size_t kSkillCount = 18;

    enum class CurveMode : int
    {
        kVanilla = 0,
        kFormula = 1,
        kBreakpoints = 2
    };

    enum class HudFeedbackMode : int
    {
        kAnimatedMeter = 0,
        kTopLeftNotification = 1,
        kSilent = 2
    };

    struct Breakpoint
    {
        int level{ 1 };
        float base{ 75.0f };
        float slope{ 25.0f };
    };

    struct CustomQuestTypeRule
    {
        int typeID{ 12 };
        float xp{ 75.0f };
    };

    struct QuestSettings
    {
        bool enabled{ true };
        bool objectivesEnabled{ true };
        bool requireDisplayedObjective{ true };
        bool honorNoStatsTrackingFlag{ true };
        bool filterUnnamedOrEmpty{ true };
        float newGameGraceSeconds{ 10.0f };
        float postLoadGraceSeconds{ 3.0f };
        float radiantQuestMult{ 0.50f };

        float mainQuestXP{ 150.0f };
        float magesGuildXP{ 100.0f };
        float thievesGuildXP{ 100.0f };
        float darkBrotherhoodXP{ 100.0f };
        float companionsXP{ 100.0f };
        float civilWarXP{ 110.0f };
        float dawnguardXP{ 120.0f };
        float dragonbornXP{ 120.0f };
        float daedricQuestXP{ 125.0f };
        float sideQuestXP{ 90.0f };
        float miscQuestXP{ 35.0f };
        float noneTypeQuestXP{ 0.0f };

        float objectiveXP{ 20.0f };
        float miscObjectiveXP{ 25.0f };

        std::vector<CustomQuestTypeRule> customTypes;
    };

    struct DiscoverySettings
    {
        float cityXP{ 40.0f };
        float townXP{ 30.0f };
        float settlementXP{ 22.0f };
        float caveXP{ 20.0f };
        float campXP{ 15.0f };
        float fortXP{ 25.0f };
        float nordicRuinXP{ 25.0f };
        float dwemerRuinXP{ 30.0f };
        float dragonLairXP{ 35.0f };
        float doomstoneXP{ 30.0f };
        float shrineXP{ 30.0f };
        float orcStrongholdXP{ 25.0f };
        float giantCampXP{ 22.0f };
        float groveXP{ 18.0f };
        float landmarkXP{ 18.0f };
        float defaultXP{ 15.0f };
    };

    struct ClearingSettings
    {
        float caveXP{ 75.0f };
        float campXP{ 55.0f };
        float fortXP{ 85.0f };
        float nordicRuinXP{ 95.0f };
        float dwemerRuinXP{ 120.0f };
        float dragonLairXP{ 110.0f };
        float shrineXP{ 90.0f };
        float orcStrongholdXP{ 80.0f };
        float giantCampXP{ 80.0f };
        float defaultXP{ 75.0f };
    };

    struct ExplorationSettings
    {
        bool discoveryEnabled{ true };
        bool clearingEnabled{ true };
        float repeatClearMult{ 0.30f };
        DiscoverySettings discovery{};
        ClearingSettings clearing{};
    };

    struct BookSettings
    {
        bool enabled{ true };
        int minValue{ 25 };
        float baseXP{ 6.0f };
        float valueSqrtMult{ 0.80f };
        float maxXP{ 35.0f };
        bool excludeNotesAndRecipes{ true };
        bool excludeSkillBooks{ true };
        bool excludeSpellTomes{ true };
    };

    struct KillBaseXPSettings
    {
        float dragon{ 200.0f };
        float dragonPriest{ 160.0f };
        float giant{ 90.0f };
        float daedra{ 45.0f };
        float dwarvenAutomaton{ 40.0f };
        float vampire{ 35.0f };
        float humanoid{ 22.0f };
        float undead{ 20.0f };
        float beast{ 18.0f };
        float critter{ 2.0f };
    };

    struct KillSettings
    {
        bool enabled{ true };
        bool hostileOnly{ true };
        float damageThreshold{ 0.20f };
        bool countMinionDamage{ true };
        bool countFollowerDamage{ false };
        bool killSummonedOrReanimatedXP{ false };
        float environmentalTagWindow{ 10.0f };
        float levelFactor{ 0.75f };
        float minLevelMult{ 0.25f };
        float maxLevelMult{ 2.00f };
        float bossMult{ 1.75f };
        float uniqueMult{ 1.35f };
        bool partySplitEnabled{ true };
        float partyEngageRadius{ 3000.0f };
        float perFollowerPenalty{ 0.20f };
        float minPartyMult{ 0.40f };
        KillBaseXPSettings baseXP{};
    };

    struct SkillDef
    {
        RE::ActorValue av;
        const char* key;
        const char* label;
    };

    inline constexpr std::array<SkillDef, kSkillCount> kSkills{ {
        { RE::ActorValue::kOneHanded, "OneHanded", "One-Handed" },
        { RE::ActorValue::kTwoHanded, "TwoHanded", "Two-Handed" },
        { RE::ActorValue::kArchery, "Archery", "Archery" },
        { RE::ActorValue::kBlock, "Block", "Block" },
        { RE::ActorValue::kSmithing, "Smithing", "Smithing" },
        { RE::ActorValue::kHeavyArmor, "HeavyArmor", "Heavy Armor" },
        { RE::ActorValue::kLightArmor, "LightArmor", "Light Armor" },
        { RE::ActorValue::kPickpocket, "Pickpocket", "Pickpocket" },
        { RE::ActorValue::kLockpicking, "Lockpicking", "Lockpicking" },
        { RE::ActorValue::kSneak, "Sneak", "Sneak" },
        { RE::ActorValue::kAlchemy, "Alchemy", "Alchemy" },
        { RE::ActorValue::kSpeech, "Speech", "Speech" },
        { RE::ActorValue::kAlteration, "Alteration", "Alteration" },
        { RE::ActorValue::kConjuration, "Conjuration", "Conjuration" },
        { RE::ActorValue::kDestruction, "Destruction", "Destruction" },
        { RE::ActorValue::kIllusion, "Illusion", "Illusion" },
        { RE::ActorValue::kRestoration, "Restoration", "Restoration" },
        { RE::ActorValue::kEnchanting, "Enchanting", "Enchanting" },
    } };

    // Only vanilla's 18 advanceable skill IDs index PlayerSkills::Data::skills; custom skills stay out (CommonLibSSE-NG/include/RE/P/PlayerCharacter.h:540-561).
    [[nodiscard]] constexpr std::optional<std::size_t> SkillIndex(RE::ActorValue a_skill) noexcept
    {
        const auto raw = static_cast<std::int32_t>(a_skill);
        if (raw < static_cast<std::int32_t>(RE::ActorValue::kOneHanded) ||
            raw > static_cast<std::int32_t>(RE::ActorValue::kEnchanting)) {
            return std::nullopt;
        }
        return static_cast<std::size_t>(raw - static_cast<std::int32_t>(RE::ActorValue::kOneHanded));
    }

    struct Config
    {
        std::string activePreset{ "ClassicRPG" };
        float globalXPMult{ 1.0f };
        float coalesceWindow{ 1.0f };
        HudFeedbackMode hudFeedback{ HudFeedbackMode::kAnimatedMeter };

        float skillXPWeight{ 0.0f };
        std::array<float, kSkillCount> perSkillWeights{ {
            1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
            1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
            1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
        } };

        CurveMode curveMode{ CurveMode::kFormula };
        float formulaBase{ 75.0f };
        float formulaLinear{ 25.0f };
        float formulaQuadratic{ 0.0f };
        float formulaExponent{ 2.0f };
        std::vector<Breakpoint> breakpoints{
            { 1, 75.0f, 20.0f },
            { 16, 400.0f, 30.0f },
            { 41, 1150.0f, 45.0f },
        };
        int maxPlayerLevel{ 0 };
        bool preserveProgressOnCurveChange{ true };

        QuestSettings quests{};
        ExplorationSettings exploration{};
        BookSettings books{};
        KillSettings kills{};
    };

    [[nodiscard]] std::unique_lock<std::recursive_mutex> Lock();
    [[nodiscard]] Config& Mutable();
    [[nodiscard]] Config Snapshot();

    [[nodiscard]] std::filesystem::path ConfigRoot();
    [[nodiscard]] std::filesystem::path MainConfigPath();
    [[nodiscard]] std::filesystem::path PresetsDir();
    [[nodiscard]] std::filesystem::path OverridesDir();

    bool Load();
    bool Save();
    [[nodiscard]] std::vector<std::string> ListPresets();
    bool ApplyPreset(std::string_view a_presetName);
    bool ExportPreset(std::string_view a_presetName, std::string* a_outFileName = nullptr);

    [[nodiscard]] const char* CurveModeToString(CurveMode a_mode) noexcept;
    [[nodiscard]] CurveMode ParseCurveMode(std::string_view a_str) noexcept;
    [[nodiscard]] const char* HudFeedbackToString(HudFeedbackMode a_mode) noexcept;
    [[nodiscard]] HudFeedbackMode ParseHudFeedback(std::string_view a_str) noexcept;
}
