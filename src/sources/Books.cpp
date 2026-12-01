#include "PCH.h"
#include "SourcesInternal.h"

#include "Overrides.h"
#include "Settings.h"
#include "XPManager.h"

namespace Sources::Detail
{
    namespace
    {
        // Vanilla Skyrim.esm BOOK notes keep OBJ_BOOK::Type == 0, so inspect the NIF path for note, letter, scroll, or recipe meshes.
        [[nodiscard]] bool HasNoteScrollModel(const RE::TESObjectBOOK* a_book)
        {
            if (!a_book) return false;

            auto checkPath = [](const char* a_path) noexcept {
                if (!a_path || a_path[0] == '\0') return false;
                const std::string_view sv(a_path);
                return ContainsIgnoreCase(sv, "note") ||
                       ContainsIgnoreCase(sv, "letter") ||
                       ContainsIgnoreCase(sv, "scroll") ||
                       ContainsIgnoreCase(sv, "recipe");
            };

            if (a_book->inventoryModel && checkPath(a_book->inventoryModel->GetModel())) {
                return true;
            }
            return checkPath(a_book->GetModel());
        }

        class BooksReadSink final : public RE::BSTEventSink<RE::BooksRead::Event>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(
                const RE::BooksRead::Event* a_event,
                RE::BSTEventSource<RE::BooksRead::Event>*) override
            {
                if (!a_event || !a_event->book) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                const auto cfg = Settings::Snapshot();
                if (!cfg.books.enabled) return RE::BSEventNotifyControl::kContinue;

                RE::TESObjectBOOK* book = a_event->book;
                const char* title = book->GetFullName();
                if (!title || title[0] == '\0') {
                    return RE::BSEventNotifyControl::kContinue;
                }

                if (InGraceForConfig(cfg)) {
                    logger::info("Suppressed startup book read '{}' (0x{:08X}).", title, book->GetFormID());
                    return RE::BSEventNotifyControl::kContinue;
                }

                // TESObjectBOOK::Read clears kAdvancesActorValue before firing BooksRead::Event, so check a_event->skillBook too (Ghidra 1.6.1170 decomp @ 0x14027aba0-0x14027ac6a).
                const bool isSkillBook = a_event->skillBook || book->TeachesSkill();
                if (isSkillBook && cfg.books.excludeSkillBooks) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                const auto& forms = Forms();
                const bool isSpellTome = book->TeachesSpell() ||
                                         (forms.vendorSpellTome && book->HasKeyword(forms.vendorSpellTome));
                if (isSpellTome && cfg.books.excludeSpellTomes) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                const bool isNoteOrRecipe = book->IsNoteScroll() ||
                                            (forms.vendorRecipe && book->HasKeyword(forms.vendorRecipe)) ||
                                            (forms.vendorScroll && book->HasKeyword(forms.vendorScroll)) ||
                                            HasNoteScrollModel(book);
                if (isNoteOrRecipe && cfg.books.excludeNotesAndRecipes) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                const std::int32_t goldValue = std::max<std::int32_t>(0, book->GetGoldValue());
                if (goldValue < cfg.books.minValue) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                const float pluginMult = Overrides::PluginMultiplier(book);
                if (pluginMult <= 0.0f) return RE::BSEventNotifyControl::kContinue;

                const float scaled = std::min(
                    cfg.books.maxXP,
                    cfg.books.baseXP + std::sqrt(static_cast<float>(goldValue)) * cfg.books.valueSqrtMult);
                const float points = scaled * pluginMult;
                if (points <= 0.0f) return RE::BSEventNotifyControl::kContinue;

                std::string breakdown = std::format("{} ({}g): Book {:.1f}", title, goldValue, scaled);
                if (std::abs(pluginMult - 1.0f) >= 0.001f) {
                    breakdown += std::format(" x Plugin {:.2f}", pluginMult);
                }

                XPManager::EnqueueGrant(points, "Reading", title, true, true, std::move(breakdown));
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        BooksReadSink g_booksSink;
    }

    void InstallBookSinks()
    {
        if (auto* br = RE::BooksRead::GetEventSource()) {
            br->AddEventSink(&g_booksSink);
        }
    }
}
