#pragma once

// Two storage chests that open as a normal container window (SkyUI's, if installed):
// the shared sale chest (loot a follower takes along on a selling trip) and the uniform
// chest (its contents are the party uniform). They're invisible containers SFF places
// once and keeps for the rest of the save; whatever you put in stays there.
namespace SFF::Storage
{
	enum class Chest : std::uint32_t
	{
		kSale = 0,
		kUniform = 1,
		kTotal
	};

	// Game thread.
	RE::TESObjectREFR* Get(Chest a_chest, bool a_create = true);
	void               Open(Chest a_chest);

	// Serialization (record 'CHST')
	void Save(SKSE::SerializationInterface* a_intfc);
	void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version);
	void Revert();
}
