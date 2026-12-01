#include "PCH.h"

#include "Console.h"
#include "Curve.h"
#include "Hooks.h"
#include "Menu.h"
#include "Settings.h"
#include "XPManager.h"
#include "logger.h"

namespace
{
    void OnSKSEMessage(SKSE::MessagingInterface::Message* a_msg)
    {
        if (!a_msg) return;

        switch (a_msg->type) {
        case SKSE::MessagingInterface::kDataLoaded:
            Hooks::OnDataLoaded();
            Console::Install();
            Menu::Register();
            break;

        case SKSE::MessagingInterface::kNewGame:
            XPManager::ResetTransientState();
            Curve::RefreshPlayerThreshold(false);
            Hooks::SyncSkillXPGMST();
            break;

        case SKSE::MessagingInterface::kPreLoadGame:
            XPManager::ResetTransientState();
            break;

        case SKSE::MessagingInterface::kPostLoadGame: {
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
    SKSE::Init(a_skse, { .log = false, .trampoline = true, .trampolineSize = 512 });

    (void)Settings::Load();
    Hooks::Install();

    if (auto* messaging = SKSE::GetMessagingInterface()) {
        messaging->RegisterListener(&OnSKSEMessage);
    } else {
        logger::error("SKSE MessagingInterface unavailable.");
    }

    return true;
}
