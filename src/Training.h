#pragma once

namespace SFF::Training
{
	struct Skill
	{
		RE::ActorValue av;
		const char*    papyrusName;  // Game.IncrementSkill name
		const char*    label;
	};

	inline constexpr Skill Skills[] = {
		{ RE::ActorValue::kOneHanded, "OneHanded", "One-Handed" },
		{ RE::ActorValue::kTwoHanded, "TwoHanded", "Two-Handed" },
		{ RE::ActorValue::kArchery, "Marksman", "Archery" },
		{ RE::ActorValue::kBlock, "Block", "Block" },
		{ RE::ActorValue::kSmithing, "Smithing", "Smithing" },
		{ RE::ActorValue::kHeavyArmor, "HeavyArmor", "Heavy Armor" },
		{ RE::ActorValue::kLightArmor, "LightArmor", "Light Armor" },
		{ RE::ActorValue::kPickpocket, "Pickpocket", "Pickpocket" },
		{ RE::ActorValue::kLockpicking, "Lockpicking", "Lockpicking" },
		{ RE::ActorValue::kSneak, "Sneak", "Sneak" },
		{ RE::ActorValue::kAlchemy, "Alchemy", "Alchemy" },
		{ RE::ActorValue::kSpeech, "Speechcraft", "Speech" },
		{ RE::ActorValue::kAlteration, "Alteration", "Alteration" },
		{ RE::ActorValue::kConjuration, "Conjuration", "Conjuration" },
		{ RE::ActorValue::kDestruction, "Destruction", "Destruction" },
		{ RE::ActorValue::kIllusion, "Illusion", "Illusion" },
		{ RE::ActorValue::kRestoration, "Restoration", "Restoration" },
		{ RE::ActorValue::kEnchanting, "Enchanting", "Enchanting" },
	};

	struct SkillRow
	{
		std::size_t  index;
		float        playerLevel;
		float        followerLevel;
		std::int32_t cost;  // gold, training only
	};

	struct SpellRow
	{
		RE::FormID  spell;
		std::string name;
		std::string school;
		std::int32_t minSkill;
		bool        allowed;
		std::string reason;
	};

	struct ShoutRow
	{
		RE::FormID  shout;
		std::string name;
		bool        known;       // follower already has it
		bool        taughtByUs;  // SFF added it (can be removed)
		bool        allowed;
		std::string reason;   // why it's blocked (empty when allowed)
		std::string warning;  // risk label shown even when allowed
	};

	// Game thread. Results are copied into the UI cache.
	std::vector<SkillRow> TrainableFrom(RE::Actor* a_follower);   // player learns
	std::vector<SkillRow> TeachableTo(RE::Actor* a_follower);     // follower learns
	std::vector<SpellRow> TeachableSpells(RE::Actor* a_follower);
	std::int32_t          TrainingsLeftThisLevel();
	std::int32_t          TeachesLeft(RE::FormID a_follower);

	void TrainWith(RE::FormID a_follower, std::size_t a_skill);
	void TeachSkill(RE::FormID a_follower, std::size_t a_skill);
	void TeachSpell(RE::FormID a_follower, RE::FormID a_spell);

	std::vector<ShoutRow> TeachableShouts(RE::Actor* a_follower);
	void TeachShout(RE::FormID a_follower, RE::FormID a_shout);
	void ForgetShout(RE::FormID a_follower, RE::FormID a_shout);

	// Optional cheat: vanilla trainers lose the per-level limit and teach up to 100.
	// Originals are kept and put back when it's turned off.
	void ApplyVanillaLimits(bool a_noLimits);
}
