#include "PCH.h"
#include "Settings.h"

#include <cctype>
#include <toml++/toml.h>

namespace Settings
{
    namespace
    {
        std::recursive_mutex g_mutex;
        Config g_config{};

        [[nodiscard]] std::string Trim(std::string_view a_sv)
        {
            std::size_t b = 0;
            while (b < a_sv.size() && std::isspace(static_cast<unsigned char>(a_sv[b]))) ++b;
            std::size_t e = a_sv.size();
            while (e > b && std::isspace(static_cast<unsigned char>(a_sv[e - 1]))) --e;
            return std::string(a_sv.substr(b, e - b));
        }

        [[nodiscard]] bool EqualsIgnoreCase(std::string_view a_lhs, std::string_view a_rhs) noexcept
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

        [[nodiscard]] std::string FormatFloat(float a_val)
        {
            std::string s = std::format("{:.4f}", a_val);
            while (s.size() > 2 && s.back() == '0' && s[s.size() - 2] != '.') {
                s.pop_back();
            }
            return s;
        }

        [[nodiscard]] std::string EscapeTomlString(std::string_view a_val)
        {
            std::string out;
            out.reserve(a_val.size() + 2);
            out.push_back('"');
            for (const char c : a_val) {
                if (c == '\\' || c == '"') out.push_back('\\');
                out.push_back(c);
            }
            out.push_back('"');
            return out;
        }

        void SanitizeConfig(Config& a_cfg)
        {
            if (!std::isfinite(a_cfg.globalXPMult)) a_cfg.globalXPMult = 1.0f;
            a_cfg.globalXPMult = std::clamp(a_cfg.globalXPMult, 0.0f, 10.0f);

            if (!std::isfinite(a_cfg.coalesceWindow)) a_cfg.coalesceWindow = 1.0f;
            a_cfg.coalesceWindow = std::clamp(a_cfg.coalesceWindow, 0.0f, 10.0f);

            if (!std::isfinite(a_cfg.skillXPWeight)) a_cfg.skillXPWeight = 0.0f;
            a_cfg.skillXPWeight = std::clamp(a_cfg.skillXPWeight, 0.0f, 1.0f);

            for (auto& w : a_cfg.perSkillWeights) {
                if (!std::isfinite(w)) w = 1.0f;
                w = std::clamp(w, 0.0f, 5.0f);
            }

            if (!std::isfinite(a_cfg.formulaBase)) a_cfg.formulaBase = 75.0f;
            a_cfg.formulaBase = std::clamp(a_cfg.formulaBase, 0.0f, 100000.0f);

            if (!std::isfinite(a_cfg.formulaLinear)) a_cfg.formulaLinear = 25.0f;
            a_cfg.formulaLinear = std::clamp(a_cfg.formulaLinear, 0.0f, 10000.0f);

            if (!std::isfinite(a_cfg.formulaQuadratic)) a_cfg.formulaQuadratic = 0.0f;
            a_cfg.formulaQuadratic = std::clamp(a_cfg.formulaQuadratic, 0.0f, 1000.0f);

            if (!std::isfinite(a_cfg.formulaExponent)) a_cfg.formulaExponent = 2.0f;
            a_cfg.formulaExponent = std::clamp(a_cfg.formulaExponent, 0.5f, 4.0f);

            a_cfg.maxPlayerLevel = std::clamp(a_cfg.maxPlayerLevel, 0, 9999);

            if (a_cfg.breakpoints.empty()) {
                a_cfg.breakpoints.push_back({ 1, 75.0f, 25.0f });
            }
            for (auto& bp : a_cfg.breakpoints) {
                bp.level = std::clamp(bp.level, 1, 9999);
                if (!std::isfinite(bp.base)) bp.base = 75.0f;
                bp.base = std::clamp(bp.base, 1.0f, 1000000.0f);
                if (!std::isfinite(bp.slope)) bp.slope = 25.0f;
                bp.slope = std::clamp(bp.slope, 0.0f, 100000.0f);
            }
            std::sort(a_cfg.breakpoints.begin(), a_cfg.breakpoints.end(), [](const Breakpoint& a, const Breakpoint& b) {
                return a.level < b.level;
            });
        }

