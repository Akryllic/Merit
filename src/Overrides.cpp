#include "PCH.h"
#include "Overrides.h"

#include "Settings.h"

#include <Windows.h>
#include <cctype>
#include <charconv>
#include <toml++/toml.h>

namespace Overrides
{
    namespace
    {
        std::mutex g_mutex;
        std::unordered_map<std::string, float> g_pluginMults;
        std::unordered_map<RE::FormID, Rule> g_actorRules;
        std::unordered_map<RE::FormID, Rule> g_raceRules;
        std::unordered_map<RE::FormID, Rule> g_factionRules;
        std::unordered_map<RE::FormID, Rule> g_questRules;

        std::atomic<std::size_t> g_fileCount{ 0 };
        std::atomic<std::size_t> g_pluginRuleCount{ 0 };
        std::atomic<std::size_t> g_formRuleCount{ 0 };

        [[nodiscard]] std::string Trim(std::string_view a_sv)
        {
            std::size_t b = 0;
            while (b < a_sv.size() && std::isspace(static_cast<unsigned char>(a_sv[b]))) ++b;
            std::size_t e = a_sv.size();
            while (e > b && std::isspace(static_cast<unsigned char>(a_sv[e - 1]))) --e;
            return std::string(a_sv.substr(b, e - b));
        }

        [[nodiscard]] std::string ToLowerASCII(std::string_view a_sv)
        {
            std::string out;
            out.reserve(a_sv.size());
            for (const char c : a_sv) {
                out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            }
            return out;
        }

        [[nodiscard]] bool TryParseHexFormID(std::string_view a_sv, RE::FormID& a_out) noexcept
        {
            std::string_view s = a_sv;
            if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
                s.remove_prefix(2);
            }
            if (s.empty() || s.size() > 8) return false;

