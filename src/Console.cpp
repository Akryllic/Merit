#include "PCH.h"
#include "Console.h"

#include "Curve.h"
#include "XPManager.h"

namespace Console
{
    namespace
    {
        RE::SCRIPT_PARAMETER g_addMeritXPParams[1]{
            { "Amount", RE::SCRIPT_PARAM_TYPE::kFloat, false }
        };

        RE::SCRIPT_PARAMETER g_advancePCLevelParams[1]{
            { "Amount", RE::SCRIPT_PARAM_TYPE::kFloat, true }
        };

        void PrintLine(const std::string& a_line)
        {
            if (auto* log = RE::ConsoleLog::GetSingleton()) {
                log->Print("%s", a_line.c_str());
            }
        }

        [[nodiscard]] RE::SCRIPT_FUNCTION* FindCommandSafe(
            RE::SCRIPT_FUNCTION* a_table,
            std::uint16_t a_count,
            std::uint16_t a_preferredIndex,
            std::string_view a_name)
        {
            if (!a_table) return nullptr;
            if (a_preferredIndex < a_count && a_table[a_preferredIndex].functionName &&
                _stricmp(a_table[a_preferredIndex].functionName, a_name.data()) == 0) {
                return &a_table[a_preferredIndex];
            }
            for (std::uint16_t i = 0; i < a_count; ++i) {
                if (a_table[i].functionName && _stricmp(a_table[i].functionName, a_name.data()) == 0) {
                    return &a_table[i];
                }
            }
            return nullptr;
        }

        [[nodiscard]] double ComputeRemainingXP(float* a_outXP = nullptr, float* a_outThreshold = nullptr, std::uint16_t* a_outLevel = nullptr)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) return 0.0;

            const std::uint16_t level = player->GetLevel();
            if (a_outLevel) *a_outLevel = level;

            auto* skills = player->GetInfoRuntimeData().skills;
            if (!skills || !skills->data) return 0.0;

            const float xp = skills->data->xp;
            const float threshold = (skills->data->levelThreshold > 0.0f) ?
                                        skills->data->levelThreshold :
                                        Curve::GetThreshold(level);
            if (a_outXP) *a_outXP = xp;
            if (a_outThreshold) *a_outThreshold = threshold;