        void ApplyTableToConfig(const toml::table& a_tbl, Config& a_cfg)
        {
            if (const auto* gen = a_tbl["General"].as_table()) {
                if (auto v = (*gen)["ActivePreset"].value<std::string>()) a_cfg.activePreset = *v;
                if (auto v = (*gen)["GlobalXPMult"].value<double>()) a_cfg.globalXPMult = static_cast<float>(*v);
                if (auto v = (*gen)["CoalesceWindow"].value<double>()) a_cfg.coalesceWindow = static_cast<float>(*v);
                if (auto v = (*gen)["HudFeedback"].value<std::string>()) a_cfg.hudFeedback = ParseHudFeedback(*v);
            }

            if (const auto* sxp = a_tbl["SkillXP"].as_table()) {
                if (auto v = (*sxp)["SkillXPWeight"].value<double>()) a_cfg.skillXPWeight = static_cast<float>(*v);
                if (const auto* weights = (*sxp)["Weights"].as_table()) {
                    for (std::size_t i = 0; i < kSkillCount; ++i) {
                        if (auto v = (*weights)[kSkills[i].key].value<double>()) {
                            a_cfg.perSkillWeights[i] = static_cast<float>(*v);
                        }
                    }
                }
            }

            if (const auto* curve = a_tbl["Curve"].as_table()) {
                if (auto v = (*curve)["Mode"].value<std::string>()) a_cfg.curveMode = ParseCurveMode(*v);
                if (auto v = (*curve)["Base"].value<double>()) a_cfg.formulaBase = static_cast<float>(*v);
                if (auto v = (*curve)["Linear"].value<double>()) a_cfg.formulaLinear = static_cast<float>(*v);
                if (auto v = (*curve)["Quadratic"].value<double>()) a_cfg.formulaQuadratic = static_cast<float>(*v);
                if (auto v = (*curve)["Exponent"].value<double>()) a_cfg.formulaExponent = static_cast<float>(*v);
                if (auto v = (*curve)["MaxPlayerLevel"].value<std::int64_t>()) a_cfg.maxPlayerLevel = static_cast<int>(*v);
                if (auto v = (*curve)["PreserveProgressOnCurveChange"].value<bool>()) {
                    a_cfg.preserveProgressOnCurveChange = *v;
                }

                if (const auto* bps = (*curve)["Breakpoints"].as_array()) {
                    std::vector<Breakpoint> parsed;
                    for (const auto& elem : *bps) {
                        const auto* bpTbl = elem.as_table();
                        if (!bpTbl) continue;
                        Breakpoint bp{};
                        if (auto lv = (*bpTbl)["Level"].value<std::int64_t>()) bp.level = static_cast<int>(*lv);
                        if (auto bs = (*bpTbl)["Base"].value<double>()) bp.base = static_cast<float>(*bs);
                        if (auto sl = (*bpTbl)["Slope"].value<double>()) bp.slope = static_cast<float>(*sl);
                        parsed.push_back(bp);
                    }
                    if (!parsed.empty()) {
                        a_cfg.breakpoints = std::move(parsed);
                    }
                }
            }

            SanitizeConfig(a_cfg);
        }

        // Splits "Key = Value   # comment" while keeping quotes intact so in-place saves keep trailing comments.
        bool TrySplitKeyLine(std::string_view a_line, std::string& a_indent, std::string& a_key, std::string& a_commentSuffix)
        {
            std::size_t pos = 0;
            while (pos < a_line.size() && (a_line[pos] == ' ' || a_line[pos] == '\t')) ++pos;
            if (pos >= a_line.size() || a_line[pos] == '#' || a_line[pos] == '[') return false;

            const auto eq = a_line.find('=', pos);
            if (eq == std::string_view::npos) return false;

            a_indent = std::string(a_line.substr(0, pos));
            a_key = Trim(a_line.substr(pos, eq - pos));
            if (a_key.empty()) return false;

            bool inQuotes = false;
            bool escaped = false;
            std::size_t hashPos = std::string_view::npos;
            for (std::size_t i = eq + 1; i < a_line.size(); ++i) {
                const char c = a_line[i];
                if (escaped) {
                    escaped = false;
                    continue;
                }
                if (c == '\\' && inQuotes) {
                    escaped = true;
                    continue;
                }
                if (c == '"') {
                    inQuotes = !inQuotes;
                    continue;
                }
                if (c == '#' && !inQuotes) {
                    hashPos = i;
                    break;
                }
            }

            if (hashPos != std::string_view::npos) {
                std::size_t wsStart = hashPos;
                while (wsStart > eq + 1 && (a_line[wsStart - 1] == ' ' || a_line[wsStart - 1] == '\t')) {
                    --wsStart;
                }
                a_commentSuffix = std::string(a_line.substr(wsStart));
                if (!a_commentSuffix.empty() && a_commentSuffix[0] == '#') {
                    a_commentSuffix.insert(a_commentSuffix.begin(), ' ');
                }
            } else {
                a_commentSuffix.clear();
            }
            return true;
        }