            std::uint32_t parsed = 0;
            const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), parsed, 16);
            if (ec != std::errc{} || ptr != s.data() + s.size()) return false;
            a_out = parsed;
            return true;
        }

        [[nodiscard]] bool HasPO3Tweaks() noexcept
        {
            return ::GetModuleHandleW(L"po3_Tweaks.dll") != nullptr;
        }

        // Resolves "Plugin.esp|0xHEX", "0x000131EF", or "EditorID" against live loaded forms.
        [[nodiscard]] RE::FormID ResolveFormSelector(
            std::string_view a_rawKey,
            RE::FormType a_expectedType,
            std::string_view a_filePath)
        {
            const std::string key = Trim(a_rawKey);
            if (key.empty()) return 0;

            RE::TESForm* found = nullptr;
            if (const auto pipe = key.find('|'); pipe != std::string::npos) {
                const std::string modName = Trim(std::string_view(key).substr(0, pipe));
                const std::string idPart = Trim(std::string_view(key).substr(pipe + 1));
                RE::FormID parsed = 0;
                if (modName.empty() || !TryParseHexFormID(idPart, parsed)) {
                    logger::warn("Override '{}' in {} has invalid 'Plugin.esp|0xHEX' syntax.", key, a_filePath);
                    return 0;
                }

                auto* dh = RE::TESDataHandler::GetSingleton();
                if (!dh) return 0;

                const auto* modFile = dh->LookupModByName(modName);
                if (!modFile || modFile->GetCompileIndex() == 0xFF) {
                    return 0;
                }

                // LookupFormID adds localFormID without masking high prefix bytes (CommonLibSSE-NG/src/RE/T/TESDataHandler.cpp:136-139).
                const RE::FormID localID = modFile->IsLight() ? (parsed & 0x00000FFF) : (parsed & 0x00FFFFFF);
                const RE::FormID fullID = dh->LookupFormID(localID, modName);
                if (fullID != 0) {
                    found = RE::TESForm::LookupByID(fullID);
                }
                if (!found) {
                    logger::warn("Override '{}' in {} did not match any loaded form in {}.", key, a_filePath, modName);
                    return 0;
                }
            } else {
                RE::FormID rawID = 0;
                if ((key.starts_with("0x") || key.starts_with("0X")) && TryParseHexFormID(key, rawID)) {
                    found = RE::TESForm::LookupByID(rawID);
                    if (!found) {
                        logger::warn("Override FormID '{}' in {} was not found in load order.", key, a_filePath);
                        return 0;
                    }
                } else {
                    found = RE::TESForm::LookupByEditorID(key);
                    if (!found) {
                        // Vanilla Skyrim omits NPC_ and FACT from allFormsByEditorID unless po3_Tweaks caches them (Seb263/CLibUtil/include/CLibUtil/editorID.hpp:11-48).
                        if ((a_expectedType == RE::FormType::NPC || a_expectedType == RE::FormType::Faction) && !HasPO3Tweaks()) {
                            logger::warn(
                                "Override EditorID '{}' in {} could not be resolved because po3_Tweaks is not loaded; use 'Plugin.esp|0xHEX' for Actors and Factions.",
                                key,
                                a_filePath);
                        } else {
                            logger::warn("Override EditorID '{}' in {} did not match any loaded form.", key, a_filePath);
                        }
                        return 0;
                    }
                }
            }

            if (a_expectedType != RE::FormType::None && found->GetFormType() != a_expectedType) {
                logger::warn(
                    "Override key '{}' in {} resolved to 0x{:08X} with unexpected form type {} (expected {}).",
                    key,
                    a_filePath,
                    found->GetFormID(),
                    static_cast<int>(found->GetFormType()),
                    static_cast<int>(a_expectedType));
                return 0;
            }
            return found->GetFormID();
        }

        [[nodiscard]] std::optional<Rule> ParseRuleNode(const toml::node& a_node, bool a_bareNumberIsMult)
        {
            Rule r{};
            if (auto scalar = a_node.value<double>()) {
                const float v = static_cast<float>(*scalar);
                if (!std::isfinite(v)) return std::nullopt;
                if (a_bareNumberIsMult) {
                    r.mult = std::clamp(v, 0.0f, 100.0f);
                } else {
                    r.baseXP = std::clamp(v, 0.0f, 100000.0f);
                }
                return r;
            }

            const auto* tbl = a_node.as_table();
            if (!tbl) return std::nullopt;

            bool hasField = false;
            if (auto bx = (*tbl)["BaseXP"].value<double>()) {
                const float v = static_cast<float>(*bx);
                if (std::isfinite(v)) {
                    r.baseXP = std::clamp(v, 0.0f, 100000.0f);
                    hasField = true;
                }
            }
            if (auto mx = (*tbl)["Mult"].value<double>()) {
                const float v = static_cast<float>(*mx);
                if (std::isfinite(v)) {
                    r.mult = std::clamp(v, 0.0f, 100.0f);
                    hasField = true;
                }
            }
            return hasField ? std::optional<Rule>(r) : std::nullopt;
        }

        void ParseFormTable(
            const toml::table* a_sec,
            RE::FormType a_expectedType,
            bool a_bareNumberIsMult,
            std::string_view a_filePath,
            std::unordered_map<RE::FormID, Rule>& a_out)
        {
            if (!a_sec) return;
            for (const auto& [k, node] : *a_sec) {
                const auto rule = ParseRuleNode(node, a_bareNumberIsMult);
                if (!rule) {
                    logger::warn("Malformed override value for '{}' in {}; skipping.", k.str(), a_filePath);
                    continue;
                }
                const RE::FormID id = ResolveFormSelector(k.str(), a_expectedType, a_filePath);
                if (id != 0) {
                    a_out[id] = *rule;
                }
            }
        }
    }

    void Load()
    {
        std::unordered_map<std::string, float> plugins;
        std::unordered_map<RE::FormID, Rule> actors;
        std::unordered_map<RE::FormID, Rule> races;
        std::unordered_map<RE::FormID, Rule> factions;
        std::unordered_map<RE::FormID, Rule> quests;
        std::size_t filesLoaded = 0;

        const auto root = Settings::OverridesDir();
        std::error_code ec;
        if (std::filesystem::is_directory(root, ec)) {
            std::vector<std::filesystem::path> files;
            for (const auto& entry : std::filesystem::recursive_directory_iterator(root, ec)) {
                if (!entry.is_regular_file()) continue;
                if (ToLowerASCII(entry.path().extension().string()) == ".toml") {
                    files.push_back(entry.path());
                }
            }

            std::sort(files.begin(), files.end(), [&](const std::filesystem::path& a, const std::filesystem::path& b) {
                return ToLowerASCII(a.lexically_relative(root).generic_string()) <
                       ToLowerASCII(b.lexically_relative(root).generic_string());
            });

            for (const auto& file : files) {
                const std::string pathStr = file.string();
                try {
                    const auto tbl = toml::parse_file(pathStr);
                    ++filesLoaded;

                    if (const auto* pl = tbl["Plugins"].as_table()) {
                        for (const auto& [k, node] : *pl) {
                            if (auto mult = node.value<double>()) {
                                const float v = static_cast<float>(*mult);
                                if (std::isfinite(v)) {
                                    const std::string cleanName = ToLowerASCII(Trim(k.str()));
                                    if (!cleanName.empty()) {
                                        plugins[cleanName] = std::clamp(v, 0.0f, 100.0f);
                                    }
                                }
                            }
                        }
                    }

                    ParseFormTable(tbl["Actors"].as_table(), RE::FormType::NPC, false, pathStr, actors);
                    ParseFormTable(tbl["Races"].as_table(), RE::FormType::Race, false, pathStr, races);
                    ParseFormTable(tbl["Factions"].as_table(), RE::FormType::Faction, true, pathStr, factions);
                    ParseFormTable(tbl["Quests"].as_table(), RE::FormType::Quest, false, pathStr, quests);
                } catch (const toml::parse_error& err) {
                    logger::error("Failed to parse override {}: {}", pathStr, err.description());
                }
            }
        }

        const std::size_t pluginCount = plugins.size();
        const std::size_t formCount = actors.size() + races.size() + factions.size() + quests.size();

        {
            const std::lock_guard<std::mutex> lock(g_mutex);
            g_pluginMults = std::move(plugins);
            g_actorRules = std::move(actors);
            g_raceRules = std::move(races);
            g_factionRules = std::move(factions);
            g_questRules = std::move(quests);
        }

        g_fileCount.store(filesLoaded, std::memory_order_relaxed);
        g_pluginRuleCount.store(pluginCount, std::memory_order_relaxed);
        g_formRuleCount.store(formCount, std::memory_order_relaxed);

        logger::info(
            "Loaded {} override file(s): {} plugin rule(s), {} resolved form rule(s).",
            filesLoaded,
            pluginCount,
            formCount);
    }

    float PluginMultiplier(const RE::TESForm* a_form)
    {
        if (!a_form) return 1.0f;

        // Check GetFile(0) first so conflict-resolution patches do not mask a quest or boss mod's originating file (CommonLibSSE-NG/include/RE/T/TESForm.h:275-287).
        const RE::TESFile* origin = a_form->GetFile(0);
        const RE::TESFile* winning = a_form->GetFile(-1);

        const std::lock_guard<std::mutex> lock(g_mutex);
        if (origin && !origin->GetFilename().empty()) {
            const auto it = g_pluginMults.find(ToLowerASCII(origin->GetFilename()));
            if (it != g_pluginMults.end()) {
                return it->second;
            }
        }
        if (winning && winning != origin && !winning->GetFilename().empty()) {
            const auto it = g_pluginMults.find(ToLowerASCII(winning->GetFilename()));
            if (it != g_pluginMults.end()) {
                return it->second;
            }
        }
        return 1.0f;
    }

    std::optional<Rule> LookupActor(const RE::TESForm* a_actorBase)
    {
        if (!a_actorBase) return std::nullopt;
        const std::lock_guard<std::mutex> lock(g_mutex);
        const auto it = g_actorRules.find(a_actorBase->GetFormID());
        return it != g_actorRules.end() ? std::optional<Rule>(it->second) : std::nullopt;
    }

    std::optional<Rule> LookupRace(const RE::TESRace* a_race)
    {
        if (!a_race) return std::nullopt;
        const std::lock_guard<std::mutex> lock(g_mutex);
        const auto it = g_raceRules.find(a_race->GetFormID());
        return it != g_raceRules.end() ? std::optional<Rule>(it->second) : std::nullopt;
    }

    std::optional<Rule> LookupFaction(const RE::TESFaction* a_faction)
    {
        if (!a_faction) return std::nullopt;
        const std::lock_guard<std::mutex> lock(g_mutex);
        const auto it = g_factionRules.find(a_faction->GetFormID());
        return it != g_factionRules.end() ? std::optional<Rule>(it->second) : std::nullopt;
    }

    std::optional<Rule> LookupQuest(const RE::TESQuest* a_quest)
    {
        if (!a_quest) return std::nullopt;
        const std::lock_guard<std::mutex> lock(g_mutex);
        const auto it = g_questRules.find(a_quest->GetFormID());
        return it != g_questRules.end() ? std::optional<Rule>(it->second) : std::nullopt;
    }

    Summary GetSummary() noexcept
    {
        return Summary{
            g_fileCount.load(std::memory_order_relaxed),
            g_pluginRuleCount.load(std::memory_order_relaxed),
            g_formRuleCount.load(std::memory_order_relaxed) };
    }
}
