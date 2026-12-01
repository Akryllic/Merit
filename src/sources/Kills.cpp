#include "PCH.h"
#include "Sources.h"
#include "SourcesInternal.h"

#include "Overrides.h"
#include "Settings.h"
#include "XPManager.h"

namespace Sources
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        struct DamageLedgerEntry
        {
            float peakMaxHealth{ 1.0f };
            float playerDirectDamage{ 0.0f };
            float playerMinionDamage{ 0.0f };
            float followerDamage{ 0.0f };
            float environmentDamage{ 0.0f };
            double lastPlayerTeamHitSec{ -1000.0 };
            double lastTouchedSec{ 0.0 };
            bool hasPlayerTeamHit{ false };
            bool wasHostileBeforeDeath{ false };
            std::vector<RE::FormID> engagedFollowers;
        };

        const Clock::time_point g_processEpoch = Clock::now();
        std::mutex g_combatMutex;
        std::unordered_map<RE::FormID, DamageLedgerEntry> g_damageLedger;

        [[nodiscard]] double MonotonicSeconds() noexcept
        {
            return std::chrono::duration<double>(Clock::now() - g_processEpoch).count();
        }

        [[nodiscard]] bool IsNonHostileCritterRace(const RE::TESRace* a_race) noexcept
        {
            if (!a_race) return false;
            return (a_race->GetFormFlags() & RE::TESRace::RecordFlags::kCritter) != 0 ||
                   a_race->data.flags2.all(RE::RACE_DATA::Flag2::kNonHostile);
        }

        [[nodiscard]] bool HasActorOrRaceKeyword(
            const RE::Actor* a_actor,
            const RE::TESRace* a_race,
            const RE::BGSKeyword* a_kywd)
        {
            if (!a_kywd) return false;
            if (a_actor && a_actor->HasKeyword(a_kywd)) return true;
            if (a_race && a_race->HasKeyword(a_kywd)) return true;
            return false;
        }

        [[nodiscard]] float ComputeEffectiveMaxHealth(RE::Actor* a_actor)
        {
            if (!a_actor) return 1.0f;
            const float maxHP = a_actor->GetActorValueMax(RE::ActorValue::kHealth);
            if (std::isfinite(maxHP) && maxHP > 1.0f) {
                return maxHP;
            }
            auto* avo = a_actor->AsActorValueOwner();
            const float perm = avo ? avo->GetPermanentActorValue(RE::ActorValue::kHealth) : 1.0f;
            return (std::isfinite(perm) && perm > 1.0f) ? perm : 1.0f;
        }

        enum class AttackerRole
        {
            kOther = 0,
            kPlayerDirect,
            kPlayerMinion,
            kFollower
        };

        // Resolves player, player summons/reanimates, and follower teammates across up to 4 commanding-actor hops.
        [[nodiscard]] AttackerRole ClassifyAttacker(RE::Actor* a_source, RE::PlayerCharacter* a_player, RE::FormID& a_outFollowerID)
        {
            a_outFollowerID = 0;
            if (!a_source || !a_player) return AttackerRole::kOther;
            if (a_source == a_player) return AttackerRole::kPlayerDirect;
            if (a_source->IsSummonedByPlayer()) return AttackerRole::kPlayerMinion;

            RE::NiPointer<RE::Actor> curRef;
            RE::Actor* cur = a_source;
            for (int hop = 0; cur && hop < 4; ++hop) {
                auto commander = cur->GetCommandingActor();
                RE::Actor* cmd = commander.get();
                if (cmd == a_player) {
                    return AttackerRole::kPlayerMinion;
                }
                if (cur != a_player && cur->IsPlayerTeammate() && !cur->IsSummoned() && !cur->IsCommandedActor()) {
                    a_outFollowerID = cur->GetFormID();
                    return AttackerRole::kFollower;
                }
                if (cmd && cmd != a_player && cmd->IsPlayerTeammate() && !cmd->IsSummoned() && !cmd->IsCommandedActor()) {
                    a_outFollowerID = cmd->GetFormID();
                    return AttackerRole::kFollower;
                }
                curRef = std::move(commander);
                cur = curRef.get();
            }
            return AttackerRole::kOther;
        }

        void PruneStaleDamageEntriesLocked(double a_nowSec)
        {
            if (g_damageLedger.size() < 256) return;
            for (auto it = g_damageLedger.begin(); it != g_damageLedger.end();) {
                if ((a_nowSec - it->second.lastTouchedSec) > 300.0) {
                    it = g_damageLedger.erase(it);
                } else {
                    ++it;
                }
            }
        }

        [[nodiscard]] bool IsBossActor(RE::Actor* a_victim)
        {
            const auto& forms = Detail::Forms();
            if (!a_victim || !forms.bossRefType) return false;
            if (const auto* extra = a_victim->extraList.GetByType<RE::ExtraLocationRefType>()) {
                if (extra->locRefType == forms.bossRefType) {
                    return true;
                }
            }

            const RE::FormID victimID = a_victim->GetFormID();
            auto checkLoc = [&](const RE::BGSLocation* a_loc) {
                if (!a_loc) return false;
                for (const auto& entry : a_loc->specialRefs) {
                    if (entry.type == forms.bossRefType && entry.refData.refID == victimID) {
                        return true;
                    }
                }
                return false;
            };

            return checkLoc(a_victim->GetActorRuntimeData().editorLocation) || checkLoc(a_victim->GetCurrentLocation());
        }

        struct ArchetypeEval
        {
            const char* label{ "Creature" };
            float baseXP{ 18.0f };
        };

        [[nodiscard]] ArchetypeEval ClassifyKillArchetype(const Settings::KillBaseXPSettings& a_cfg, const RE::Actor* a_victim, const RE::TESRace* a_race)
        {
            const auto& forms = Detail::Forms();
            if (HasActorOrRaceKeyword(a_victim, a_race, forms.actorDragon) ||
                (a_race && a_race == forms.spectralDragonRace)) {
                return { "Dragon", a_cfg.dragon };
            }
            if (a_race && (a_race == forms.dragonPriestRace || a_race == forms.acolyteDragonPriestRace)) {
                return { "Dragon Priest", a_cfg.dragonPriest };
            }
            if (HasActorOrRaceKeyword(a_victim, a_race, forms.actorGiant) ||
                (a_race && (a_race == forms.giantRace || a_race == forms.whiterunGiantRace ||
                            a_race == forms.frostGiantRace || a_race == forms.lurkerRace))) {
                return { "Giant", a_cfg.giant };
            }
            if (HasActorOrRaceKeyword(a_victim, a_race, forms.actorDaedra)) {
                return { "Daedra", a_cfg.daedra };
            }
            if (HasActorOrRaceKeyword(a_victim, a_race, forms.actorDwarven)) {
                return { "Automaton", a_cfg.dwarvenAutomaton };
            }
            if (HasActorOrRaceKeyword(a_victim, a_race, forms.actorVampire)) {
                return { "Vampire", a_cfg.vampire };
            }
            if (HasActorOrRaceKeyword(a_victim, a_race, forms.actorUndead) ||
                HasActorOrRaceKeyword(a_victim, a_race, forms.actorGhost) ||
                (a_victim && a_victim->CalculateCachedOwnerIsUndead())) {
                return { "Undead", a_cfg.undead };
            }
            if (IsNonHostileCritterRace(a_race)) {
                return { "Critter", a_cfg.critter };
            }
            if (HasActorOrRaceKeyword(a_victim, a_race, forms.actorNPC)) {
                return { "Humanoid", a_cfg.humanoid };
            }
            return { "Beast", a_cfg.beast };
        }

        [[nodiscard]] std::size_t CountEngagedFollowers(
            RE::PlayerCharacter* a_player,
            RE::Actor* a_victim,
            float a_engageRadius,
            const std::vector<RE::FormID>& a_recordedAttackers)
        {
            std::vector<RE::FormID> counted = a_recordedAttackers;
            auto addUnique = [&](RE::FormID a_id) {
                if (a_id == 0) return;
                if (std::find(counted.begin(), counted.end(), a_id) == counted.end()) {
                    counted.push_back(a_id);
                }
            };

            auto* pl = RE::ProcessLists::GetSingleton();
            if (!pl || !a_player || !a_victim) return counted.size();

            const float radiusSq = a_engageRadius * a_engageRadius;
            const RE::NiPoint3 victimPos = a_victim->GetPosition();
            const RE::NiPoint3 playerPos = a_player->GetPosition();

            for (auto& handle : pl->highActorHandles) {
                auto actorPtr = handle.get();
                RE::Actor* ally = actorPtr.get();
                if (!ally || ally == a_player || ally == a_victim || ally->IsDead(false)) continue;
                if (!ally->IsPlayerTeammate()) continue;
                if (ally->IsSummoned() || ally->IsCommandedActor() || ally->IsAMount()) continue;

                const RE::TESRace* allyRace = ally->GetRace();
                if (IsNonHostileCritterRace(allyRace)) continue;

                const RE::NiPoint3 pos = ally->GetPosition();
                const bool nearFight = pos.GetSquaredDistance(victimPos) <= radiusSq ||
                                       pos.GetSquaredDistance(playerPos) <= radiusSq;
                if (!nearFight) continue;

                const auto* state = ally->AsActorState();
                if (ally->IsInCombat() || (state && state->IsWeaponDrawn())) {
                    addUnique(ally->GetFormID());
                }
            }

            return counted.size();
        }

        class HitEventSink final : public RE::BSTEventSink<RE::TESHitEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(
                const RE::TESHitEvent* a_event,
                RE::BSTEventSource<RE::TESHitEvent>*) override
            {
                if (!a_event || !a_event->target || !a_event->cause) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                RE::Actor* victim = a_event->target->As<RE::Actor>();
                RE::Actor* attacker = a_event->cause->As<RE::Actor>();
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!victim || !attacker || !player || victim == player) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                RE::FormID followerID = 0;
                const AttackerRole role = ClassifyAttacker(attacker, player, followerID);
                if (role != AttackerRole::kPlayerDirect && role != AttackerRole::kPlayerMinion) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                const double nowSec = MonotonicSeconds();
                const float maxHP = ComputeEffectiveMaxHealth(victim);
                const bool hostileNow = victim->IsHostileToActor(player) ||
                                        (victim->IsInCombat() && !IsNonHostileCritterRace(victim->GetRace()));

                const std::lock_guard<std::mutex> lock(g_combatMutex);
                PruneStaleDamageEntriesLocked(nowSec);
                auto& entry = g_damageLedger[victim->GetFormID()];
                entry.peakMaxHealth = std::max(entry.peakMaxHealth, maxHP);
                entry.lastPlayerTeamHitSec = nowSec;
                entry.lastTouchedSec = nowSec;
                entry.hasPlayerTeamHit = true;
                if (hostileNow) {
                    entry.wasHostileBeforeDeath = true;
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        class DeathEventSink final : public RE::BSTEventSink<RE::TESDeathEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(
                const RE::TESDeathEvent* a_event,
                RE::BSTEventSource<RE::TESDeathEvent>*) override
            {
                if (a_event && a_event->dead && a_event->actorDying) {
                    const std::lock_guard<std::mutex> lock(g_combatMutex);
                    g_damageLedger.erase(a_event->actorDying->GetFormID());
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        class ActorKillSink final : public RE::BSTEventSink<RE::ActorKill::Event>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(
                const RE::ActorKill::Event* a_event,
                RE::BSTEventSource<RE::ActorKill::Event>*) override
            {
                if (!a_event || !a_event->victim) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                auto* player = RE::PlayerCharacter::GetSingleton();
                RE::Actor* victim = a_event->victim;
                if (!player || victim == player) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                const double nowSec = MonotonicSeconds();
                DamageLedgerEntry ledger{};
                {
                    const std::lock_guard<std::mutex> lock(g_combatMutex);
                    const auto it = g_damageLedger.find(victim->GetFormID());
                    if (it != g_damageLedger.end()) {
                        ledger = std::move(it->second);
                        g_damageLedger.erase(it);
                    }
                }

                const auto cfg = Settings::Snapshot();
                if (!cfg.kills.enabled || Detail::InGraceForConfig(cfg)) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                // KillImpl fires ActorKill::Event before clearing summon/command state at +0x10e1, so IsSummoned and IsCommandedActor are still intact (Ghidra 1.6.1170 decomp @ 0x140697d56-0x1406983b1).
                if (!cfg.kills.killSummonedOrReanimatedXP &&
                    (victim->IsSummoned() || victim->IsCommandedActor())) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                RE::TESRace* race = victim->GetRace();
                if (cfg.kills.hostileOnly) {
                    // KillImpl sets kMurderAlarm at +0x86e before firing ActorKill::Event when killing an unprovoked crime-faction NPC (Ghidra 1.5.97 decomp @ 0x14060439e).
                    if (victim->IsPlayerTeammate() ||
                        victim->IsGuard() ||
                        victim->GetActorRuntimeData().boolBits.all(RE::Actor::BOOL_BITS::kMurderAlarm)) {
                        return RE::BSEventNotifyControl::kContinue;
                    }
                    const bool hostile = !IsNonHostileCritterRace(race) &&
                                         (victim->IsHostileToActor(player) || ledger.wasHostileBeforeDeath);
                    if (!hostile) {
                        return RE::BSEventNotifyControl::kContinue;
                    }
                }

                const float effectiveMaxHP = std::max(ledger.peakMaxHealth, ComputeEffectiveMaxHealth(victim));

                // Paired killmoves invoke KillImpl before zeroing health, leaving player->IsInKillMove() set while victim health is still positive.
                if (a_event->killer == player && player->IsInKillMove()) {
                    if (auto* avo = victim->AsActorValueOwner()) {
                        const float remHP = std::max(0.0f, avo->GetActorValue(RE::ActorValue::kHealth));
                        ledger.playerDirectDamage += remHP;
                    }
                }

                const bool recentTag =
                    ledger.hasPlayerTeamHit &&
                    (nowSec - ledger.lastPlayerTeamHitSec) <= static_cast<double>(cfg.kills.environmentalTagWindow);

                const float envBonus =
                    (recentTag && (a_event->killer == nullptr || a_event->killer == player)) ?
                        ledger.environmentDamage :
                        0.0f;

                const float creditedDamage =
                    ledger.playerDirectDamage +
                    (cfg.kills.countMinionDamage ? ledger.playerMinionDamage : 0.0f) +
                    (cfg.kills.countFollowerDamage ? ledger.followerDamage : 0.0f) +
                    envBonus;
                const float damageShare = creditedDamage / std::max(1.0f, effectiveMaxHP);

                if ((damageShare + 0.0001f) < cfg.kills.damageThreshold) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                RE::TESNPC* npcBase = victim->GetActorBase();
                RE::TESNPC* tplBase = victim->GetTemplateBase();
                const RE::TESForm* pluginOwner = npcBase ? static_cast<const RE::TESForm*>(npcBase) : static_cast<const RE::TESForm*>(victim);
                const float pluginMult = Overrides::PluginMultiplier(pluginOwner);
                if (pluginMult <= 0.0f) return RE::BSEventNotifyControl::kContinue;

                const auto arch = ClassifyKillArchetype(cfg.kills.baseXP, victim, race);
                float baseXP = arch.baseXP;
                float overrideMult = 1.0f;
                bool explicitActorOrRaceBase = false;

                if (const auto rRule = Overrides::LookupRace(race)) {
                    if (rRule->baseXP) {
                        baseXP = *rRule->baseXP;
                        explicitActorOrRaceBase = true;
                    }
                    overrideMult *= rRule->mult;
                }

                auto actorRule = Overrides::LookupActor(npcBase);
                if (!actorRule && tplBase && tplBase != npcBase) {
                    actorRule = Overrides::LookupActor(tplBase);
                }
                if (actorRule) {
                    if (actorRule->baseXP) {
                        baseXP = *actorRule->baseXP;
                        explicitActorOrRaceBase = true;
                    }
                    overrideMult *= actorRule->mult;
                }

                // VisitFactions iterates base factions then ExtraFactionChanges without deduplication, so let runtime changes overwrite base ranks (CommonLibSSE-NG/src/RE/A/Actor.cpp:1525-1546).
                std::vector<std::pair<RE::TESFaction*, std::int8_t>> effectiveFactions;
                victim->VisitFactions([&](RE::TESFaction* a_faction, std::int8_t a_rank) {
                    if (!a_faction) return false;
                    for (auto& [fac, rank] : effectiveFactions) {
                        if (fac == a_faction) {
                            rank = a_rank;
                            return false;
                        }
                    }
                    effectiveFactions.emplace_back(a_faction, a_rank);
                    return false;
                });

                for (const auto& [fac, rank] : effectiveFactions) {
                    if (rank < 0) continue;
                    if (const auto fRule = Overrides::LookupFaction(fac)) {
                        if (fRule->baseXP && !explicitActorOrRaceBase) {
                            baseXP = *fRule->baseXP;
                        }
                        overrideMult *= fRule->mult;
                    }
                }

                if (baseXP <= 0.0f || overrideMult <= 0.0f) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                const std::uint16_t enemyLv = std::max<std::uint16_t>(1, victim->GetLevel());
                const std::uint16_t playerLv = std::max<std::uint16_t>(1, player->GetLevel());
                const float levelRatio = static_cast<float>(enemyLv) / static_cast<float>(playerLv);
                const float levelMult = std::clamp(
                    std::pow(levelRatio, cfg.kills.levelFactor),
                    cfg.kills.minLevelMult,
                    cfg.kills.maxLevelMult);

                const bool isBoss = IsBossActor(victim);
                const bool isUnique = !isBoss && npcBase && npcBase->IsUnique();
                const float tierMult = isBoss ? cfg.kills.bossMult : (isUnique ? cfg.kills.uniqueMult : 1.0f);

                float partyMult = 1.0f;
                std::size_t engagedCount = 0;
                if (cfg.kills.partySplitEnabled && cfg.kills.perFollowerPenalty > 0.0f) {
                    engagedCount = CountEngagedFollowers(
                        player,
                        victim,
                        cfg.kills.partyEngageRadius,
                        ledger.engagedFollowers);
                    if (engagedCount > 0) {
                        partyMult = std::max(
                            cfg.kills.minPartyMult,
                            1.0f - static_cast<float>(engagedCount) * cfg.kills.perFollowerPenalty);
                    }
                }

                const float points = baseXP * levelMult * tierMult * partyMult * overrideMult * pluginMult;
                if (points <= 0.0f) return RE::BSEventNotifyControl::kContinue;

                const char* rawName = victim->GetDisplayFullName();
                if (!rawName || rawName[0] == '\0') {
                    rawName = victim->GetName();
                }
                const std::string victimName = (rawName && rawName[0] != '\0') ? std::string(rawName) : std::string(arch.label);

                std::string breakdown = std::format(
                    "{} (Lv {}, {}): Base {:.1f} x LvGap {:.2f}",
                    victimName,
                    enemyLv,
                    arch.label,
                    baseXP,
                    levelMult);
                if (isBoss) {
                    breakdown += std::format(" x Boss {:.2f}", tierMult);
                } else if (isUnique) {
                    breakdown += std::format(" x Unique {:.2f}", tierMult);
                }
                if (engagedCount > 0) {
                    breakdown += std::format(" x Party({}) {:.2f}", engagedCount, partyMult);
                }
                if (std::abs(overrideMult - 1.0f) >= 0.001f) {
                    breakdown += std::format(" x Override {:.2f}", overrideMult);
                }
                if (std::abs(pluginMult - 1.0f) >= 0.001f) {
                    breakdown += std::format(" x Plugin {:.2f}", pluginMult);
                }

                XPManager::EnqueueGrant(points, "Combat", victimName, true, true, std::move(breakdown));
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        HitEventSink g_hitSink;
        DeathEventSink g_deathSink;
        ActorKillSink g_killSink;
    }

    namespace Detail
    {
        void ClearCombatState()
        {
            const std::lock_guard<std::mutex> lock(g_combatMutex);
            g_damageLedger.clear();
        }

        void InstallKillSinks()
        {
            if (auto* ak = RE::ActorKill::GetEventSource()) {
                ak->AddEventSink(&g_killSink);
            }
            if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
                holder->AddEventSink<RE::TESHitEvent>(&g_hitSink);
                holder->AddEventSink<RE::TESDeathEvent>(&g_deathSink);
            }
        }
    }

    void OnActorHealthDamage(
        RE::Actor* a_victim,
        RE::ACTOR_VALUE_MODIFIER a_mod,
        RE::ActorValue a_av,
        float a_delta,
        RE::Actor* a_source)
    {
        if (!a_victim || a_mod != RE::ACTOR_VALUE_MODIFIER::kDamage || a_av != RE::ActorValue::kHealth) {
            return;
        }
        if (!std::isfinite(a_delta) || a_delta >= 0.0f) {
            return;
        }

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || a_victim == player) {
            return;
        }

        RE::FormID followerID = 0;
        const bool isEnvironment = (a_source == nullptr);
        const AttackerRole role = isEnvironment ? AttackerRole::kOther : ClassifyAttacker(a_source, player, followerID);
        if (!isEnvironment && role == AttackerRole::kOther) {
            return;
        }

        auto* avo = a_victim->AsActorValueOwner();
        const float hpBefore = avo ? std::max(0.0f, avo->GetActorValue(RE::ActorValue::kHealth)) : 0.0f;
        const float effectiveDmg = std::min(-a_delta, hpBefore);
        const float maxHP = ComputeEffectiveMaxHealth(a_victim);
        const bool hostileNow = a_victim->IsHostileToActor(player) ||
                                (a_victim->IsInCombat() && !IsNonHostileCritterRace(a_victim->GetRace()));
        const double nowSec = MonotonicSeconds();

        // Actor::DoDamage can run on task worker threads, so guard the ledger and touch no UI state here (Ghidra 1.6.1170 decomp @ 0x140666e76).
        const std::lock_guard<std::mutex> lock(g_combatMutex);
        if (isEnvironment) {
            const auto it = g_damageLedger.find(a_victim->GetFormID());
            if (it != g_damageLedger.end() && it->second.hasPlayerTeamHit) {
                it->second.peakMaxHealth = std::max(it->second.peakMaxHealth, maxHP);
                it->second.environmentDamage += effectiveDmg;
                it->second.lastTouchedSec = nowSec;
            }
            return;
        }

        PruneStaleDamageEntriesLocked(nowSec);
        auto& entry = g_damageLedger[a_victim->GetFormID()];
        entry.peakMaxHealth = std::max(entry.peakMaxHealth, maxHP);
        entry.lastTouchedSec = nowSec;
        if (hostileNow) {
            entry.wasHostileBeforeDeath = true;
        }

        switch (role) {
        case AttackerRole::kPlayerDirect:
            entry.playerDirectDamage += effectiveDmg;
            entry.lastPlayerTeamHitSec = nowSec;
            entry.hasPlayerTeamHit = true;
            break;

        case AttackerRole::kPlayerMinion:
            entry.playerMinionDamage += effectiveDmg;
            entry.lastPlayerTeamHitSec = nowSec;
            entry.hasPlayerTeamHit = true;
            break;

        case AttackerRole::kFollower:
            entry.followerDamage += effectiveDmg;
            if (followerID != 0) {
                if (std::find(entry.engagedFollowers.begin(), entry.engagedFollowers.end(), followerID) == entry.engagedFollowers.end()) {
                    entry.engagedFollowers.push_back(followerID);
                }
            }
            break;

        default:
            break;
        }
    }
}
