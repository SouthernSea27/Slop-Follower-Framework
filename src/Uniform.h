#pragma once

// Party uniform: a set of equipment picked from the player's inventory that SFF copies
// onto chosen followers. Copies cost gold (set value x multiplier) instead of crafting.
namespace SFF::Uniform
{
	// One uniform piece: the base item plus what made the player's copy special.
	struct Template
	{
		RE::FormID    base{ 0 };
		RE::FormID    enchantment{ 0 };  // player enchantment (ExtraEnchantment), 0 = none
		std::uint16_t charge{ 0 };       // enchantment charge capacity (weapons)
		float         health{ 1.0f };    // tempering (ExtraHealth), 1.0 = untempered
		std::string   name;              // custom/tempered display name, empty = default

		[[nodiscard]] bool Plain() const { return enchantment == 0 && health <= 1.0001f && name.empty(); }
		[[nodiscard]] bool Same(const Template& o) const
		{
			return base == o.base && enchantment == o.enchantment && std::fabs(health - o.health) < 0.001f && name == o.name;
		}
	};

	struct Piece
	{
		Template      tmpl;
		RE::FormID    item{ 0 };
		std::string   name;
		std::string   kind;        // Armor / Weapon / Ammo
		std::int32_t  value{ 0 };  // per copy (ammo: per bundle)
		std::uint32_t slots{ 0 };  // biped slot mask (armor only)
	};

	struct InventoryRow
	{
		Template      tmpl;
		RE::FormID    item{ 0 };
		std::string   name;
		std::string   kind;
		std::string   detail;           // "Enchanted", "Fine", ...
		std::int32_t  value{ 0 };
		std::int32_t  count{ 0 };
		bool          inUniform{ false };
	};

	struct FollowerRow
	{
		RE::FormID   ref{ 0 };
		std::string  name;
		std::int32_t missing{ 0 };
		std::int32_t cost{ 0 };
		bool         wearing{ false };  // has SFF-issued uniform pieces
	};

	struct Snapshot
	{
		std::vector<Piece>         pieces;
		std::vector<InventoryRow>  inventory;
		std::vector<FollowerRow>   followers;
		std::int32_t               setValue{ 0 };
		std::int32_t               gold{ 0 };
		std::vector<std::string>   slotClashes;
	};

	inline constexpr std::int32_t kAmmoBundle = 50;

	// Game thread
	Snapshot BuildSnapshot();
	void     AddPiece(const Template& a_tmpl);
	void     RemovePiece(const Template& a_tmpl);
	void     ApplyTo(const std::vector<RE::FormID>& a_followers);
	void     RemoveFrom(const std::vector<RE::FormID>& a_followers);

	// Serialization (record 'UNIF')
	void Save(SKSE::SerializationInterface* a_intfc);
	void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version);
	void Revert();
}
