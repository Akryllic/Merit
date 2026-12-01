#pragma once

namespace Notify
{
    // CommonLibSSE-NG dropped RE::DebugNotification, so call SendHUDMessage::ShowHUDMessage directly (Ghidra 1.6.1170 @ 0x14097a5e0).
    inline void Show(const char* a_text)
    {
        if (!a_text || a_text[0] == '\0') return;
        using func_t = void(const char*, const char*, bool);
        static REL::Relocation<func_t> func{ RELOCATION_ID(52050, 52933) };
        func(a_text, nullptr, true);
    }

    // Queues a HUDData banner on UIMessageQueue; empty text is ignored by the engine guard (Ghidra 1.6.1170 decomp @ 0x14092021a).
    inline void ShowBanner(RE::HUD_MESSAGE_TYPE a_type, const char* a_text)
    {
        if (!a_text || a_text[0] == '\0') return;
        using func_t = void(std::int32_t, const char*, RE::TESQuest*, void*);
        static REL::Relocation<func_t> func{ RELOCATION_ID(50751, 51646) };
        func(static_cast<std::int32_t>(a_type), a_text, nullptr, nullptr);
    }
}
