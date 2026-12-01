#include "PCH.h"
#include "SettingsInternal.h"

#include <charconv>
#include <toml++/toml.h>

namespace Settings::Detail
{
    namespace
    {
        void ClampFloat(float& a_val, float a_default, float a_min, float a_max) noexcept
        {
            if (!std::isfinite(a_val)) a_val = a_default;
            a_val = std::clamp(a_val, a_min, a_max);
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
    }

    // Clamp every numeric setting to safe bounds and keep breakpoints and custom quest IDs sorted and deduplicated.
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
            ClampFloat(bp.slope, 25.0f, 0.0f, 10000.0f);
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

    bool LoadConfigFromToml(const std::filesystem::path& a_path, Config& a_outCfg, std::string& a_outError)
    {
        try {
            const auto tbl = toml::parse_file(a_path.string());
            ApplyTableToConfig(tbl, a_outCfg);
            return true;
        } catch (const toml::parse_error& err) {
            a_outError = std::string(err.description());
            return false;
        }
    }
}
