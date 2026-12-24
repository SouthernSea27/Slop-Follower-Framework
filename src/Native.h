#pragma once

// Native replacements for Papyrus calls whose results we need immediately.
namespace SFF::Native
{
	// Papyrus AddToFaction does nothing when the NPC is already a member at any rank
	// (vanilla followers have CurrentFollowerFaction at -1 in their NPC record), so set
	// the rank directly in the reference's faction changes.
	inline void SetFactionRank(RE::Actor* a_actor, RE::TESFaction* a_faction, std::int8_t a_rank)
	{
		if (!a_actor || !a_faction) return;
		auto* xf = a_actor->extraList.GetByType<RE::ExtraFactionChanges>();
		if (!xf) {
			xf = static_cast<RE::ExtraFactionChanges*>(
				RE::BSExtraData::Create(sizeof(RE::ExtraFactionChanges), RE::VTABLE_ExtraFactionChanges[0].address()));
			a_actor->extraList.Add(xf);
		}
		for (auto& fr : xf->factionChanges) {
			if (fr.faction == a_faction) {
				fr.rank = a_rank;
				return;
			}
		}
		RE::FACTION_RANK fr{};
		fr.faction = a_faction;
		fr.rank = a_rank;
		xf->factionChanges.push_back(fr);
	}

	inline void SetTeammate(RE::Actor* a_actor, bool a_teammate)
	{
		if (!a_actor) return;
		auto& rt = a_actor->GetActorRuntimeData();
		const bool is = rt.boolBits.all(RE::Actor::BOOL_BITS::kPlayerTeammate);
		if (is == a_teammate) return;
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto adjustCount = [player](bool a_add) {
			if (!player) return;
#ifdef SFF_VR
			if (auto* data = player->GetVRInfoRuntimeData()) {
				if (a_add) ++data->teammateCount;
				else if (data->teammateCount > 0) --data->teammateCount;
			}
#else
			if (a_add) ++player->GetPlayerRuntimeData().teammateCount;
			else if (player->GetPlayerRuntimeData().teammateCount > 0) --player->GetPlayerRuntimeData().teammateCount;
#endif
		};
		if (a_teammate) {
			rt.boolBits.set(RE::Actor::BOOL_BITS::kPlayerTeammate);
			rt.boolFlags.set(RE::Actor::BOOL_FLAGS::kCanDoFavor);
			adjustCount(true);
		} else {
			rt.boolBits.reset(RE::Actor::BOOL_BITS::kPlayerTeammate);
			rt.boolFlags.reset(RE::Actor::BOOL_FLAGS::kCanDoFavor);
			adjustCount(false);
		}
	}

	inline void PlayFormSound(RE::FormID a_descriptor)
	{
		auto* desc = RE::TESForm::LookupByID<RE::BGSSoundDescriptorForm>(a_descriptor);
		auto* audio = RE::BSAudioManager::GetSingleton();
		if (!desc || !audio) return;
		RE::BSSoundHandle h;
		if (audio->GetSoundHandle(h, desc)) {
			h.Play();
		}
	}

	inline constexpr RE::FormID kGoldDownSound = 0x0003E955;  // ITMGoldDownSD
	inline constexpr RE::FormID kGoldUpSound = 0x0003E952;    // ITMGoldUpSD

	// Re-evaluate AI shortly after queued Papyrus package overrides have run.
	inline void EvaluateSoon(RE::FormID a_ref)
	{
		std::thread([a_ref]() {
			std::this_thread::sleep_for(300ms);
			SKSE::GetTaskInterface()->AddTask([a_ref]() {
				if (auto* a = RE::TESForm::LookupByID<RE::Actor>(a_ref)) a->EvaluatePackage(true, false);
			});
		}).detach();
	}
}
