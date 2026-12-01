#pragma once

#include <initializer_list>

namespace CallSite
{
    [[nodiscard]] inline std::uintptr_t Destination(std::uintptr_t a_site)
    {
        if (*reinterpret_cast<const std::uint8_t*>(a_site) != 0xE8) return 0;

        std::int32_t rel{};
        std::memcpy(&rel, reinterpret_cast<const void*>(a_site + 1), sizeof(rel));
        return a_site + 5 + static_cast<std::intptr_t>(rel);
    }

    [[nodiscard]] inline std::uintptr_t BranchDestination(std::uintptr_t a_site)
    {
        if (*reinterpret_cast<const std::uint8_t*>(a_site) != 0xE9) return 0;

        std::int32_t rel{};
        std::memcpy(&rel, reinterpret_cast<const void*>(a_site + 1), sizeof(rel));
        return a_site + 5 + static_cast<std::intptr_t>(rel);
    }

    [[nodiscard]] inline bool BytesMatch(std::uintptr_t a_address, std::initializer_list<std::uint8_t> a_expected)
    {
        const auto* actual = reinterpret_cast<const std::uint8_t*>(a_address);
        std::size_t i = 0;
        for (const auto byte : a_expected) {
            if (actual[i++] != byte) return false;
        }
        return true;
    }

    // PlayerCharacter::skills sits at +0x9B0 on SE, +0x9B8 on 1.6.629..1179, and +0x9C0 from 1.7.99 (CommonLibSSE-NG/include/RE/P/PlayerCharacter.h:629,1100).
    [[nodiscard]] inline std::uint32_t PlayerSkillsOffset() noexcept
    {
        if (!REL::Module::IsAtLeast(SKSE::RUNTIME_SSE_1_6_629)) return 0x9B0;
        if (REL::Module::IsAtLeast(SKSE::RUNTIME_SSE_1_7_99)) return 0x9C0;
        return 0x9B8;
    }

    // Matches mov rcx, [rax + skillsOffset] (48 8B 88 disp32) ending at a_end across all 14 UI/save/leveling call sites.
    [[nodiscard]] inline bool MovRcxRaxSkillsEndingAt(std::uintptr_t a_end) noexcept
    {
        const auto* insn = reinterpret_cast<const std::uint8_t*>(a_end - 7);
        if (insn[0] != 0x48 || insn[1] != 0x8B || insn[2] != 0x88) return false;

        std::uint32_t disp{};
        std::memcpy(&disp, insn + 3, sizeof(disp));
        return disp == PlayerSkillsOffset();
    }

    [[nodiscard]] inline std::uintptr_t RcxLoadEndingAt(std::uintptr_t a_end) noexcept
    {
        const auto* insn = reinterpret_cast<const std::uint8_t*>(a_end - 7);
        if (insn[0] != 0x48 || insn[1] != 0x8B || insn[2] != 0x0D) return 0;

        std::int32_t rel{};
        std::memcpy(&rel, insn + 3, sizeof(rel));
        return a_end + static_cast<std::intptr_t>(rel);
    }

    [[nodiscard]] inline bool InExe(std::uintptr_t a_address)
    {
        const auto text = REL::Module::get().segment(REL::Segment::textx);
        return a_address >= text.address() && a_address < text.address() + text.size();
    }

    // Another plugin chaining ahead of us leaves a trampoline outside .text, so the neighbor anchor vouches for the site.
    [[nodiscard]] inline bool Hookable(std::uintptr_t a_dest, std::uintptr_t a_callee, bool a_anchored)
    {
        return a_dest == a_callee || (a_dest && !InExe(a_dest) && a_anchored);
    }
}
