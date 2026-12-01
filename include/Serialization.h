#pragma once

namespace Serialization
{
    inline constexpr std::uint32_t kUniqueID = 'MRIT';
    inline constexpr std::uint32_t kObjectivesRecord = 'OBJ1';
    inline constexpr std::uint32_t kObjectivesVersion = 1;

    using RevertHook = void (*)();

    void Register(RevertHook a_onRevert = nullptr);

    [[nodiscard]] bool HasRewardedObjective(RE::FormID a_questFormID, std::uint32_t a_instanceID, std::uint16_t a_objectiveIndex);
    bool MarkObjectiveRewarded(RE::FormID a_questFormID, std::uint32_t a_instanceID, std::uint16_t a_objectiveIndex);
    void Reset();
    [[nodiscard]] std::size_t RewardedObjectiveCount();
}
