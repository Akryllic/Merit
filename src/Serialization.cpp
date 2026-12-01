#include "PCH.h"
#include "Serialization.h"

namespace Serialization
{
    namespace
    {
        inline constexpr std::uint32_t kMaxObjectiveEntries = 250000;

        struct ObjectiveKey
        {
            RE::FormID questFormID{ 0 };
            std::uint32_t instanceID{ 0 };
            std::uint16_t objectiveIndex{ 0 };

            [[nodiscard]] bool operator==(const ObjectiveKey&) const noexcept = default;
        };

        struct ObjectiveKeyHash
        {
            [[nodiscard]] std::size_t operator()(const ObjectiveKey& a_key) const noexcept
            {
                std::uint64_t h = static_cast<std::uint64_t>(a_key.questFormID) * 0x9E3779B97F4A7C15ULL;
                h ^= (static_cast<std::uint64_t>(a_key.instanceID) << 16) | a_key.objectiveIndex;
                h ^= (h >> 33);
                h *= 0xFF51AFD7ED558CCDULL;
                h ^= (h >> 33);
                return static_cast<std::size_t>(h);
            }
        };

#pragma pack(push, 1)
        struct SerializedObjectiveEntry
        {
            RE::FormID questFormID{ 0 };
            std::uint32_t instanceID{ 0 };
            std::uint16_t objectiveIndex{ 0 };
        };
#pragma pack(pop)
        static_assert(sizeof(SerializedObjectiveEntry) == 10);

        std::mutex g_mutex;
        std::unordered_set<ObjectiveKey, ObjectiveKeyHash> g_rewardedObjectives;
        RevertHook g_revertHook{ nullptr };

        void OnRevert(SKSE::SerializationInterface*)
        {
            Reset();
            if (g_revertHook) {
                g_revertHook();
            }
        }

        void OnSave(SKSE::SerializationInterface* a_intfc)
        {
            if (!a_intfc) return;

            std::vector<SerializedObjectiveEntry> snapshot;
            {
                const std::lock_guard<std::mutex> lock(g_mutex);
                snapshot.reserve(g_rewardedObjectives.size());
                for (const auto& key : g_rewardedObjectives) {
                    snapshot.push_back(SerializedObjectiveEntry{
                        key.questFormID,
                        key.instanceID,
                        key.objectiveIndex });
                }
            }

            if (!a_intfc->OpenRecord(kObjectivesRecord, kObjectivesVersion)) {
                logger::error("Failed to open co-save record OBJ1.");
                return;
            }

            const auto count = static_cast<std::uint32_t>(snapshot.size());
            if (!a_intfc->WriteRecordData(count)) {
                logger::error("Failed to write OBJ1 entry count ({}).", count);
                return;
            }

            for (const auto& entry : snapshot) {
                if (!a_intfc->WriteRecordData(entry)) {
                    logger::error("Failed while writing OBJ1 entry for quest 0x{:08X}.", entry.questFormID);
                    return;
                }
            }

            logger::info("Saved {} rewarded quest objective ledger entries.", count);
        }

        void OnLoad(SKSE::SerializationInterface* a_intfc)
        {
            Reset();
            if (!a_intfc) return;

            std::uint32_t type = 0;
            std::uint32_t version = 0;
            std::uint32_t length = 0;

            while (a_intfc->GetNextRecordInfo(type, version, length)) {
                if (type != kObjectivesRecord) {
                    logger::warn("Skipping unknown co-save record 0x{:08X} ({} bytes).", type, length);
                    continue;
                }

                if (version != kObjectivesVersion) {
                    logger::warn("Skipping OBJ1 record with unsupported version {}.", version);
                    continue;
                }

                std::uint32_t count = 0;
                if (a_intfc->ReadRecordData(count) != sizeof(count)) {
                    logger::error("Failed to read OBJ1 entry count.");
                    continue;
                }

                if (count > kMaxObjectiveEntries) {
                    logger::error("Refusing corrupt OBJ1 entry count {}.", count);
                    continue;
                }

                std::size_t loaded = 0;
                std::size_t dropped = 0;
                const std::lock_guard<std::mutex> lock(g_mutex);
                g_rewardedObjectives.reserve(count);

                for (std::uint32_t i = 0; i < count; ++i) {
                    SerializedObjectiveEntry raw{};
                    if (a_intfc->ReadRecordData(raw) != sizeof(raw)) {
                        logger::error("Truncated OBJ1 record at entry {}/{}.", i, count);
                        break;
                    }

                    RE::FormID resolved = 0;
                    if (!a_intfc->ResolveFormID(raw.questFormID, resolved) || resolved == 0) {
                        ++dropped;
                        continue;
                    }

                    g_rewardedObjectives.insert(ObjectiveKey{ resolved, raw.instanceID, raw.objectiveIndex });
                    ++loaded;
                }

                logger::info("Loaded {} rewarded objective ledger entries ({} unloaded dropped).", loaded, dropped);
            }
        }
    }

    void Register(RevertHook a_onRevert)
    {
        g_revertHook = a_onRevert;
        const auto* ser = SKSE::GetSerializationInterface();
        if (!ser) {
            logger::error("SKSE SerializationInterface unavailable.");
            return;
        }

        // Register all co-save callbacks with our four-byte plugin ID (CommonLibSSE-NG/include/SKSE/Interfaces.h:260-263).
        ser->SetUniqueID(kUniqueID);
        ser->SetRevertCallback(&OnRevert);
        ser->SetSaveCallback(&OnSave);
        ser->SetLoadCallback(&OnLoad);
        logger::info("Registered SKSE co-save serialization (UID 'MRIT').");
    }

    bool HasRewardedObjective(RE::FormID a_questFormID, std::uint32_t a_instanceID, std::uint16_t a_objectiveIndex)
    {
        const std::lock_guard<std::mutex> lock(g_mutex);
        return g_rewardedObjectives.contains(ObjectiveKey{ a_questFormID, a_instanceID, a_objectiveIndex });
    }

    bool MarkObjectiveRewarded(RE::FormID a_questFormID, std::uint32_t a_instanceID, std::uint16_t a_objectiveIndex)
    {
        if (a_questFormID == 0) return false;
        const std::lock_guard<std::mutex> lock(g_mutex);
        return g_rewardedObjectives.insert(ObjectiveKey{ a_questFormID, a_instanceID, a_objectiveIndex }).second;
    }

    void Reset()
    {
        const std::lock_guard<std::mutex> lock(g_mutex);
        g_rewardedObjectives.clear();
    }

    std::size_t RewardedObjectiveCount()
    {
        const std::lock_guard<std::mutex> lock(g_mutex);
        return g_rewardedObjectives.size();
    }
}
