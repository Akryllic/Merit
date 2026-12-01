#include "PCH.h"
#include "SourcesInternal.h"

#include "Overrides.h"
#include "Serialization.h"
#include "Settings.h"
#include "XPManager.h"

namespace Sources::Detail
{
    namespace
    {
        [[nodiscard]] bool IsRepeatableRadiantQuest(const RE::TESQuest* a_quest) noexcept
        {
            if (!a_quest) return false;
            if (a_quest->data.flags.all(RE::QuestFlag::kRunOnce)) return false;
            return a_quest->eventID != RE::QuestEvent::kNone ||
                   a_quest->data.flags.any(RE::QuestFlag::kAllowRepeatStages, RE::QuestFlag::kRepeatsConditions);
        }

        // BSSimpleList::begin() const fails to construct iterator_base from const Node* (CommonLibSSE-NG/include/RE/B/BSSimpleList.h:301).
        [[nodiscard]] bool QuestHasDisplayableObjective(RE::TESQuest* a_quest) noexcept
        {
            if (!a_quest) return false;
            for (const auto* obj : a_quest->objectives) {
                if (obj && !obj->displayText.empty()) {
                    return true;
                }
            }
            return false;
        }

        // Expands <Alias=...> and <Global=...> tokens from quest instance data so Scaleform and FLICK never see raw markup (CommonLibSSE-NG/include/RE/T/TESQuest.h:52-84,281).
        [[nodiscard]] std::string ResolveQuestDisplayText(
            RE::TESQuest* a_quest,
            std::string_view a_rawText,
            std::string_view a_fallback)
        {
            if (!a_quest || a_rawText.empty()) return std::string(a_fallback);
            if (a_rawText.find('<') == std::string_view::npos) {
                return std::string(a_rawText);
            }

            const RE::BGSQuestInstanceText* inst = nullptr;
            for (const auto* candidate : a_quest->instanceData) {
                if (candidate && candidate->id == a_quest->currentInstanceID) {
                    inst = candidate;
                    break;
                }
            }
            if (!inst && !a_quest->instanceData.empty()) {
                inst = a_quest->instanceData.back();
            }

            auto resolveTag = [&](std::string_view a_token) -> std::optional<std::string> {
                const auto eq = a_token.find('=');
                if (eq == std::string_view::npos) return std::nullopt;

                const std::string_view prefix = a_token.substr(0, eq);
                const std::string_view target = a_token.substr(eq + 1);
                if (target.empty()) return std::nullopt;

                if (EqualsIgnoreCase(prefix, "Alias") ||
                    (prefix.size() > 6 && EqualsIgnoreCase(prefix.substr(0, 6), "Alias."))) {
                    std::uint32_t matchedAliasID = std::numeric_limits<std::uint32_t>::max();
                    for (const auto* alias : a_quest->aliases) {
                        if (alias && !alias->aliasName.empty() && EqualsIgnoreCase(alias->aliasName.c_str(), target)) {
                            matchedAliasID = alias->aliasID;
                            break;
                        }
                    }
                    if (matchedAliasID == std::numeric_limits<std::uint32_t>::max()) {
                        return std::nullopt;
                    }

                    if (inst) {
                        for (const auto& sd : inst->stringData) {
                            if (sd.aliasID == matchedAliasID && sd.fullNameFormID != 0) {
                                if (auto* form = RE::TESForm::LookupByID(sd.fullNameFormID)) {
                                    const char* nm = form->GetName();
                                    if (nm && nm[0] != '\0') return std::string(nm);
                                }
                            }
                        }
                    }

                    if (auto ref = a_quest->GetAliasedRef(matchedAliasID).get()) {
                        const char* nm = ref->GetDisplayFullName();
                        if (!nm || nm[0] == '\0') nm = ref->GetName();
                        if (nm && nm[0] != '\0') return std::string(nm);
                    }
                    return std::nullopt;
                }

                if (EqualsIgnoreCase(prefix, "Global")) {
                    float val = 0.0f;
                    bool found = false;
                    if (inst) {
                        for (const auto& vd : inst->valueData) {
                            if (vd.global && EqualsIgnoreCase(vd.global->GetFormEditorID(), target)) {
                                val = vd.value;
                                found = true;
                                break;
                            }
                        }
                    }
                    if (!found && a_quest->textGlobals) {
                        for (const auto* glob : *a_quest->textGlobals) {
                            if (glob && EqualsIgnoreCase(glob->GetFormEditorID(), target)) {
                                val = glob->value;
                                found = true;
                                break;
                            }
                        }
                    }
                    if (!found) {
                        if (const auto* glob = RE::TESForm::LookupByEditorID<RE::TESGlobal>(target)) {
                            val = glob->value;
                            found = true;
                        }
                    }
                    if (!found || !std::isfinite(val)) return std::nullopt;
                    if (std::abs(val - std::round(val)) < 0.01f) {
                        return std::format("{:.0f}", val);
                    }
                    return std::format("{:.1f}", val);
                }

                return std::nullopt;
            };

            std::string out;
            out.reserve(a_rawText.size());
            std::size_t pos = 0;
            while (pos < a_rawText.size()) {
                const auto lt = a_rawText.find('<', pos);
                if (lt == std::string_view::npos) {
                    out.append(a_rawText.substr(pos));
                    break;
                }
                out.append(a_rawText.substr(pos, lt - pos));
                const auto gt = a_rawText.find('>', lt + 1);
                if (gt == std::string_view::npos) {
                    return std::string(a_fallback);
                }
                const auto replaced = resolveTag(a_rawText.substr(lt + 1, gt - lt - 1));
                if (!replaced) {
                    return std::string(a_fallback);
                }
                out.append(*replaced);
                pos = gt + 1;
            }

            return out.empty() ? std::string(a_fallback) : out;
        }