            if (Curve::IsAtLevelCap(level)) return 0.0;
            return std::max(0.0, static_cast<double>(threshold - xp));
        }

        bool EvalGetXPForNextLevel(RE::TESObjectREFR*, void*, void*, double& a_result)
        {
            a_result = ComputeRemainingXP();
            return true;
        }

        bool ExecGetXPForNextLevel(
            const RE::SCRIPT_PARAMETER*,
            RE::SCRIPT_FUNCTION::ScriptData*,
            RE::TESObjectREFR*,
            RE::TESObjectREFR*,
            RE::Script*,
            RE::ScriptLocals*,
            double& a_result,
            std::uint32_t&)
        {
            float xp = 0.0f;
            float threshold = 0.0f;
            std::uint16_t level = 1;
            a_result = ComputeRemainingXP(&xp, &threshold, &level);

            if (RE::ConsoleLog::IsConsoleMode()) {
                if (Curve::IsAtLevelCap(level)) {
                    PrintLine(std::format("GetXPForNextLevel >> 0.00 (Level {} is at MaxPlayerLevel cap)", level));
                } else {
                    PrintLine(std::format(
                        "GetXPForNextLevel >> {:.2f} (XP: {:.2f} / {:.2f}, Level: {})",
                        a_result,
                        xp,
                        threshold,
                        level));
                }
            }
            return true;
        }

        bool ExecAddMeritXP(
            const RE::SCRIPT_PARAMETER* a_paramInfo,
            RE::SCRIPT_FUNCTION::ScriptData* a_scriptData,
            RE::TESObjectREFR* a_thisObj,
            RE::TESObjectREFR* a_containingObj,
            RE::Script* a_scriptObj,
            RE::ScriptLocals* a_locals,
            double& a_result,
            std::uint32_t& a_opcodeOffsetPtr)
        {
            a_result = 0.0;
            float amount = 0.0f;
            if (!RE::Script::ParseParameters(
                    a_paramInfo,
                    a_scriptData,
                    a_opcodeOffsetPtr,
                    a_thisObj,
                    a_containingObj,
                    a_scriptObj,
                    a_locals,
                    &amount)) {
                return false;
            }

            const float awarded = XPManager::GrantImmediate(amount, "Console", "Console", false, true);
            a_result = static_cast<double>(awarded);

            if (RE::ConsoleLog::IsConsoleMode()) {
                float xp = 0.0f;
                float threshold = 0.0f;
                std::uint16_t level = 1;
                const double rem = ComputeRemainingXP(&xp, &threshold, &level);
                PrintLine(std::format(
                    "AddMeritXP >> {:+.2f} XP applied (XP: {:.2f} / {:.2f}, Remaining: {:.2f}, Level: {})",
                    awarded,
                    xp,
                    threshold,
                    rem,
                    level));
            }
            return true;
        }

        bool ExecAdvancePCLevel(
            const RE::SCRIPT_PARAMETER* a_paramInfo,
            RE::SCRIPT_FUNCTION::ScriptData* a_scriptData,
            RE::TESObjectREFR* a_thisObj,
            RE::TESObjectREFR* a_containingObj,
            RE::Script* a_scriptObj,
            RE::ScriptLocals* a_locals,
            double& a_result,
            std::uint32_t& a_opcodeOffsetPtr)
        {
            a_result = 0.0;
            // Script::ParseParameters leaves optional outputs untouched when omitted, even inside multi-line bat scripts (Ghidra 1.6.1170 decomp @ 0x14033e678).
            float amount = std::numeric_limits<float>::quiet_NaN();
            if (!RE::Script::ParseParameters(
                    a_paramInfo,
                    a_scriptData,
                    a_opcodeOffsetPtr,
                    a_thisObj,
                    a_containingObj,
                    a_scriptObj,
                    a_locals,
                    &amount)) {
                return false;
            }

            const float grant = std::isfinite(amount) ? amount : static_cast<float>(ComputeRemainingXP());

            const float awarded = XPManager::GrantImmediate(grant, "Console", "Console", false, true);
            a_result = static_cast<double>(awarded);

            if (RE::ConsoleLog::IsConsoleMode()) {
                float xp = 0.0f;
                float threshold = 0.0f;
                std::uint16_t level = 1;
                (void)ComputeRemainingXP(&xp, &threshold, &level);
                PrintLine(std::format(
                    "AdvancePCLevel >> {:+.2f} XP applied (XP: {:.2f} / {:.2f}, Level: {})",
                    awarded,
                    xp,
                    threshold,
                    level));
            }
            return true;
        }
    }

    void Install()
    {
        auto* scriptCmds = RE::SCRIPT_FUNCTION::GetFirstScriptCommand();
        auto* consoleCmds = RE::SCRIPT_FUNCTION::GetFirstConsoleCommand();

        // Vanilla GetXPForNextLevel ([530]) is a dead stub returning 0.0 (Ghidra 1.6.1170 decomp @ 0x14035f4f0, 0x1403338b0).
        if (auto* cmd = FindCommandSafe(scriptCmds, RE::SCRIPT_FUNCTION::Commands::kScriptCommandsEnd, 530, "GetXPForNextLevel")) {
            cmd->referenceFunction = false;
            cmd->SetParameters();
            cmd->executeFunction = &ExecGetXPForNextLevel;
            cmd->conditionFunction = &EvalGetXPForNextLevel;
            cmd->helpString = "Returns remaining Merit XP needed for the next player level.";
            logger::info("Wired console/script command GetXPForNextLevel.");
        } else {
            logger::error("Failed to locate GetXPForNextLevel in script command table.");
        }

        // Vanilla AdvancePCLevel ([213]) only increments TESActorBaseData::level and skips perks and attributes (Ghidra 1.6.1170 decomp @ 0x1403553e0).
        if (auto* cmd = FindCommandSafe(scriptCmds, RE::SCRIPT_FUNCTION::Commands::kScriptCommandsEnd, 213, "AdvancePCLevel")) {
            cmd->referenceFunction = false;
            cmd->SetParameters(g_advancePCLevelParams);
            cmd->executeFunction = &ExecAdvancePCLevel;
            cmd->helpString = "Advances player XP to the next level threshold, or grants [amount] XP.";
            logger::info("Wired console command AdvancePCLevel [amount].");
        } else {
            logger::error("Failed to locate AdvancePCLevel in script command table.");
        }

        // Repurpose unused PS3 stub ToggleSPURenderBatch ([191]); keep shortName non-null for the lexer's _stricmp (Ghidra 1.6.1170 decomp @ 0x140371c20, 0x1403458c1).
        if (auto* cmd = FindCommandSafe(consoleCmds, RE::SCRIPT_FUNCTION::Commands::kConsoleCommandsEnd, 191, "ToggleSPURenderBatch")) {
            cmd->functionName = "AddMeritXP";
            cmd->shortName = "";
            cmd->referenceFunction = false;
            cmd->SetParameters(g_addMeritXPParams);
            cmd->executeFunction = &ExecAddMeritXP;
            cmd->helpString = "Grants Merit character XP: AddMeritXP <amount>.";
            logger::info("Registered console command AddMeritXP on ToggleSPURenderBatch slot.");
        } else {
            logger::error("Failed to locate ToggleSPURenderBatch in console command table.");
        }
    }
}
