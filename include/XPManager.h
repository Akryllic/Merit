#pragma once

namespace XPManager
{
    inline constexpr std::size_t kMaxRecentEvents = 50;

    struct XPEventRecord
    {
        double ageSeconds{ 0.0 };
        float rawPoints{ 0.0f };
        float finalPoints{ 0.0f };
        std::string sourceTag;
        std::string label;
        std::string breakdown;
    };

    struct PlayerStatusSnapshot
    {
        std::uint16_t level{ 1 };
        float xp{ 0.0f };
        float threshold{ 100.0f };
        bool atCap{ false };
        bool valid{ false };
    };

    void EnqueueGrant(
        float a_rawPoints,
        std::string a_sourceTag,
        std::string a_label,
        bool a_applyGlobalMult = true,
        bool a_showHud = true,
        std::string a_breakdown = {});

    float GrantImmediate(
        float a_rawPoints,
        std::string_view a_sourceTag,
        std::string_view a_label,
        bool a_applyGlobalMult = true,
        bool a_showHud = true,
        std::string_view a_breakdown = {});

    void RecordSkillXP(RE::ActorValue a_skill, float a_xpDelta);
    void Update();
    void ResetTransientState();
    void RefreshSnapshot();
    void SetMenuOpen(bool a_open) noexcept;

    [[nodiscard]] std::vector<XPEventRecord> RecentEventsSnapshot();
    [[nodiscard]] PlayerStatusSnapshot StatusSnapshot() noexcept;
}
