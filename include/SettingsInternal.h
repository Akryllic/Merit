#pragma once

#include "Settings.h"

namespace Settings::Detail
{
    [[nodiscard]] std::string Trim(std::string_view a_sv);
    [[nodiscard]] std::string UnquoteKey(std::string_view a_sv);
    [[nodiscard]] bool EqualsIgnoreCase(std::string_view a_lhs, std::string_view a_rhs) noexcept;
    [[nodiscard]] std::string FormatFloat(float a_val);

    void SanitizeConfig(Config& a_cfg);
    bool LoadConfigFromToml(const std::filesystem::path& a_path, Config& a_outCfg, std::string& a_outError);

    [[nodiscard]] std::string RenderFullDocument(const Config& a_cfg, bool a_isPreset, std::string_view a_headerTitle);
    [[nodiscard]] std::string PatchDocument(const std::string& a_existing, const Config& a_cfg);
    bool WriteAtomically(const std::filesystem::path& a_target, const std::string& a_content);
}