        [[nodiscard]] std::optional<std::string> FormatKeyValue(std::string_view a_section, std::string_view a_key, const Config& a_cfg, bool a_includeActivePreset)
        {
            if (a_section == "General") {
                if (a_includeActivePreset && a_key == "ActivePreset") return EscapeTomlString(a_cfg.activePreset);
                if (a_key == "GlobalXPMult") return FormatFloat(a_cfg.globalXPMult);
                if (a_key == "CoalesceWindow") return FormatFloat(a_cfg.coalesceWindow);
                if (a_key == "HudFeedback") return EscapeTomlString(HudFeedbackToString(a_cfg.hudFeedback));
            } else if (a_section == "SkillXP") {
                if (a_key == "SkillXPWeight") return FormatFloat(a_cfg.skillXPWeight);
            } else if (a_section == "SkillXP.Weights") {
                for (std::size_t i = 0; i < kSkillCount; ++i) {
                    if (a_key == kSkills[i].key) {
                        return FormatFloat(a_cfg.perSkillWeights[i]);
                    }
                }
            } else if (a_section == "Curve") {
                if (a_key == "Mode") return EscapeTomlString(CurveModeToString(a_cfg.curveMode));
                if (a_key == "Base") return FormatFloat(a_cfg.formulaBase);
                if (a_key == "Linear") return FormatFloat(a_cfg.formulaLinear);
                if (a_key == "Quadratic") return FormatFloat(a_cfg.formulaQuadratic);
                if (a_key == "Exponent") return FormatFloat(a_cfg.formulaExponent);
                if (a_key == "MaxPlayerLevel") return std::to_string(a_cfg.maxPlayerLevel);
                if (a_key == "PreserveProgressOnCurveChange") return a_cfg.preserveProgressOnCurveChange ? "true" : "false";
            }
            return std::nullopt;
        }

        [[nodiscard]] std::string RenderBreakpoints(const Config& a_cfg)
        {
            std::ostringstream out;
            for (std::size_t i = 0; i < a_cfg.breakpoints.size(); ++i) {
                const auto& bp = a_cfg.breakpoints[i];
                if (i > 0) out << "\n";
                out << "[[Curve.Breakpoints]]\n";
                out << "Level = " << bp.level << "\n";
                out << "Base = " << FormatFloat(bp.base) << "\n";
                out << "Slope = " << FormatFloat(bp.slope) << "\n";
            }
            return out.str();
        }

        [[nodiscard]] std::string RenderFullDocument(const Config& a_cfg, bool a_isPreset, std::string_view a_headerTitle)
        {
            std::ostringstream out;
            out << "# " << a_headerTitle << "\n\n";
            out << "[General]\n";
            if (!a_isPreset) {
                out << "ActivePreset = " << EscapeTomlString(a_cfg.activePreset) << "\n";
            }
            out << "GlobalXPMult = " << FormatFloat(a_cfg.globalXPMult) << "\n";
            out << "CoalesceWindow = " << FormatFloat(a_cfg.coalesceWindow) << "\n";
            out << "HudFeedback = " << EscapeTomlString(HudFeedbackToString(a_cfg.hudFeedback)) << "\n\n";

            out << "[SkillXP]\n";
            out << "SkillXPWeight = " << FormatFloat(a_cfg.skillXPWeight) << "\n\n";

            out << "[SkillXP.Weights]\n";
            for (std::size_t i = 0; i < kSkillCount; ++i) {
                out << kSkills[i].key << " = " << FormatFloat(a_cfg.perSkillWeights[i]) << "\n";
            }
            out << "\n";

            out << "[Curve]\n";
            out << "Mode = " << EscapeTomlString(CurveModeToString(a_cfg.curveMode)) << "\n";
            out << "Base = " << FormatFloat(a_cfg.formulaBase) << "\n";
            out << "Linear = " << FormatFloat(a_cfg.formulaLinear) << "\n";
            out << "Quadratic = " << FormatFloat(a_cfg.formulaQuadratic) << "\n";
            out << "Exponent = " << FormatFloat(a_cfg.formulaExponent) << "\n";
            out << "MaxPlayerLevel = " << a_cfg.maxPlayerLevel << "\n";
            out << "PreserveProgressOnCurveChange = " << (a_cfg.preserveProgressOnCurveChange ? "true" : "false") << "\n\n";

            out << RenderBreakpoints(a_cfg);
            return out.str();
        }