        [[nodiscard]] float BaseXPForQuestType(const Settings::QuestSettings& a_cfg, RE::QUEST_DATA::Type a_type, const char*& a_outTypeLabel) noexcept
        {
            const auto raw = static_cast<int>(static_cast<std::uint8_t>(a_type));
            switch (a_type) {
            case RE::QUEST_DATA::Type::kNone:
                a_outTypeLabel = "General";
                return a_cfg.noneTypeQuestXP;
            case RE::QUEST_DATA::Type::kMainQuest:
                a_outTypeLabel = "Main Quest";
                return a_cfg.mainQuestXP;
            case RE::QUEST_DATA::Type::kMagesGuild:
                a_outTypeLabel = "College";
                return a_cfg.magesGuildXP;
            case RE::QUEST_DATA::Type::kThievesGuild:
                a_outTypeLabel = "Thieves Guild";
                return a_cfg.thievesGuildXP;
            case RE::QUEST_DATA::Type::kDarkBrotherhood:
                a_outTypeLabel = "Dark Brotherhood";
                return a_cfg.darkBrotherhoodXP;
            case RE::QUEST_DATA::Type::kCompanionsQuest:
                a_outTypeLabel = "Companions";
                return a_cfg.companionsXP;
            case RE::QUEST_DATA::Type::kMiscellaneous:
                a_outTypeLabel = "Misc Quest";
                return a_cfg.miscQuestXP;
            case RE::QUEST_DATA::Type::kDaedric:
                a_outTypeLabel = "Daedric";
                return a_cfg.daedricQuestXP;
            case RE::QUEST_DATA::Type::kSideQuest:
                a_outTypeLabel = "Side Quest";
                return a_cfg.sideQuestXP;
            case RE::QUEST_DATA::Type::kCivilWar:
                a_outTypeLabel = "Civil War";
                return a_cfg.civilWarXP;
            case RE::QUEST_DATA::Type::kDLC01_Vampire:
                a_outTypeLabel = "Dawnguard";
                return a_cfg.dawnguardXP;
            case RE::QUEST_DATA::Type::kDLC02_Dragonborn:
                a_outTypeLabel = "Dragonborn";
                return a_cfg.dragonbornXP;
            default:
                for (const auto& ct : a_cfg.customTypes) {
                    if (ct.typeID == raw) {
                        a_outTypeLabel = "Custom Quest";
                        return ct.xp;
                    }
                }
                a_outTypeLabel = "Custom Quest";
                return a_cfg.sideQuestXP;
            }
        }

