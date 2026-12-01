#include "PCH.h"
#include "SettingsInternal.h"

#include <toml++/toml.h>

namespace Settings::Detail
{
    namespace
    {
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

        [[nodiscard]] const char* BoolStr(bool a_v) noexcept
        {
            return a_v ? "true" : "false";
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
                if (a_key == "PreserveProgressOnCurveChange") return BoolStr(a_cfg.preserveProgressOnCurveChange);
            } else if (a_section == "Quests") {
                const auto& q = a_cfg.quests;
                if (a_key == "Enabled") return BoolStr(q.enabled);
                if (a_key == "ObjectivesEnabled") return BoolStr(q.objectivesEnabled);
                if (a_key == "RequireDisplayedObjective") return BoolStr(q.requireDisplayedObjective);
                if (a_key == "HonorNoStatsTrackingFlag") return BoolStr(q.honorNoStatsTrackingFlag);
                if (a_key == "FilterUnnamedOrEmpty") return BoolStr(q.filterUnnamedOrEmpty);
                if (a_key == "NewGameGraceSeconds") return FormatFloat(q.newGameGraceSeconds);
                if (a_key == "PostLoadGraceSeconds") return FormatFloat(q.postLoadGraceSeconds);
                if (a_key == "RadiantQuestMult") return FormatFloat(q.radiantQuestMult);
                if (a_key == "MainQuestXP") return FormatFloat(q.mainQuestXP);
                if (a_key == "MagesGuildXP") return FormatFloat(q.magesGuildXP);
                if (a_key == "ThievesGuildXP") return FormatFloat(q.thievesGuildXP);
                if (a_key == "DarkBrotherhoodXP") return FormatFloat(q.darkBrotherhoodXP);
                if (a_key == "CompanionsXP") return FormatFloat(q.companionsXP);
                if (a_key == "CivilWarXP") return FormatFloat(q.civilWarXP);
                if (a_key == "DawnguardXP") return FormatFloat(q.dawnguardXP);
                if (a_key == "DragonbornXP") return FormatFloat(q.dragonbornXP);
                if (a_key == "DaedricQuestXP") return FormatFloat(q.daedricQuestXP);
                if (a_key == "SideQuestXP") return FormatFloat(q.sideQuestXP);
                if (a_key == "MiscQuestXP") return FormatFloat(q.miscQuestXP);
                if (a_key == "NoneTypeQuestXP") return FormatFloat(q.noneTypeQuestXP);
                if (a_key == "ObjectiveXP") return FormatFloat(q.objectiveXP);
                if (a_key == "MiscObjectiveXP") return FormatFloat(q.miscObjectiveXP);
            } else if (a_section == "Exploration") {
                const auto& ex = a_cfg.exploration;
                if (a_key == "DiscoveryEnabled") return BoolStr(ex.discoveryEnabled);
                if (a_key == "ClearingEnabled") return BoolStr(ex.clearingEnabled);
                if (a_key == "RepeatClearMult") return FormatFloat(ex.repeatClearMult);
            } else if (a_section == "Exploration.Discovery") {
                const auto& d = a_cfg.exploration.discovery;
                if (a_key == "City") return FormatFloat(d.cityXP);
                if (a_key == "Town") return FormatFloat(d.townXP);
                if (a_key == "Settlement") return FormatFloat(d.settlementXP);
                if (a_key == "Cave") return FormatFloat(d.caveXP);
                if (a_key == "Camp") return FormatFloat(d.campXP);
                if (a_key == "Fort") return FormatFloat(d.fortXP);
                if (a_key == "NordicRuin") return FormatFloat(d.nordicRuinXP);
                if (a_key == "DwemerRuin") return FormatFloat(d.dwemerRuinXP);
                if (a_key == "DragonLair") return FormatFloat(d.dragonLairXP);
                if (a_key == "Doomstone") return FormatFloat(d.doomstoneXP);
                if (a_key == "Shrine") return FormatFloat(d.shrineXP);
                if (a_key == "OrcStronghold") return FormatFloat(d.orcStrongholdXP);
                if (a_key == "GiantCamp") return FormatFloat(d.giantCampXP);
                if (a_key == "Grove") return FormatFloat(d.groveXP);
                if (a_key == "Landmark") return FormatFloat(d.landmarkXP);
                if (a_key == "Default") return FormatFloat(d.defaultXP);
            } else if (a_section == "Exploration.Clearing") {
                const auto& c = a_cfg.exploration.clearing;
                if (a_key == "Cave") return FormatFloat(c.caveXP);
                if (a_key == "Camp") return FormatFloat(c.campXP);
                if (a_key == "Fort") return FormatFloat(c.fortXP);
                if (a_key == "NordicRuin") return FormatFloat(c.nordicRuinXP);
                if (a_key == "DwemerRuin") return FormatFloat(c.dwemerRuinXP);
                if (a_key == "DragonLair") return FormatFloat(c.dragonLairXP);
                if (a_key == "Shrine") return FormatFloat(c.shrineXP);
                if (a_key == "OrcStronghold") return FormatFloat(c.orcStrongholdXP);
                if (a_key == "GiantCamp") return FormatFloat(c.giantCampXP);
                if (a_key == "Default") return FormatFloat(c.defaultXP);
            } else if (a_section == "Books") {
                const auto& bk = a_cfg.books;
                if (a_key == "Enabled") return BoolStr(bk.enabled);
                if (a_key == "MinValue") return std::to_string(bk.minValue);
                if (a_key == "BaseXP") return FormatFloat(bk.baseXP);
                if (a_key == "ValueSqrtMult") return FormatFloat(bk.valueSqrtMult);
                if (a_key == "MaxXP") return FormatFloat(bk.maxXP);
                if (a_key == "ExcludeNotesAndRecipes") return BoolStr(bk.excludeNotesAndRecipes);
                if (a_key == "ExcludeSkillBooks") return BoolStr(bk.excludeSkillBooks);
                if (a_key == "ExcludeSpellTomes") return BoolStr(bk.excludeSpellTomes);
            } else if (a_section == "Kills") {
                const auto& kl = a_cfg.kills;
                if (a_key == "Enabled") return BoolStr(kl.enabled);
                if (a_key == "HostileOnly") return BoolStr(kl.hostileOnly);
                if (a_key == "DamageThreshold") return FormatFloat(kl.damageThreshold);
                if (a_key == "CountMinionDamage") return BoolStr(kl.countMinionDamage);
                if (a_key == "CountFollowerDamage") return BoolStr(kl.countFollowerDamage);
                if (a_key == "KillSummonedOrReanimatedXP") return BoolStr(kl.killSummonedOrReanimatedXP);
                if (a_key == "EnvironmentalTagWindow") return FormatFloat(kl.environmentalTagWindow);
                if (a_key == "LevelFactor") return FormatFloat(kl.levelFactor);
                if (a_key == "MinLevelMult") return FormatFloat(kl.minLevelMult);
                if (a_key == "MaxLevelMult") return FormatFloat(kl.maxLevelMult);
                if (a_key == "BossMult") return FormatFloat(kl.bossMult);
                if (a_key == "UniqueMult") return FormatFloat(kl.uniqueMult);
                if (a_key == "PartySplitEnabled") return BoolStr(kl.partySplitEnabled);
                if (a_key == "PartyEngageRadius") return FormatFloat(kl.partyEngageRadius);
                if (a_key == "PerFollowerPenalty") return FormatFloat(kl.perFollowerPenalty);
                if (a_key == "MinPartyMult") return FormatFloat(kl.minPartyMult);
            } else if (a_section == "Kills.BaseXP") {
                const auto& bx = a_cfg.kills.baseXP;
                if (a_key == "Dragon") return FormatFloat(bx.dragon);
                if (a_key == "DragonPriest") return FormatFloat(bx.dragonPriest);
                if (a_key == "Giant") return FormatFloat(bx.giant);
                if (a_key == "Daedra") return FormatFloat(bx.daedra);
                if (a_key == "DwarvenAutomaton") return FormatFloat(bx.dwarvenAutomaton);
                if (a_key == "Vampire") return FormatFloat(bx.vampire);
                if (a_key == "Humanoid") return FormatFloat(bx.humanoid);
                if (a_key == "Undead") return FormatFloat(bx.undead);
                if (a_key == "Beast") return FormatFloat(bx.beast);
                if (a_key == "Critter") return FormatFloat(bx.critter);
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

        struct SectionSpec
        {
            const char* section;
            // Own the key pointers in a vector because std::initializer_list backing arrays expire after the full-expression.
            std::vector<const char*> keys;
        };

        [[nodiscard]] const std::vector<SectionSpec>& AllSectionSpecs(bool a_includeActivePreset)
        {
            static const std::vector<SectionSpec> kMainSpecs{
                { "General", { "ActivePreset", "GlobalXPMult", "CoalesceWindow", "HudFeedback" } },
                { "SkillXP", { "SkillXPWeight" } },
                { "SkillXP.Weights", {
                                         "OneHanded", "TwoHanded", "Archery", "Block", "Smithing", "HeavyArmor",
                                         "LightArmor", "Pickpocket", "Lockpicking", "Sneak", "Alchemy", "Speech",
                                         "Alteration", "Conjuration", "Destruction", "Illusion", "Restoration", "Enchanting" } },
                { "Curve", { "Mode", "Base", "Linear", "Quadratic", "Exponent", "MaxPlayerLevel", "PreserveProgressOnCurveChange" } },
                { "Quests", {
                                "Enabled", "ObjectivesEnabled", "RequireDisplayedObjective", "HonorNoStatsTrackingFlag",
                                "FilterUnnamedOrEmpty", "NewGameGraceSeconds", "PostLoadGraceSeconds", "RadiantQuestMult",
                                "MainQuestXP", "MagesGuildXP", "ThievesGuildXP", "DarkBrotherhoodXP", "CompanionsXP",
                                "CivilWarXP", "DawnguardXP", "DragonbornXP", "DaedricQuestXP", "SideQuestXP",
                                "MiscQuestXP", "NoneTypeQuestXP", "ObjectiveXP", "MiscObjectiveXP" } },
                { "Exploration", { "DiscoveryEnabled", "ClearingEnabled", "RepeatClearMult" } },
                { "Exploration.Discovery", {
                                               "City", "Town", "Settlement", "Cave", "Camp", "Fort", "NordicRuin", "DwemerRuin",
                                               "DragonLair", "Doomstone", "Shrine", "OrcStronghold", "GiantCamp", "Grove", "Landmark", "Default" } },
                { "Exploration.Clearing", {
                                              "Cave", "Camp", "Fort", "NordicRuin", "DwemerRuin",
                                              "DragonLair", "Shrine", "OrcStronghold", "GiantCamp", "Default" } },
                { "Books", {
                               "Enabled", "MinValue", "BaseXP", "ValueSqrtMult", "MaxXP",
                               "ExcludeNotesAndRecipes", "ExcludeSkillBooks", "ExcludeSpellTomes" } },
                { "Kills", {
                               "Enabled", "HostileOnly", "DamageThreshold", "CountMinionDamage", "CountFollowerDamage",
                               "KillSummonedOrReanimatedXP", "EnvironmentalTagWindow", "LevelFactor", "MinLevelMult", "MaxLevelMult",
                               "BossMult", "UniqueMult", "PartySplitEnabled", "PartyEngageRadius", "PerFollowerPenalty", "MinPartyMult" } },
                { "Kills.BaseXP", {
                                      "Dragon", "DragonPriest", "Giant", "Daedra", "DwarvenAutomaton",
                                      "Vampire", "Humanoid", "Undead", "Beast", "Critter" } },
            };

            static const std::vector<SectionSpec> kPresetSpecs = [] {
                auto copy = kMainSpecs;
                copy[0] = { "General", { "GlobalXPMult", "CoalesceWindow", "HudFeedback" } };
                return copy;
            }();

            return a_includeActivePreset ? kMainSpecs : kPresetSpecs;
        }
    }

