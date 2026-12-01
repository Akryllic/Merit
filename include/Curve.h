#pragma once

#include "Settings.h"

namespace Curve
{
    void UpdateVanillaGMSTCache() noexcept;
    [[nodiscard]] float GetVanillaThreshold(std::uint16_t a_level) noexcept;
    [[nodiscard]] float GetThresholdForConfig(std::uint16_t a_level, const Settings::Config& a_cfg) noexcept;
    [[nodiscard]] float GetThreshold(std::uint16_t a_level);
    [[nodiscard]] bool IsAtLevelCap(std::uint16_t a_level);

    void SyncHUDMeterPoints(float a_xp);
    void RefreshPlayerThreshold(bool a_preserveProgress);
}
