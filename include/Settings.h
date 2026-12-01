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
    };

    [[nodiscard]] std::unique_lock<std::recursive_mutex> Lock();
    [[nodiscard]] Config& Mutable();
    [[nodiscard]] Config Snapshot();

    [[nodiscard]] std::filesystem::path ConfigRoot();
    [[nodiscard]] std::filesystem::path MainConfigPath();
    [[nodiscard]] std::filesystem::path PresetsDir();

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
