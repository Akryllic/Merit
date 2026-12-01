#include "PCH.h"
#include "Settings.h"
#include "SettingsInternal.h"

#include <cctype>

namespace Settings
{
    namespace
    {
        // Recursive because FLICK holds Lock() while CommitConfigChange calls Save() off the game thread.
        std::recursive_mutex g_mutex;
        Config g_config{};
    }

    namespace Detail
    {
        std::string Trim(std::string_view a_sv)
        {
            std::size_t b = 0;
            while (b < a_sv.size() && std::isspace(static_cast<unsigned char>(a_sv[b]))) ++b;
            std::size_t e = a_sv.size();
            while (e > b && std::isspace(static_cast<unsigned char>(a_sv[e - 1]))) --e;
            return std::string(a_sv.substr(b, e - b));
        }

        std::string UnquoteKey(std::string_view a_sv)
        {
            const std::string t = Trim(a_sv);
            if (t.size() >= 2 && ((t.front() == '"' && t.back() == '"') || (t.front() == '\'' && t.back() == '\''))) {
                return t.substr(1, t.size() - 2);
            }
            return t;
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

        std::string FormatFloat(float a_val)
        {
            std::string s = std::format("{:.4f}", a_val);
            while (s.size() > 2 && s.back() == '0' && s[s.size() - 2] != '.') {
                s.pop_back();
            }
            return s;
        }
    }

    std::unique_lock<std::recursive_mutex> Lock()
    {
        return std::unique_lock<std::recursive_mutex>(g_mutex);
    }

    Config& Mutable()
    {
        return g_config;
    }

    Config Snapshot()
    {
        const auto guard = Lock();
        return g_config;
    }

    std::filesystem::path ConfigRoot()
    {
        return std::filesystem::path("Data") / "SKSE" / "Plugins" / "Merit";
    }

    std::filesystem::path MainConfigPath()
    {
        return ConfigRoot() / "Merit.toml";
    }

    std::filesystem::path PresetsDir()
    {
        return ConfigRoot() / "Presets";
    }

    std::filesystem::path OverridesDir()
    {
        return ConfigRoot() / "Overrides";
    }

    const char* CurveModeToString(CurveMode a_mode) noexcept
    {
        switch (a_mode) {
        case CurveMode::kVanilla:
            return "Vanilla";
        case CurveMode::kBreakpoints:
            return "Breakpoints";
        case CurveMode::kFormula:
        default:
            return "Formula";
        }
    }

    CurveMode ParseCurveMode(std::string_view a_str) noexcept
    {
        if (Detail::EqualsIgnoreCase(a_str, "Vanilla")) return CurveMode::kVanilla;
        if (Detail::EqualsIgnoreCase(a_str, "Breakpoints")) return CurveMode::kBreakpoints;
        return CurveMode::kFormula;
    }

    const char* HudFeedbackToString(HudFeedbackMode a_mode) noexcept
    {
        switch (a_mode) {
        case HudFeedbackMode::kTopLeftNotification:
            return "TopLeftNotification";
        case HudFeedbackMode::kSilent:
            return "Silent";
        case HudFeedbackMode::kAnimatedMeter:
        default:
            return "AnimatedMeter";
        }
    }

    HudFeedbackMode ParseHudFeedback(std::string_view a_str) noexcept
    {
        if (Detail::EqualsIgnoreCase(a_str, "TopLeftNotification") || Detail::EqualsIgnoreCase(a_str, "Notification")) {
            return HudFeedbackMode::kTopLeftNotification;
        }
        if (Detail::EqualsIgnoreCase(a_str, "Silent") || Detail::EqualsIgnoreCase(a_str, "Off")) {
            return HudFeedbackMode::kSilent;
        }
        return HudFeedbackMode::kAnimatedMeter;
    }

