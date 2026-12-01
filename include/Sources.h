#pragma once

namespace Sources
{
    void InstallSinks();

    void OnNewGame();
    void OnPreLoadGame();
    void OnPostLoadGame();
    void ResetSessionState();

    void TickGraceClock();
    void SyncGraceTarget();
    [[nodiscard]] bool InStartupGraceWindow();
    [[nodiscard]] double SessionUnpausedSeconds() noexcept;

    bool WrapCheckCleared(
        RE::BGSLocation* a_loc,
        std::uint32_t a_arg2,
        bool a_arg3,
        bool (*a_orig)(RE::BGSLocation*, std::uint32_t, bool));

    void WrapSetCleared(
        RE::BGSLocation* a_loc,
        bool a_cleared,
        void (*a_orig)(RE::BGSLocation*, bool));

    void OnActorHealthDamage(
        RE::Actor* a_victim,
        RE::ACTOR_VALUE_MODIFIER a_mod,
        RE::ActorValue a_av,
        float a_delta,
        RE::Actor* a_source);
}