        bool WriteAtomically(const std::filesystem::path& a_target, const std::string& a_content)
        {
            if (a_content.size() < 32) {
                logger::error("Refusing to write suspiciously short TOML ({} bytes) to {}.", a_content.size(), a_target.string());
                return false;
            }

            std::error_code ec;
            std::filesystem::create_directories(a_target.parent_path(), ec);
            if (ec) {
                logger::error("Failed to create directory {}: {}", a_target.parent_path().string(), ec.message());
                return false;
            }

            auto tmp = a_target;
            tmp += ".tmp";
            {
                std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
                if (!ofs) {
                    logger::error("Failed to open temp file {} for writing.", tmp.string());
                    return false;
                }
                ofs.write(a_content.data(), static_cast<std::streamsize>(a_content.size()));
                ofs.flush();
                if (!ofs) {
                    logger::error("Failed while writing temp file {}.", tmp.string());
                    return false;
                }
            }

            try {
                (void)toml::parse_file(tmp.string());
            } catch (const toml::parse_error& err) {
                logger::error("Generated TOML failed self-parse ({}): {}", tmp.string(), err.description());
                std::filesystem::remove(tmp, ec);
                return false;
            }

            std::filesystem::rename(tmp, a_target, ec);
            if (ec) {
                std::filesystem::copy_file(tmp, a_target, std::filesystem::copy_options::overwrite_existing, ec);
                std::filesystem::remove(tmp);
                if (ec) {
                    logger::error("Failed to replace {}: {}", a_target.string(), ec.message());
                    return false;
                }
            }
            return true;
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
        if (EqualsIgnoreCase(a_str, "Vanilla")) return CurveMode::kVanilla;
        if (EqualsIgnoreCase(a_str, "Breakpoints")) return CurveMode::kBreakpoints;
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
        if (EqualsIgnoreCase(a_str, "TopLeftNotification") || EqualsIgnoreCase(a_str, "Notification")) {
            return HudFeedbackMode::kTopLeftNotification;
        }
        if (EqualsIgnoreCase(a_str, "Silent") || EqualsIgnoreCase(a_str, "Off")) {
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

        try {
            const auto tbl = toml::parse_file(path.string());
            ApplyTableToConfig(tbl, fresh);
            g_config = std::move(fresh);
            logger::info(
                "Loaded {}: preset={}, curve={}, skillXPWeight={:.2f}, globalMult={:.2f}, maxLevel={}.",
                path.string(),
                g_config.activePreset,
                CurveModeToString(g_config.curveMode),
                g_config.skillXPWeight,
                g_config.globalXPMult,
                g_config.maxPlayerLevel);
            return true;
        } catch (const toml::parse_error& err) {
            logger::error("Failed to parse {}: {}", path.string(), err.description());
            return false;
        }
    }

    bool Save()
    {
        const auto guard = Lock();
        SanitizeConfig(g_config);
        const auto path = MainConfigPath();

        if (!std::filesystem::exists(path)) {
            return WriteAtomically(path, RenderFullDocument(g_config, false, "Merit configuration"));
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
            return WriteAtomically(path, RenderFullDocument(g_config, false, "Merit configuration"));
        }

        std::vector<std::string> outLines;
        std::string currentSection;
        bool skippingBreakpoint = false;
        bool wroteBreakpoints = false;

        struct RequiredKey
        {
            const char* section;
            const char* key;
            bool seen{ false };
        };
        std::vector<RequiredKey> required{
            { "General", "ActivePreset" },
            { "General", "GlobalXPMult" },
            { "General", "CoalesceWindow" },
            { "General", "HudFeedback" },
            { "SkillXP", "SkillXPWeight" },
            { "Curve", "Mode" },
            { "Curve", "Base" },
            { "Curve", "Linear" },
            { "Curve", "Quadratic" },
            { "Curve", "Exponent" },
            { "Curve", "MaxPlayerLevel" },
            { "Curve", "PreserveProgressOnCurveChange" },
        };
        for (const auto& sk : kSkills) {
            required.push_back({ "SkillXP.Weights", sk.key, false });
        }

        auto flushMissingForSection = [&](std::string_view a_sec) {
            for (auto& rk : required) {
                if (!rk.seen && a_sec == rk.section) {
                    if (auto val = FormatKeyValue(rk.section, rk.key, g_config, true)) {
                        outLines.push_back(std::format("{} = {}", rk.key, *val));
                        rk.seen = true;
                    }
                }
            }
        };

        std::istringstream iss(existing);
        std::string line;
        while (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const std::string trimmed = Trim(line);

            if (trimmed.starts_with("[[")) {
                const auto closeBrackets = trimmed.find("]]");
                if (closeBrackets != std::string::npos) {
                    const std::string trailing = Trim(std::string_view(trimmed).substr(closeBrackets + 2));
                    if (trailing.empty() || trailing.front() == '#') {
                        const std::string arrName = Trim(std::string_view(trimmed).substr(2, closeBrackets - 2));
                        if (arrName == "Curve.Breakpoints") {
                            flushMissingForSection(currentSection);
                            currentSection = "Curve.Breakpoints";
                            if (!wroteBreakpoints) {
                                std::istringstream bpStream(RenderBreakpoints(g_config));
                                std::string bpLine;
                                while (std::getline(bpStream, bpLine)) {
                                    outLines.push_back(bpLine);
                                }
                                wroteBreakpoints = true;
                            }
                            skippingBreakpoint = true;
                            continue;
                        }
                        flushMissingForSection(currentSection);
                        skippingBreakpoint = false;
                        currentSection = arrName;
                        outLines.push_back(line);
                        continue;
                    }
                }
            }

            if (!trimmed.empty() && trimmed.front() == '[' && !trimmed.starts_with("[[")) {
                const auto closeBracket = trimmed.find(']');
                if (closeBracket != std::string::npos) {
                    const std::string trailing = Trim(std::string_view(trimmed).substr(closeBracket + 1));
                    if (trailing.empty() || trailing.front() == '#') {
                        flushMissingForSection(currentSection);
                        skippingBreakpoint = false;
                        currentSection = Trim(std::string_view(trimmed).substr(1, closeBracket - 1));
                        outLines.push_back(line);
                        continue;
                    }
                }
            }

            if (skippingBreakpoint) {
                if (!trimmed.empty() && trimmed.front() == '#') {
                    outLines.push_back(line);
                }
                continue;
            }

            std::string indent;
            std::string key;
            std::string suffix;
            if (TrySplitKeyLine(line, indent, key, suffix)) {
                if (auto val = FormatKeyValue(currentSection, key, g_config, true)) {
                    outLines.push_back(std::format("{}{} = {}{}", indent, key, *val, suffix));
                    for (auto& rk : required) {
                        if (currentSection == rk.section && key == rk.key) rk.seen = true;
                    }
                    continue;
                }
            }

            outLines.push_back(line);
        }
        flushMissingForSection(currentSection);

        for (const char* sec : { "General", "SkillXP", "SkillXP.Weights", "Curve" }) {
            bool anyMissing = false;
            for (const auto& rk : required) {
                if (!rk.seen && std::string_view(sec) == rk.section) {
                    anyMissing = true;
                    break;
                }
            }
            if (anyMissing) {
                if (!outLines.empty() && !outLines.back().empty()) outLines.emplace_back();
                outLines.push_back(std::format("[{}]", sec));
                flushMissingForSection(sec);
            }
        }

        if (!wroteBreakpoints && !g_config.breakpoints.empty()) {
            if (!outLines.empty() && !outLines.back().empty()) outLines.emplace_back();
            std::istringstream bpStream(RenderBreakpoints(g_config));
            std::string bpLine;
            while (std::getline(bpStream, bpLine)) {
                outLines.push_back(bpLine);
            }
        }

        std::ostringstream finalOut;
        for (const auto& l : outLines) {
            finalOut << l << "\n";
        }
        const bool ok = WriteAtomically(path, finalOut.str());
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
            if (EqualsIgnoreCase(p.extension().string(), ".toml")) {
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

        try {
            const auto tbl = toml::parse_file(path.string());
            Config updated = g_config;
            ApplyTableToConfig(tbl, updated);
            updated.activePreset = std::string(a_presetName);
            g_config = std::move(updated);
            logger::info("Applied preset {}.", a_presetName);
            return Save();
        } catch (const toml::parse_error& err) {
            logger::error("Failed to parse preset {}: {}", path.string(), err.description());
            return false;
        }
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

        SanitizeConfig(g_config);
        g_config.activePreset = clean;
        const auto path = PresetsDir() / std::format("{}.toml", clean);
        const bool ok = WriteAtomically(path, RenderFullDocument(g_config, true, std::format("Merit preset: {}", clean)));
        if (ok) {
            logger::info("Exported preset {}.", path.string());
            (void)Save();
            if (a_outFileName) *a_outFileName = clean;
        }
        return ok;
    }
}