        class QuestStatusSink final : public RE::BSTEventSink<RE::QuestStatus::Event>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(
                const RE::QuestStatus::Event* a_event,
                RE::BSTEventSource<RE::QuestStatus::Event>*) override
            {
                if (!a_event || !a_event->quest || a_event->status != RE::QuestStatus::kCompleted) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                RE::TESQuest* quest = a_event->quest;
                if (quest->data.flags.any(RE::QuestFlag::kFailed)) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                const auto cfg = Settings::Snapshot();
                if (!cfg.quests.enabled) return RE::BSEventNotifyControl::kContinue;

                const char* fullName = quest->GetFullName();
                if (cfg.quests.filterUnnamedOrEmpty) {
                    if (!fullName || fullName[0] == '\0' || !QuestHasDisplayableObjective(quest)) {
                        return RE::BSEventNotifyControl::kContinue;
                    }
                }

                const char* typeLabel = "Quest";
                float baseXP = BaseXPForQuestType(cfg.quests, quest->GetType(), typeLabel);

                const std::string displayName = (fullName && fullName[0] != '\0') ?
                                                    ResolveQuestDisplayText(quest, fullName, typeLabel) :
                                                    std::format("Quest 0x{:08X}", quest->GetFormID());

                if (InGraceForConfig(cfg)) {
                    logger::info("Suppressed startup quest completion '{}' (0x{:08X}).", displayName, quest->GetFormID());
                    return RE::BSEventNotifyControl::kContinue;
                }

                const float pluginMult = Overrides::PluginMultiplier(quest);
                if (pluginMult <= 0.0f) {
                    logger::info("Suppressed quest '{}' (0x{:08X}) via plugin blacklist.", displayName, quest->GetFormID());
                    return RE::BSEventNotifyControl::kContinue;
                }

                float ruleMult = 1.0f;
                if (const auto rule = Overrides::LookupQuest(quest)) {
                    if (rule->baseXP) baseXP = *rule->baseXP;
                    ruleMult *= rule->mult;
                }

                const bool radiant = IsRepeatableRadiantQuest(quest);
                const float radiantMult = radiant ? cfg.quests.radiantQuestMult : 1.0f;
                const float points = baseXP * radiantMult * ruleMult * pluginMult;
                if (points <= 0.0f) return RE::BSEventNotifyControl::kContinue;

                std::string breakdown = std::format("{} ({}): Base {:.1f}", displayName, typeLabel, baseXP);
                if (radiant) breakdown += std::format(" x Radiant {:.2f}", radiantMult);
                if (std::abs(ruleMult - 1.0f) >= 0.001f) breakdown += std::format(" x Override {:.2f}", ruleMult);
                if (std::abs(pluginMult - 1.0f) >= 0.001f) breakdown += std::format(" x Plugin {:.2f}", pluginMult);

                XPManager::EnqueueGrant(points, "Quest", displayName, true, true, std::move(breakdown));
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        class ObjectiveStateSink final : public RE::BSTEventSink<RE::ObjectiveState::Event>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(
                const RE::ObjectiveState::Event* a_event,
                RE::BSTEventSource<RE::ObjectiveState::Event>*) override
            {
                if (!a_event || !a_event->objective || !a_event->objective->ownerQuest) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                const auto cfg = Settings::Snapshot();
                if (!cfg.quests.enabled || !cfg.quests.objectivesEnabled) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                auto isComplete = [&](RE::QUEST_OBJECTIVE_STATE a_state) noexcept {
                    if (cfg.quests.requireDisplayedObjective) {
                        return a_state == RE::QUEST_OBJECTIVE_STATE::kCompletedDisplayed;
                    }
                    return a_state == RE::QUEST_OBJECTIVE_STATE::kCompleted ||
                           a_state == RE::QUEST_OBJECTIVE_STATE::kCompletedDisplayed;
                };

                // CompleteAllObjectives calls SetState even when already completed, so require an incomplete -> complete transition (Ghidra 1.6.1170 decomp @ 0x1403c9240).
                if (isComplete(a_event->oldState) || !isComplete(a_event->newState)) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                RE::BGSQuestObjective* obj = a_event->objective;
                RE::TESQuest* quest = obj->ownerQuest;

                if (cfg.quests.honorNoStatsTrackingFlag &&
                    obj->flags.all(RE::QUEST_OBJECTIVE_FLAGS::kNoStatsTracking)) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                if (cfg.quests.filterUnnamedOrEmpty && obj->displayText.empty()) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                if (InGraceForConfig(cfg)) {
                    logger::info("Suppressed startup objective {} on quest 0x{:08X}.", obj->index, quest->GetFormID());
                    return RE::BSEventNotifyControl::kContinue;
                }

                const float pluginMult = Overrides::PluginMultiplier(quest);
                if (pluginMult <= 0.0f) return RE::BSEventNotifyControl::kContinue;

                float ruleMult = 1.0f;
                if (const auto rule = Overrides::LookupQuest(quest)) {
                    if (rule->baseXP && *rule->baseXP <= 0.0f) {
                        return RE::BSEventNotifyControl::kContinue;
                    }
                    ruleMult *= rule->mult;
                }

                const bool isMisc = quest->GetType() == RE::QUEST_DATA::Type::kMiscellaneous;
                const float baseXP = isMisc ? cfg.quests.miscObjectiveXP : cfg.quests.objectiveXP;
                const bool radiant = IsRepeatableRadiantQuest(quest);
                const float radiantMult = radiant ? cfg.quests.radiantQuestMult : 1.0f;
                const float points = baseXP * radiantMult * ruleMult * pluginMult;
                if (points <= 0.0f) return RE::BSEventNotifyControl::kContinue;

                if (!Serialization::MarkObjectiveRewarded(quest->GetFormID(), quest->currentInstanceID, obj->index)) {
                    logger::info(
                        "Skipped duplicate objective XP for quest 0x{:08X} instance {} index {}.",
                        quest->GetFormID(),
                        quest->currentInstanceID,
                        obj->index);
                    return RE::BSEventNotifyControl::kContinue;
                }

                const char* objFallback = isMisc ? "Miscellaneous Objective" : "Quest Objective";
                const std::string objText = obj->displayText.empty() ?
                                                std::string() :
                                                ResolveQuestDisplayText(quest, obj->displayText.c_str(), objFallback);

                const char* qName = quest->GetFullName();
                std::string label = (qName && qName[0] != '\0') ?
                                        ResolveQuestDisplayText(quest, qName, objText.empty() ? objFallback : objText) :
                                        (objText.empty() ? std::string(objFallback) : objText);

                std::string breakdown = objText.empty() ?
                                            std::format("Objective #{}: Base {:.1f}", obj->index, baseXP) :
                                            std::format("Objective #{} ({}): Base {:.1f}", obj->index, objText, baseXP);
                if (radiant) breakdown += std::format(" x Radiant {:.2f}", radiantMult);
                if (std::abs(ruleMult - 1.0f) >= 0.001f) breakdown += std::format(" x Override {:.2f}", ruleMult);
                if (std::abs(pluginMult - 1.0f) >= 0.001f) breakdown += std::format(" x Plugin {:.2f}", pluginMult);

                XPManager::EnqueueGrant(points, "Objective", std::move(label), true, true, std::move(breakdown));
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        QuestStatusSink g_questSink;
        ObjectiveStateSink g_objectiveSink;
    }

    void InstallQuestSinks()
    {
        if (auto* qs = RE::QuestStatus::GetEventSource()) {
            qs->AddEventSink(&g_questSink);
        }
        if (auto* os = RE::ObjectiveState::GetEventSource()) {
            os->AddEventSink(&g_objectiveSink);
        }
    }
}