    std::string RenderFullDocument(const Config& a_cfg, bool a_isPreset, std::string_view a_headerTitle)
    {
        std::ostringstream out;
        out << "# " << a_headerTitle << "\n\n";

        for (const auto& spec : AllSectionSpecs(!a_isPreset)) {
            out << "[" << spec.section << "]\n";
            for (const char* key : spec.keys) {
                if (auto val = FormatKeyValue(spec.section, key, a_cfg, !a_isPreset)) {
                    out << key << " = " << *val << "\n";
                }
            }
            out << "\n";

            if (std::string_view(spec.section) == "Curve") {
                out << RenderBreakpoints(a_cfg) << "\n";
            } else if (std::string_view(spec.section) == "Quests" && !a_cfg.quests.customTypes.empty()) {
                out << "[Quests.CustomTypes]\n";
                for (const auto& ct : a_cfg.quests.customTypes) {
                    out << "\"" << ct.typeID << "\" = " << FormatFloat(ct.xp) << "\n";
                }
                out << "\n";
            }
        }

        return out.str();
    }

    std::string PatchDocument(const std::string& a_existing, const Config& a_cfg)
    {
        std::vector<std::string> outLines;
        std::string currentSection;
        bool skippingBreakpoint = false;
        bool wroteBreakpoints = false;
        bool sawCustomQuestTypes = false;

        struct RequiredKey
        {
            const char* section;
            const char* key;
            bool seen{ false };
        };
        std::vector<RequiredKey> required;
        for (const auto& spec : AllSectionSpecs(true)) {
            for (const char* k : spec.keys) {
                required.push_back({ spec.section, k, false });
            }
        }

        auto flushCustomQuestTypes = [&]() {
            for (const auto& ct : a_cfg.quests.customTypes) {
                outLines.push_back(std::format("\"{}\" = {}", ct.typeID, FormatFloat(ct.xp)));
            }
        };

        auto flushMissingForSection = [&](std::string_view a_sec) {
            if (a_sec == "Quests.CustomTypes") {
                flushCustomQuestTypes();
                return;
            }
            for (auto& rk : required) {
                if (!rk.seen && a_sec == rk.section) {
                    if (auto val = FormatKeyValue(rk.section, rk.key, a_cfg, true)) {
                        outLines.push_back(std::format("{} = {}", rk.key, *val));
                        rk.seen = true;
                    }
                }
            }
        };

        std::istringstream iss(a_existing);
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
                                std::istringstream bpStream(RenderBreakpoints(a_cfg));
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
                        if (currentSection == "Quests.CustomTypes") {
                            sawCustomQuestTypes = true;
                        }
                        outLines.push_back(line);
                        continue;
                    }
                }
            }

            if (skippingBreakpoint || currentSection == "Quests.CustomTypes") {
                if (!trimmed.empty() && trimmed.front() == '#') {
                    outLines.push_back(line);
                }
                continue;
            }

            std::string indent;
            std::string key;
            std::string suffix;
            if (TrySplitKeyLine(line, indent, key, suffix)) {
                const std::string cleanKey = UnquoteKey(key);
                if (auto val = FormatKeyValue(currentSection, cleanKey, a_cfg, true)) {
                    outLines.push_back(std::format("{}{} = {}{}", indent, cleanKey, *val, suffix));
                    for (auto& rk : required) {
                        if (currentSection == rk.section && cleanKey == rk.key) rk.seen = true;
                    }
                    continue;
                }
            }

            outLines.push_back(line);
        }
        flushMissingForSection(currentSection);

        for (const auto& spec : AllSectionSpecs(true)) {
            bool anyMissing = false;
            for (const auto& rk : required) {
                if (!rk.seen && std::string_view(spec.section) == rk.section) {
                    anyMissing = true;
                    break;
                }
            }
            if (anyMissing) {
                if (!outLines.empty() && !outLines.back().empty()) outLines.emplace_back();
                outLines.push_back(std::format("[{}]", spec.section));
                flushMissingForSection(spec.section);
            }
        }

        if (!wroteBreakpoints && !a_cfg.breakpoints.empty()) {
            if (!outLines.empty() && !outLines.back().empty()) outLines.emplace_back();
            std::istringstream bpStream(RenderBreakpoints(a_cfg));
            std::string bpLine;
            while (std::getline(bpStream, bpLine)) {
                outLines.push_back(bpLine);
            }
        }

        if (!sawCustomQuestTypes && !a_cfg.quests.customTypes.empty()) {
            if (!outLines.empty() && !outLines.back().empty()) outLines.emplace_back();
            outLines.emplace_back("[Quests.CustomTypes]");
            flushCustomQuestTypes();
        }

        std::ostringstream finalOut;
        for (const auto& l : outLines) {
            finalOut << l << "\n";
        }
        return finalOut.str();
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
            ec.clear();
            std::filesystem::copy_file(tmp, a_target, std::filesystem::copy_options::overwrite_existing, ec);
            std::error_code rmEc;
            std::filesystem::remove(tmp, rmEc);
            if (ec) {
                logger::error("Failed to replace {}: {}", a_target.string(), ec.message());
                return false;
            }
        }
        return true;
    }
}