    bool Load()
    {
        const auto guard = Lock();
        Config fresh{};
        const auto path = MainConfigPath();
        if (!std::filesystem::exists(path)) {
            g_config = std::move(fresh);
            logger::warn("{} not found; using built-in defaults.", path.string());
            return false;
        }

        std::string err;
        if (!Detail::LoadConfigFromToml(path, fresh, err)) {
            logger::error("Failed to parse {}: {}", path.string(), err);
            return false;
        }

        g_config = std::move(fresh);
        logger::info(
            "Loaded {}: preset={}, curve={}, skillXPWeight={:.2f}, globalMult={:.2f}, maxLevel={}, quests={}, discovery={}, clearing={}, books={}, kills={}.",
            path.string(),
            g_config.activePreset,
            CurveModeToString(g_config.curveMode),
            g_config.skillXPWeight,
            g_config.globalXPMult,
            g_config.maxPlayerLevel,
            g_config.quests.enabled,
            g_config.exploration.discoveryEnabled,
            g_config.exploration.clearingEnabled,
            g_config.books.enabled,
            g_config.kills.enabled);
        return true;
    }

    bool Save()
    {
        const auto guard = Lock();
        Detail::SanitizeConfig(g_config);
        const auto path = MainConfigPath();

        if (!std::filesystem::exists(path)) {
            return Detail::WriteAtomically(path, Detail::RenderFullDocument(g_config, false, "Merit configuration"));
        }

        std::string existing;
        {
            std::ifstream ifs(path, std::ios::binary);
            if (!ifs) {
                logger::error("Failed to open {} for reading before save.", path.string());
                return false;
            }
            std::ostringstream ss;
            ss << ifs.rdbuf();
            existing = ss.str();
        }

        if (existing.empty()) {
            return Detail::WriteAtomically(path, Detail::RenderFullDocument(g_config, false, "Merit configuration"));
        }

        const bool ok = Detail::WriteAtomically(path, Detail::PatchDocument(existing, g_config));
        if (ok) {
            logger::info("Saved {}.", path.string());
        }
        return ok;
    }

    std::vector<std::string> ListPresets()
    {
        std::vector<std::string> names;
        std::error_code ec;
        const auto dir = PresetsDir();
        if (!std::filesystem::is_directory(dir, ec)) return names;

        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (!entry.is_regular_file()) continue;
            const auto& p = entry.path();
            if (Detail::EqualsIgnoreCase(p.extension().string(), ".toml")) {
                names.push_back(p.stem().string());
            }
        }
        std::sort(names.begin(), names.end());
        return names;
    }

    bool ApplyPreset(std::string_view a_presetName)
    {
        const auto guard = Lock();
        const auto path = PresetsDir() / std::format("{}.toml", a_presetName);
        if (!std::filesystem::exists(path)) {
            logger::error("Preset file {} does not exist.", path.string());
            return false;
        }

        Config updated{};
        std::string err;
        if (!Detail::LoadConfigFromToml(path, updated, err)) {
            logger::error("Failed to parse preset {}: {}", path.string(), err);
            return false;
        }

        updated.activePreset = std::string(a_presetName);
        g_config = std::move(updated);
        logger::info("Applied preset {}.", a_presetName);
        return Save();
    }

    bool ExportPreset(std::string_view a_presetName, std::string* a_outFileName)
    {
        const auto guard = Lock();
        std::string clean;
        for (const char c : a_presetName) {
            if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-') {
                clean.push_back(c);
            } else if (c == ' ') {
                clean.push_back('_');
            }
        }
        if (clean.empty()) clean = "CustomPreset";

        Detail::SanitizeConfig(g_config);
        g_config.activePreset = clean;
        const auto path = PresetsDir() / std::format("{}.toml", clean);
        const bool ok = Detail::WriteAtomically(path, Detail::RenderFullDocument(g_config, true, std::format("Merit preset: {}", clean)));
        if (ok) {
            logger::info("Exported preset {}.", path.string());
            (void)Save();
            if (a_outFileName) *a_outFileName = clean;
        }
        return ok;
    }
}
