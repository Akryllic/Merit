#include "PCH.h"

#include "Console.h"
#include "Curve.h"
#include "Hooks.h"
#include "Menu.h"
#include "Overrides.h"
#include "Serialization.h"
#include "Settings.h"
#include "Sources.h"
#include "XPManager.h"
#include "logger.h"

namespace
{
    void OnCoSaveRevert()
    {
        XPManager::ResetTransientState();
        Sources::ResetSessionState();
    }

    void OnSKSEMessage(SKSE::MessagingInterface::Message* a_msg)
    {
        if (!a_msg) return;

        switch (a_msg->type) {
        case SKSE::MessagingInterface::kDataLoaded:
            Hooks::OnDataLoaded();
            Overrides::Load();
            Sources::InstallSinks();
            Console::Install();
            Menu::Register();
            break;

        case SKSE::MessagingInterface::kNewGame:
            Serialization::Reset();
            XPManager::ResetTransientState();
            Sources::OnNewGame();
            Curve::RefreshPlayerThreshold(false);
            Hooks::SyncSkillXPGMST();
            break;

        case SKSE::MessagingInterface::kPreLoadGame:
            XPManager::ResetTransientState();
            Sources::OnPreLoadGame();
            break;

        case SKSE::MessagingInterface::kPostLoadGame: {
            // SKSE passes the kPostLoadGame success flag as the pointer value itself, nullptr on failure (vinymayan/Trick-Death/src/plugin.cpp:99-102).
            if (!a_msg->data) {
                Sources::ResetSessionState();
                break;
            }
            Sources::OnPostLoadGame();
            const bool preserve = Settings::Snapshot().preserveProgressOnCurveChange;
            Curve::RefreshPlayerThreshold(preserve);
            Hooks::SyncSkillXPGMST();
            break;
        }

        default:
            break;
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    SetupLog();

    // Pass .log = false so CommonLib does not install its own default logger over ours (CommonLibSSE-NG/include/SKSE/API.h:26, CommonLibSSE-NG/src/SKSE/API.cpp:101,125).
    SKSE::Init(a_skse, { .log = false, .trampoline = true, .trampolineSize = 1024 });

    (void)Settings::Load();
    Serialization::Register(&OnCoSaveRevert);
    Hooks::Install();

    if (auto* messaging = SKSE::GetMessagingInterface()) {
        messaging->RegisterListener(&OnSKSEMessage);
    } else {
        logger::error("SKSE MessagingInterface unavailable.");
    }

    return true;
}
