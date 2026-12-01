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
        struct ActiveClearScope
        {
            RE::BGSLocation* loc{ nullptr };
            bool wasEverCleared{ false };
            ActiveClearScope* prev{ nullptr };
        };

        struct ClearScopeGuard
        {
            ActiveClearScope scope;
            ActiveClearScope*& slot;

            ClearScopeGuard(ActiveClearScope*& a_slot, RE::BGSLocation* a_loc, bool a_wasEverCleared) noexcept :
                scope{ a_loc, a_wasEverCleared, a_slot },
                slot(a_slot)
            {
                slot = &scope;
            }

            ~ClearScopeGuard()
            {
                slot = scope.prev;
            }
        };

        thread_local ActiveClearScope* t_clearScope{ nullptr };

        // Matches the discovered MapMarkerData* back to its placed marker reference or owning BGSLocation so plugin rules follow the marker, not the Hold (CommonLibSSE-NG/include/RE/P/PlayerCharacter.h:838).
        [[nodiscard]] float ResolveDiscoveryPluginMultiplier(const RE::LocationDiscovery::Event* a_event, RE::PlayerCharacter* a_player)
        {
            if (!a_event || !a_event->mapMarkerData) return 1.0f;

            RE::TESObjectREFR* markerRef = nullptr;
            if (a_player) {
                for (auto& handle : a_player->GetPlayerRuntimeData().currentMapMarkers) {
                    auto candidate = handle.get();
                    if (!candidate) continue;
                    if (const auto* ex = candidate->extraList.GetByType<RE::ExtraMapMarker>();
                        ex && ex->mapData == a_event->mapMarkerData) {
                        markerRef = candidate.get();
                        break;
                    }
                }
            }

            if (auto* dh = RE::TESDataHandler::GetSingleton()) {
                for (RE::BGSLocation* loc : dh->GetFormArray<RE::BGSLocation>()) {
                    if (!loc) continue;
                    auto ref = loc->worldLocMarker.get();
                    if (!ref) continue;
                    if (ref.get() == markerRef) {
                        const float locMult = Overrides::PluginMultiplier(loc);
                        if (std::abs(locMult - 1.0f) >= 0.0001f || !markerRef) {
                            return locMult;
                        }
                        return Overrides::PluginMultiplier(markerRef);
                    }
                    if (!markerRef) {
                        if (const auto* ex = ref->extraList.GetByType<RE::ExtraMapMarker>();
                            ex && ex->mapData == a_event->mapMarkerData) {
                            const float locMult = Overrides::PluginMultiplier(loc);
                            if (std::abs(locMult - 1.0f) >= 0.0001f) {
                                return locMult;
                            }
                            return Overrides::PluginMultiplier(ref.get());
                        }
                    }
                }
            }

            if (markerRef) {
                return Overrides::PluginMultiplier(markerRef);
            }

            if (a_event->worldspaceID && a_event->worldspaceID[0] != '\0') {
                if (const auto* ws = RE::TESForm::LookupByEditorID<RE::TESWorldSpace>(a_event->worldspaceID)) {
                    return Overrides::PluginMultiplier(ws);
                }
            }
            if (a_player) {
                if (const auto* ws = a_player->GetWorldspace()) {
                    return Overrides::PluginMultiplier(ws);
                }
            }
            return 1.0f;
        }

        struct DiscoveryEval
        {
            const char* category{ "Location" };
            float xp{ 0.0f };
        };

        [[nodiscard]] DiscoveryEval EvaluateDiscoveryMarker(const Settings::DiscoverySettings& a_cfg, RE::MARKER_TYPE a_type) noexcept
        {
            switch (a_type) {
            case RE::MARKER_TYPE::kCity:
            case RE::MARKER_TYPE::kRiftenCapitol:
            case RE::MARKER_TYPE::kWindhelmCapitol:
            case RE::MARKER_TYPE::kWhiterunCapitol:
            case RE::MARKER_TYPE::kSolitudeCapitol:
            case RE::MARKER_TYPE::kMarkarthCapitol:
            case RE::MARKER_TYPE::kWinterholdCapitol:
            case RE::MARKER_TYPE::kMorthalCapitol:
            case RE::MARKER_TYPE::kFalkreathCapitol:
            case RE::MARKER_TYPE::kDawnstarCapitol:
                return { "City", a_cfg.cityXP };

            case RE::MARKER_TYPE::kTown:
            case RE::MARKER_TYPE::kDLC02RavenRock:
                return { "Town", a_cfg.townXP };

            case RE::MARKER_TYPE::kSettlement:
            case RE::MARKER_TYPE::kDLC02TelvanniTower:
                return { "Settlement", a_cfg.settlementXP };

            case RE::MARKER_TYPE::kCave:
                return { "Cave", a_cfg.caveXP };

            case RE::MARKER_TYPE::kCamp:
            case RE::MARKER_TYPE::kImperialCamp:
            case RE::MARKER_TYPE::kStormcloakCamp:
                return { "Camp", a_cfg.campXP };

            case RE::MARKER_TYPE::kFort:
            case RE::MARKER_TYPE::kImperialTower:
            case RE::MARKER_TYPE::kRiftenCastle:
            case RE::MARKER_TYPE::kWindhelmCastle:
            case RE::MARKER_TYPE::kWhiterunCastle:
            case RE::MARKER_TYPE::kSolitudeCastle:
            case RE::MARKER_TYPE::kMarkarthCastle:
            case RE::MARKER_TYPE::kWinterholdCastle:
            case RE::MARKER_TYPE::kMorthalCastle:
            case RE::MARKER_TYPE::kFalkreathCastle:
            case RE::MARKER_TYPE::kDawnstarCastle:
            case RE::MARKER_TYPE::kDLC02CastleKarstaag:
                return { "Fort", a_cfg.fortXP };

            case RE::MARKER_TYPE::kNordicRuin:
            case RE::MARKER_TYPE::kNordicTower:
            case RE::MARKER_TYPE::kNordicDwelling:
            case RE::MARKER_TYPE::kDLC02MiraakTemple:
                return { "Nordic Ruin", a_cfg.nordicRuinXP };

            case RE::MARKER_TYPE::kDwemerRuin:
                return { "Dwemer Ruin", a_cfg.dwemerRuinXP };

            case RE::MARKER_TYPE::kDragonLair:
                return { "Dragon Lair", a_cfg.dragonLairXP };

            case RE::MARKER_TYPE::kDoomstone:
            case RE::MARKER_TYPE::kDLC02StandingStone:
                return { "Standing Stone", a_cfg.doomstoneXP };

            case RE::MARKER_TYPE::kShrine:
            case RE::MARKER_TYPE::kAltar:
                return { "Shrine", a_cfg.shrineXP };

            case RE::MARKER_TYPE::kOrcStronghold:
                return { "Orc Stronghold", a_cfg.orcStrongholdXP };

            case RE::MARKER_TYPE::kGiantCamp:
                return { "Giant Camp", a_cfg.giantCampXP };

            case RE::MARKER_TYPE::kGrove:
                return { "Grove", a_cfg.groveXP };

            case RE::MARKER_TYPE::kLandmark:
            case RE::MARKER_TYPE::kRock:
            case RE::MARKER_TYPE::kPass:
            case RE::MARKER_TYPE::kClearing:
                return { "Landmark", a_cfg.landmarkXP };

            default:
                return { "Location", a_cfg.defaultXP };
            }
        }

        [[nodiscard]] RE::MARKER_TYPE ResolveLocationMarkerType(const RE::BGSLocation* a_loc)
        {
            int depth = 0;
            for (const RE::BGSLocation* cur = a_loc; cur && depth < 8; cur = cur->parentLoc, ++depth) {
                auto markerRef = cur->worldLocMarker.get();
                if (!markerRef) continue;
                if (const auto* extra = markerRef->extraList.GetByType<RE::ExtraMapMarker>(); extra && extra->mapData) {
                    const auto t = extra->mapData->type.get();
                    if (t != RE::MARKER_TYPE::kNone) {
                        return t;
                    }
                }
            }
            return RE::MARKER_TYPE::kNone;
        }

        struct ClearingEval
        {
            const char* category{ "Dungeon" };
            float xp{ 0.0f };
        };

        [[nodiscard]] ClearingEval EvaluateLocationClearing(const Settings::ClearingSettings& a_cfg, const RE::BGSLocation* a_loc)
        {
            const RE::MARKER_TYPE marker = ResolveLocationMarkerType(a_loc);
            switch (marker) {
            case RE::MARKER_TYPE::kCave:
                return { "Cave", a_cfg.caveXP };
            case RE::MARKER_TYPE::kCamp:
            case RE::MARKER_TYPE::kImperialCamp:
            case RE::MARKER_TYPE::kStormcloakCamp:
                return { "Camp", a_cfg.campXP };
            case RE::MARKER_TYPE::kFort:
            case RE::MARKER_TYPE::kImperialTower:
            case RE::MARKER_TYPE::kDLC02CastleKarstaag:
                return { "Fort", a_cfg.fortXP };
            case RE::MARKER_TYPE::kNordicRuin:
            case RE::MARKER_TYPE::kNordicTower:
            case RE::MARKER_TYPE::kDLC02MiraakTemple:
                return { "Nordic Ruin", a_cfg.nordicRuinXP };
            case RE::MARKER_TYPE::kDwemerRuin:
                return { "Dwemer Ruin", a_cfg.dwemerRuinXP };
            case RE::MARKER_TYPE::kDragonLair:
                return { "Dragon Lair", a_cfg.dragonLairXP };
            case RE::MARKER_TYPE::kShrine:
            case RE::MARKER_TYPE::kAltar:
                return { "Shrine", a_cfg.shrineXP };
            case RE::MARKER_TYPE::kOrcStronghold:
                return { "Orc Stronghold", a_cfg.orcStrongholdXP };
            case RE::MARKER_TYPE::kGiantCamp:
                return { "Giant Camp", a_cfg.giantCampXP };
            default:
                break;
            }

            const auto& forms = Detail::Forms();
            if (a_loc) {
                if (forms.locDwemer && a_loc->HasKeyword(forms.locDwemer)) return { "Dwemer Ruin", a_cfg.dwemerRuinXP };
                if (forms.locDragonLair && a_loc->HasKeyword(forms.locDragonLair)) return { "Dragon Lair", a_cfg.dragonLairXP };
                if (forms.locDraugrCrypt && a_loc->HasKeyword(forms.locDraugrCrypt)) return { "Nordic Ruin", a_cfg.nordicRuinXP };
                if (forms.locMilitaryFort && a_loc->HasKeyword(forms.locMilitaryFort)) return { "Fort", a_cfg.fortXP };
                if (forms.locOrcStronghold && a_loc->HasKeyword(forms.locOrcStronghold)) return { "Orc Stronghold", a_cfg.orcStrongholdXP };
                if (forms.locGiantCamp && a_loc->HasKeyword(forms.locGiantCamp)) return { "Giant Camp", a_cfg.giantCampXP };
                if (forms.locBanditCamp && a_loc->HasKeyword(forms.locBanditCamp)) return { "Camp", a_cfg.campXP };
            }
            return { "Dungeon", a_cfg.defaultXP };
        }

        void AwardLocationClear(RE::BGSLocation* a_loc, bool a_wasEverCleared, std::string_view a_trigger)
        {
            if (!a_loc) return;
            const auto cfg = Settings::Snapshot();
            if (!cfg.exploration.clearingEnabled) return;

            const char* locName = a_loc->GetFullName();
            if (!locName || locName[0] == '\0') {
                return;
            }

            if (Detail::InGraceForConfig(cfg)) {
                logger::info("Suppressed startup location clear '{}' (0x{:08X}).", locName, a_loc->GetFormID());
                return;
            }

            const float pluginMult = Overrides::PluginMultiplier(a_loc);
            if (pluginMult <= 0.0f) {
                logger::info("Suppressed location clear '{}' via plugin blacklist.", locName);
                return;
            }

            const auto eval = EvaluateLocationClearing(cfg.exploration.clearing, a_loc);
            const float repeatMult = a_wasEverCleared ? cfg.exploration.repeatClearMult : 1.0f;
            const float points = eval.xp * repeatMult * pluginMult;
            if (points <= 0.0f) return;

            std::string breakdown = std::format("{} ({}): Base {:.1f}", locName, eval.category, eval.xp);
            if (a_wasEverCleared) {
                breakdown += std::format(" x Repeat {:.2f}", repeatMult);
            }
            if (std::abs(pluginMult - 1.0f) >= 0.001f) {
                breakdown += std::format(" x Plugin {:.2f}", pluginMult);
            }

            logger::info(
                "Location cleared via {}: '{}' (0x{:08X}, category={}, repeat={}) -> raw {:.2f} XP.",
                a_trigger,
                locName,
                a_loc->GetFormID(),
                eval.category,
                a_wasEverCleared,
                points);

            XPManager::EnqueueGrant(
                points,
                "Clear",
                std::format("{} Cleared", locName),
                true,
                true,
                std::move(breakdown));
        }

        class LocationDiscoverySink final : public RE::BSTEventSink<RE::LocationDiscovery::Event>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(
                const RE::LocationDiscovery::Event* a_event,
                RE::BSTEventSource<RE::LocationDiscovery::Event>*) override
            {
                if (!a_event || !a_event->mapMarkerData) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                const auto cfg = Settings::Snapshot();
                if (!cfg.exploration.discoveryEnabled) return RE::BSEventNotifyControl::kContinue;

                const char* markerName = a_event->mapMarkerData->locationName.GetFullName();
                if (!markerName || markerName[0] == '\0') {
                    return RE::BSEventNotifyControl::kContinue;
                }

                if (Detail::InGraceForConfig(cfg)) {
                    logger::info("Suppressed startup map discovery '{}'.", markerName);
                    return RE::BSEventNotifyControl::kContinue;
                }

                const float pluginMult = ResolveDiscoveryPluginMultiplier(a_event, RE::PlayerCharacter::GetSingleton());
                if (pluginMult <= 0.0f) return RE::BSEventNotifyControl::kContinue;

                const auto eval = EvaluateDiscoveryMarker(cfg.exploration.discovery, a_event->mapMarkerData->type.get());
                const float points = eval.xp * pluginMult;
                if (points <= 0.0f) return RE::BSEventNotifyControl::kContinue;

                std::string breakdown = std::format("{} ({}): Base {:.1f}", markerName, eval.category, eval.xp);
                if (std::abs(pluginMult - 1.0f) >= 0.001f) {
                    breakdown += std::format(" x Plugin {:.2f}", pluginMult);
                }

                XPManager::EnqueueGrant(
                    points,
                    "Discovery",
                    std::format("{} Discovered", markerName),
                    true,
                    true,
                    std::move(breakdown));
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        class LocationClearedSink final : public RE::BSTEventSink<RE::LocationCleared::Event>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(
                const RE::LocationCleared::Event*,
                RE::BSTEventSource<RE::LocationCleared::Event>*) override
            {
                RE::BGSLocation* loc = t_clearScope ? t_clearScope->loc : nullptr;
                const bool wasEverCleared = t_clearScope ? t_clearScope->wasEverCleared : false;

                if (!loc) {
                    if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                        loc = player->GetCurrentLocation();
                    }
                }

                if (loc) {
                    AwardLocationClear(loc, wasEverCleared, "CheckCleared");
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        LocationDiscoverySink g_discoverySink;
        LocationClearedSink g_clearedSink;
    }

    namespace Detail
    {
        void InstallExplorationSinks()
        {
            if (auto* ld = RE::LocationDiscovery::GetEventSource()) {
                ld->AddEventSink(&g_discoverySink);
            }
            if (auto* lc = RE::LocationCleared::GetEventSource()) {
                lc->AddEventSink(&g_clearedSink);
            }
        }
    }

    bool WrapCheckCleared(
        RE::BGSLocation* a_loc,
        std::uint32_t a_arg2,
        bool a_arg3,
        bool (*a_orig)(RE::BGSLocation*, std::uint32_t, bool))
    {
        if (!a_loc) {
            return a_orig(a_loc, a_arg2, a_arg3);
        }

        // Inside CheckCleared, LocationCleared::Event fires before everCleared (+0xED) is set to 1 (Ghidra 1.6.1170 decomp @ 0x1402953a3-0x1402953b3).
        const ClearScopeGuard guard(t_clearScope, a_loc, a_loc->everCleared);
        return a_orig(a_loc, a_arg2, a_arg3);
    }

    void WrapSetCleared(
        RE::BGSLocation* a_loc,
        bool a_cleared,
        void (*a_orig)(RE::BGSLocation*, bool))
    {
        const bool wasCleared = a_loc ? a_loc->cleared : false;
        const bool wasEverCleared = a_loc ? a_loc->everCleared : false;
        a_orig(a_loc, a_cleared);

        if (a_loc && a_cleared && !wasCleared) {
            AwardLocationClear(a_loc, wasEverCleared, "SetCleared");
        }
    }
}
