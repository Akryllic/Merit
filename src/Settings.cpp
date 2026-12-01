#include "PCH.h"
#include "Settings.h"

#include <cctype>
#include <charconv>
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

        [[nodiscard]] std::string UnquoteKey(std::string_view a_sv)
        {
            const std::string t = Trim(a_sv);
            if (t.size() >= 2 && ((t.front() == '"' && t.back() == '"') || (t.front() == '\'' && t.back() == '\''))) {
                return t.substr(1, t.size() - 2);
            }
            return t;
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

        void ClampFloat(float& a_val, float a_default, float a_min, float a_max) noexcept
        {
            if (!std::isfinite(a_val)) a_val = a_default;
            a_val = std::clamp(a_val, a_min, a_max);
        }

        void SanitizeConfig(Config& a_cfg)
        {
            ClampFloat(a_cfg.globalXPMult, 1.0f, 0.0f, 10.0f);
            ClampFloat(a_cfg.coalesceWindow, 1.0f, 0.0f, 10.0f);
            ClampFloat(a_cfg.skillXPWeight, 0.0f, 0.0f, 1.0f);

            for (auto& w : a_cfg.perSkillWeights) {
                ClampFloat(w, 1.0f, 0.0f, 5.0f);
            }

            ClampFloat(a_cfg.formulaBase, 75.0f, 0.0f, 100000.0f);
            ClampFloat(a_cfg.formulaLinear, 25.0f, 0.0f, 10000.0f);
            ClampFloat(a_cfg.formulaQuadratic, 0.0f, 0.0f, 1000.0f);
            ClampFloat(a_cfg.formulaExponent, 2.0f, 0.5f, 4.0f);

            a_cfg.maxPlayerLevel = std::clamp(a_cfg.maxPlayerLevel, 0, 9999);

            if (a_cfg.breakpoints.empty()) {
                a_cfg.breakpoints.push_back({ 1, 75.0f, 25.0f });
            }
            for (auto& bp : a_cfg.breakpoints) {
                bp.level = std::clamp(bp.level, 1, 9999);
                ClampFloat(bp.base, 75.0f, 1.0f, 1000000.0f);
                ClampFloat(bp.slope, 25.0f, 0.0f, 100000.0f);
            }
            std::sort(a_cfg.breakpoints.begin(), a_cfg.breakpoints.end(), [](const Breakpoint& a, const Breakpoint& b) {
                return a.level < b.level;
            });

            auto& q = a_cfg.quests;
            ClampFloat(q.newGameGraceSeconds, 10.0f, 0.0f, 300.0f);
            ClampFloat(q.postLoadGraceSeconds, 3.0f, 0.0f, 120.0f);
            ClampFloat(q.radiantQuestMult, 0.50f, 0.0f, 5.0f);
            ClampFloat(q.mainQuestXP, 150.0f, 0.0f, 10000.0f);
            ClampFloat(q.magesGuildXP, 100.0f, 0.0f, 10000.0f);
            ClampFloat(q.thievesGuildXP, 100.0f, 0.0f, 10000.0f);
            ClampFloat(q.darkBrotherhoodXP, 100.0f, 0.0f, 10000.0f);
            ClampFloat(q.companionsXP, 100.0f, 0.0f, 10000.0f);
            ClampFloat(q.civilWarXP, 110.0f, 0.0f, 10000.0f);
            ClampFloat(q.dawnguardXP, 120.0f, 0.0f, 10000.0f);
            ClampFloat(q.dragonbornXP, 120.0f, 0.0f, 10000.0f);
            ClampFloat(q.daedricQuestXP, 125.0f, 0.0f, 10000.0f);
            ClampFloat(q.sideQuestXP, 90.0f, 0.0f, 10000.0f);
            ClampFloat(q.miscQuestXP, 35.0f, 0.0f, 10000.0f);
            ClampFloat(q.noneTypeQuestXP, 0.0f, 0.0f, 10000.0f);
            ClampFloat(q.objectiveXP, 20.0f, 0.0f, 5000.0f);
            ClampFloat(q.miscObjectiveXP, 25.0f, 0.0f, 5000.0f);
            for (auto& ct : q.customTypes) {
                ct.typeID = std::clamp(ct.typeID, 12, 255);
                ClampFloat(ct.xp, 75.0f, 0.0f, 10000.0f);
            }
            std::sort(q.customTypes.begin(), q.customTypes.end(), [](const CustomQuestTypeRule& a, const CustomQuestTypeRule& b) {
                return a.typeID < b.typeID;
            });
            q.customTypes.erase(
                std::unique(q.customTypes.begin(), q.customTypes.end(), [](const CustomQuestTypeRule& a, const CustomQuestTypeRule& b) {
                    return a.typeID == b.typeID;
                }),
                q.customTypes.end());

            auto& ex = a_cfg.exploration;
            ClampFloat(ex.repeatClearMult, 0.30f, 0.0f, 2.0f);
            ClampFloat(ex.discovery.cityXP, 40.0f, 0.0f, 5000.0f);
            ClampFloat(ex.discovery.townXP, 30.0f, 0.0f, 5000.0f);
            ClampFloat(ex.discovery.settlementXP, 22.0f, 0.0f, 5000.0f);
            ClampFloat(ex.discovery.caveXP, 20.0f, 0.0f, 5000.0f);
            ClampFloat(ex.discovery.campXP, 15.0f, 0.0f, 5000.0f);
            ClampFloat(ex.discovery.fortXP, 25.0f, 0.0f, 5000.0f);
            ClampFloat(ex.discovery.nordicRuinXP, 25.0f, 0.0f, 5000.0f);
            ClampFloat(ex.discovery.dwemerRuinXP, 30.0f, 0.0f, 5000.0f);
            ClampFloat(ex.discovery.dragonLairXP, 35.0f, 0.0f, 5000.0f);
            ClampFloat(ex.discovery.doomstoneXP, 30.0f, 0.0f, 5000.0f);
            ClampFloat(ex.discovery.shrineXP, 30.0f, 0.0f, 5000.0f);
            ClampFloat(ex.discovery.orcStrongholdXP, 25.0f, 0.0f, 5000.0f);
            ClampFloat(ex.discovery.giantCampXP, 22.0f, 0.0f, 5000.0f);
            ClampFloat(ex.discovery.groveXP, 18.0f, 0.0f, 5000.0f);
            ClampFloat(ex.discovery.landmarkXP, 18.0f, 0.0f, 5000.0f);
            ClampFloat(ex.discovery.defaultXP, 15.0f, 0.0f, 5000.0f);

            ClampFloat(ex.clearing.caveXP, 75.0f, 0.0f, 10000.0f);
            ClampFloat(ex.clearing.campXP, 55.0f, 0.0f, 10000.0f);
            ClampFloat(ex.clearing.fortXP, 85.0f, 0.0f, 10000.0f);
            ClampFloat(ex.clearing.nordicRuinXP, 95.0f, 0.0f, 10000.0f);
            ClampFloat(ex.clearing.dwemerRuinXP, 120.0f, 0.0f, 10000.0f);
            ClampFloat(ex.clearing.dragonLairXP, 110.0f, 0.0f, 10000.0f);
            ClampFloat(ex.clearing.shrineXP, 90.0f, 0.0f, 10000.0f);
            ClampFloat(ex.clearing.orcStrongholdXP, 80.0f, 0.0f, 10000.0f);
            ClampFloat(ex.clearing.giantCampXP, 80.0f, 0.0f, 10000.0f);
            ClampFloat(ex.clearing.defaultXP, 75.0f, 0.0f, 10000.0f);

            auto& bk = a_cfg.books;
            bk.minValue = std::clamp(bk.minValue, 0, 100000);
            ClampFloat(bk.baseXP, 6.0f, 0.0f, 1000.0f);
            ClampFloat(bk.valueSqrtMult, 0.80f, 0.0f, 50.0f);
            ClampFloat(bk.maxXP, 35.0f, 0.0f, 5000.0f);

            auto& kl = a_cfg.kills;
            ClampFloat(kl.damageThreshold, 0.20f, 0.0f, 1.0f);
            ClampFloat(kl.environmentalTagWindow, 10.0f, 0.0f, 120.0f);
            ClampFloat(kl.levelFactor, 0.75f, 0.0f, 3.0f);
            ClampFloat(kl.minLevelMult, 0.25f, 0.0f, 5.0f);
            ClampFloat(kl.maxLevelMult, 2.00f, 0.1f, 10.0f);
            if (kl.maxLevelMult < kl.minLevelMult) {
                kl.maxLevelMult = kl.minLevelMult;
            }
            ClampFloat(kl.bossMult, 1.75f, 0.1f, 10.0f);
            ClampFloat(kl.uniqueMult, 1.35f, 0.1f, 10.0f);
            ClampFloat(kl.partyEngageRadius, 3000.0f, 250.0f, 20000.0f);
            ClampFloat(kl.perFollowerPenalty, 0.20f, 0.0f, 0.90f);
            ClampFloat(kl.minPartyMult, 0.40f, 0.05f, 1.0f);

            ClampFloat(kl.baseXP.dragon, 200.0f, 0.0f, 10000.0f);
            ClampFloat(kl.baseXP.dragonPriest, 160.0f, 0.0f, 10000.0f);
            ClampFloat(kl.baseXP.giant, 90.0f, 0.0f, 10000.0f);
            ClampFloat(kl.baseXP.daedra, 45.0f, 0.0f, 10000.0f);
            ClampFloat(kl.baseXP.dwarvenAutomaton, 40.0f, 0.0f, 10000.0f);
            ClampFloat(kl.baseXP.vampire, 35.0f, 0.0f, 10000.0f);
            ClampFloat(kl.baseXP.humanoid, 22.0f, 0.0f, 10000.0f);
            ClampFloat(kl.baseXP.undead, 20.0f, 0.0f, 10000.0f);
            ClampFloat(kl.baseXP.beast, 18.0f, 0.0f, 10000.0f);
            ClampFloat(kl.baseXP.critter, 2.0f, 0.0f, 10000.0f);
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

            if (const auto* q = a_tbl["Quests"].as_table()) {
                auto& dst = a_cfg.quests;
                if (auto v = (*q)["Enabled"].value<bool>()) dst.enabled = *v;
                if (auto v = (*q)["ObjectivesEnabled"].value<bool>()) dst.objectivesEnabled = *v;
                if (auto v = (*q)["RequireDisplayedObjective"].value<bool>()) dst.requireDisplayedObjective = *v;
                if (auto v = (*q)["HonorNoStatsTrackingFlag"].value<bool>()) dst.honorNoStatsTrackingFlag = *v;
                if (auto v = (*q)["FilterUnnamedOrEmpty"].value<bool>()) dst.filterUnnamedOrEmpty = *v;
                if (auto v = (*q)["NewGameGraceSeconds"].value<double>()) dst.newGameGraceSeconds = static_cast<float>(*v);
                if (auto v = (*q)["PostLoadGraceSeconds"].value<double>()) dst.postLoadGraceSeconds = static_cast<float>(*v);
                if (auto v = (*q)["RadiantQuestMult"].value<double>()) dst.radiantQuestMult = static_cast<float>(*v);

                if (auto v = (*q)["MainQuestXP"].value<double>()) dst.mainQuestXP = static_cast<float>(*v);
                if (auto v = (*q)["MagesGuildXP"].value<double>()) dst.magesGuildXP = static_cast<float>(*v);
                if (auto v = (*q)["ThievesGuildXP"].value<double>()) dst.thievesGuildXP = static_cast<float>(*v);
                if (auto v = (*q)["DarkBrotherhoodXP"].value<double>()) dst.darkBrotherhoodXP = static_cast<float>(*v);
                if (auto v = (*q)["CompanionsXP"].value<double>()) dst.companionsXP = static_cast<float>(*v);
                if (auto v = (*q)["CivilWarXP"].value<double>()) dst.civilWarXP = static_cast<float>(*v);
                if (auto v = (*q)["DawnguardXP"].value<double>()) dst.dawnguardXP = static_cast<float>(*v);
                if (auto v = (*q)["DragonbornXP"].value<double>()) dst.dragonbornXP = static_cast<float>(*v);
                if (auto v = (*q)["DaedricQuestXP"].value<double>()) dst.daedricQuestXP = static_cast<float>(*v);
                if (auto v = (*q)["SideQuestXP"].value<double>()) dst.sideQuestXP = static_cast<float>(*v);
                if (auto v = (*q)["MiscQuestXP"].value<double>()) dst.miscQuestXP = static_cast<float>(*v);
                if (auto v = (*q)["NoneTypeQuestXP"].value<double>()) dst.noneTypeQuestXP = static_cast<float>(*v);
                if (auto v = (*q)["ObjectiveXP"].value<double>()) dst.objectiveXP = static_cast<float>(*v);
                if (auto v = (*q)["MiscObjectiveXP"].value<double>()) dst.miscObjectiveXP = static_cast<float>(*v);

                if (const auto* ct = (*q)["CustomTypes"].as_table()) {
                    dst.customTypes.clear();
                    for (const auto& [k, node] : *ct) {
                        const auto keySv = k.str();
                        int parsedID = 0;
                        const auto [ptr, ec] = std::from_chars(keySv.data(), keySv.data() + keySv.size(), parsedID);
                        if (ec == std::errc{} && ptr == keySv.data() + keySv.size()) {
                            if (auto xpVal = node.value<double>()) {
                                dst.customTypes.push_back({ parsedID, static_cast<float>(*xpVal) });
                            }
                        }
                    }
                }
            }

            if (const auto* ex = a_tbl["Exploration"].as_table()) {
                auto& dst = a_cfg.exploration;
                if (auto v = (*ex)["DiscoveryEnabled"].value<bool>()) dst.discoveryEnabled = *v;
                if (auto v = (*ex)["ClearingEnabled"].value<bool>()) dst.clearingEnabled = *v;
                if (auto v = (*ex)["RepeatClearMult"].value<double>()) dst.repeatClearMult = static_cast<float>(*v);

                if (const auto* d = (*ex)["Discovery"].as_table()) {
                    if (auto v = (*d)["City"].value<double>()) dst.discovery.cityXP = static_cast<float>(*v);
                    if (auto v = (*d)["Town"].value<double>()) dst.discovery.townXP = static_cast<float>(*v);
                    if (auto v = (*d)["Settlement"].value<double>()) dst.discovery.settlementXP = static_cast<float>(*v);
                    if (auto v = (*d)["Cave"].value<double>()) dst.discovery.caveXP = static_cast<float>(*v);
                    if (auto v = (*d)["Camp"].value<double>()) dst.discovery.campXP = static_cast<float>(*v);
                    if (auto v = (*d)["Fort"].value<double>()) dst.discovery.fortXP = static_cast<float>(*v);
                    if (auto v = (*d)["NordicRuin"].value<double>()) dst.discovery.nordicRuinXP = static_cast<float>(*v);
                    if (auto v = (*d)["DwemerRuin"].value<double>()) dst.discovery.dwemerRuinXP = static_cast<float>(*v);
                    if (auto v = (*d)["DragonLair"].value<double>()) dst.discovery.dragonLairXP = static_cast<float>(*v);
                    if (auto v = (*d)["Doomstone"].value<double>()) dst.discovery.doomstoneXP = static_cast<float>(*v);
                    if (auto v = (*d)["Shrine"].value<double>()) dst.discovery.shrineXP = static_cast<float>(*v);
                    if (auto v = (*d)["OrcStronghold"].value<double>()) dst.discovery.orcStrongholdXP = static_cast<float>(*v);
                    if (auto v = (*d)["GiantCamp"].value<double>()) dst.discovery.giantCampXP = static_cast<float>(*v);
                    if (auto v = (*d)["Grove"].value<double>()) dst.discovery.groveXP = static_cast<float>(*v);
                    if (auto v = (*d)["Landmark"].value<double>()) dst.discovery.landmarkXP = static_cast<float>(*v);
                    if (auto v = (*d)["Default"].value<double>()) dst.discovery.defaultXP = static_cast<float>(*v);
                }

                if (const auto* c = (*ex)["Clearing"].as_table()) {
                    if (auto v = (*c)["Cave"].value<double>()) dst.clearing.caveXP = static_cast<float>(*v);
                    if (auto v = (*c)["Camp"].value<double>()) dst.clearing.campXP = static_cast<float>(*v);
                    if (auto v = (*c)["Fort"].value<double>()) dst.clearing.fortXP = static_cast<float>(*v);
                    if (auto v = (*c)["NordicRuin"].value<double>()) dst.clearing.nordicRuinXP = static_cast<float>(*v);
                    if (auto v = (*c)["DwemerRuin"].value<double>()) dst.clearing.dwemerRuinXP = static_cast<float>(*v);
                    if (auto v = (*c)["DragonLair"].value<double>()) dst.clearing.dragonLairXP = static_cast<float>(*v);
                    if (auto v = (*c)["Shrine"].value<double>()) dst.clearing.shrineXP = static_cast<float>(*v);
                    if (auto v = (*c)["OrcStronghold"].value<double>()) dst.clearing.orcStrongholdXP = static_cast<float>(*v);
                    if (auto v = (*c)["GiantCamp"].value<double>()) dst.clearing.giantCampXP = static_cast<float>(*v);
                    if (auto v = (*c)["Default"].value<double>()) dst.clearing.defaultXP = static_cast<float>(*v);
                }
            }

            if (const auto* bk = a_tbl["Books"].as_table()) {
                auto& dst = a_cfg.books;
                if (auto v = (*bk)["Enabled"].value<bool>()) dst.enabled = *v;
                if (auto v = (*bk)["MinValue"].value<std::int64_t>()) dst.minValue = static_cast<int>(*v);
                if (auto v = (*bk)["BaseXP"].value<double>()) dst.baseXP = static_cast<float>(*v);
                if (auto v = (*bk)["ValueSqrtMult"].value<double>()) dst.valueSqrtMult = static_cast<float>(*v);
                if (auto v = (*bk)["MaxXP"].value<double>()) dst.maxXP = static_cast<float>(*v);
                if (auto v = (*bk)["ExcludeNotesAndRecipes"].value<bool>()) dst.excludeNotesAndRecipes = *v;
                if (auto v = (*bk)["ExcludeSkillBooks"].value<bool>()) dst.excludeSkillBooks = *v;
                if (auto v = (*bk)["ExcludeSpellTomes"].value<bool>()) dst.excludeSpellTomes = *v;
            }

            if (const auto* kl = a_tbl["Kills"].as_table()) {
                auto& dst = a_cfg.kills;
                if (auto v = (*kl)["Enabled"].value<bool>()) dst.enabled = *v;
                if (auto v = (*kl)["HostileOnly"].value<bool>()) dst.hostileOnly = *v;
                if (auto v = (*kl)["DamageThreshold"].value<double>()) dst.damageThreshold = static_cast<float>(*v);
                if (auto v = (*kl)["CountMinionDamage"].value<bool>()) dst.countMinionDamage = *v;
                if (auto v = (*kl)["CountFollowerDamage"].value<bool>()) dst.countFollowerDamage = *v;
                if (auto v = (*kl)["KillSummonedOrReanimatedXP"].value<bool>()) dst.killSummonedOrReanimatedXP = *v;
                if (auto v = (*kl)["EnvironmentalTagWindow"].value<double>()) dst.environmentalTagWindow = static_cast<float>(*v);
                if (auto v = (*kl)["LevelFactor"].value<double>()) dst.levelFactor = static_cast<float>(*v);
                if (auto v = (*kl)["MinLevelMult"].value<double>()) dst.minLevelMult = static_cast<float>(*v);
                if (auto v = (*kl)["MaxLevelMult"].value<double>()) dst.maxLevelMult = static_cast<float>(*v);
                if (auto v = (*kl)["BossMult"].value<double>()) dst.bossMult = static_cast<float>(*v);
                if (auto v = (*kl)["UniqueMult"].value<double>()) dst.uniqueMult = static_cast<float>(*v);
                if (auto v = (*kl)["PartySplitEnabled"].value<bool>()) dst.partySplitEnabled = *v;
                if (auto v = (*kl)["PartyEngageRadius"].value<double>()) dst.partyEngageRadius = static_cast<float>(*v);
                if (auto v = (*kl)["PerFollowerPenalty"].value<double>()) dst.perFollowerPenalty = static_cast<float>(*v);
                if (auto v = (*kl)["MinPartyMult"].value<double>()) dst.minPartyMult = static_cast<float>(*v);

                if (const auto* bx = (*kl)["BaseXP"].as_table()) {
                    if (auto v = (*bx)["Dragon"].value<double>()) dst.baseXP.dragon = static_cast<float>(*v);
                    if (auto v = (*bx)["DragonPriest"].value<double>()) dst.baseXP.dragonPriest = static_cast<float>(*v);
                    if (auto v = (*bx)["Giant"].value<double>()) dst.baseXP.giant = static_cast<float>(*v);
                    if (auto v = (*bx)["Daedra"].value<double>()) dst.baseXP.daedra = static_cast<float>(*v);
                    if (auto v = (*bx)["DwarvenAutomaton"].value<double>()) dst.baseXP.dwarvenAutomaton = static_cast<float>(*v);
                    if (auto v = (*bx)["Vampire"].value<double>()) dst.baseXP.vampire = static_cast<float>(*v);
                    if (auto v = (*bx)["Humanoid"].value<double>()) dst.baseXP.humanoid = static_cast<float>(*v);
                    if (auto v = (*bx)["Undead"].value<double>()) dst.baseXP.undead = static_cast<float>(*v);
                    if (auto v = (*bx)["Beast"].value<double>()) dst.baseXP.beast = static_cast<float>(*v);
                    if (auto v = (*bx)["Critter"].value<double>()) dst.baseXP.critter = static_cast<float>(*v);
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
            std::initializer_list<const char*> keys;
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

        [[nodiscard]] std::string RenderFullDocument(const Config& a_cfg, bool a_isPreset, std::string_view a_headerTitle)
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
            for (const auto& ct : g_config.quests.customTypes) {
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
                if (auto val = FormatKeyValue(currentSection, cleanKey, g_config, true)) {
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

        if (!wroteBreakpoints && !g_config.breakpoints.empty()) {
            if (!outLines.empty() && !outLines.back().empty()) outLines.emplace_back();
            std::istringstream bpStream(RenderBreakpoints(g_config));
            std::string bpLine;
            while (std::getline(bpStream, bpLine)) {
                outLines.push_back(bpLine);
            }
        }

        if (!sawCustomQuestTypes && !g_config.quests.customTypes.empty()) {
            if (!outLines.empty() && !outLines.back().empty()) outLines.emplace_back();
            outLines.emplace_back("[Quests.CustomTypes]");
            flushCustomQuestTypes();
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
            Config updated{};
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
