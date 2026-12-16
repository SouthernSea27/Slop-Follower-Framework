#include "Storage.h"
#include "Forms.h"
#include "Papyrus.h"
#include "Roster.h"

namespace SFF::Storage
{
	namespace
	{
		std::array<RE::FormID, static_cast<std::size_t>(Chest::kTotal)> g_refs{};  // game thread

		RE::TESBoundObject* Base(Chest a_chest)
		{
			auto& f = Forms::Get();
			return a_chest == Chest::kSale ? f.saleChest : f.uniformChest;
		}
	}

	RE::TESObjectREFR* Get(Chest a_chest, bool a_create)
	{
		auto& id = g_refs[static_cast<std::size_t>(a_chest)];
		if (id) {
			if (auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(id); ref && !ref->IsDeleted()) return ref;
			id = 0;
		}
		if (!a_create) return nullptr;
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* base = Base(a_chest);
		if (!player || !base) {
			logger::warn("Storage: chest base {} missing (is SFF.esp up to date?)", static_cast<std::uint32_t>(a_chest));
			return nullptr;
		}
		auto ref = player->PlaceObjectAtMe(base, true);  // persistent, keeps its contents in the save
		if (!ref) return nullptr;
		if (auto* owner = player->GetActorBase()) ref->extraList.SetOwner(owner);
		id = ref->GetFormID();
		logger::info("Storage: created chest {} as {:08X}", static_cast<std::uint32_t>(a_chest), id);
		return ref.get();
	}

	void Open(Chest a_chest)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* ref = Get(a_chest);
		if (!player || !ref) {
			Notify(Note::kAlways, "SFF: the chest couldn't be opened (is SFF.esp up to date?)");
			return;
		}
		// Ensure the player owns the chest so moving it into an owned interior (inns, shops)
		// never inherits the cell owner and causes a bounty.
		if (auto* owner = player->GetActorBase()) ref->extraList.SetOwner(owner);
		// Bring it to you (it has no model, so it's invisible) and open it.
		ref->MoveTo(player);
		Papyrus::CallMethod(ref, "ObjectReference", "Activate", static_cast<RE::TESObjectREFR*>(player), true);
	}

	void Save(SKSE::SerializationInterface* a)
	{
		const auto n = static_cast<std::uint32_t>(g_refs.size());
		a->WriteRecordData(&n, sizeof(n));
		for (auto id : g_refs) a->WriteRecordData(&id, sizeof(id));
	}

	void Load(SKSE::SerializationInterface* a, std::uint32_t)
	{
		g_refs.fill(0);
		std::uint32_t n = 0;
		if (a->ReadRecordData(&n, sizeof(n)) != sizeof(n)) return;
		for (std::uint32_t i = 0; i < n; ++i) {
			RE::FormID id = 0;
			if (a->ReadRecordData(&id, sizeof(id)) != sizeof(id)) break;
			if (i < g_refs.size() && id && a->ResolveFormID(id, id)) g_refs[i] = id;
		}
	}

	void Revert() { g_refs.fill(0); }
}
