#pragma once

#include "Selling.h"

// Optional cheat: send a follower to a city to buy Hearthfire building materials (stone,
// clay, logs, nails, hinges, ...). You pay up front at normal merchant prices set by that
// follower's Speech; they come back after the trip (same trip rules as selling) and hand
// you the materials.
namespace SFF::Supplies
{
	struct Section
	{
		const char* name;
		int         wing;  // -1 = every homestead, -2 = one manor only (not multiplied), 0 North, 1 West, 2 East
	};
	inline constexpr const char* kWingNames[] = { "North wing", "West wing", "East wing" };

	struct Row
	{
		std::string  name;
		bool         found{ false };  // HearthFires.esm / Skyrim.esm form exists
		std::int32_t value{ 0 };      // base value
		std::int32_t have{ 0 };       // in your inventory
		std::int32_t unitPrice{ 0 };  // what this follower pays per piece
	};

	struct Snapshot
	{
		RE::FormID       follower{ 0 };
		std::string      name;
		std::int32_t     speech{ 15 };
		float            factor{ 3.3f };  // buy price = value x this
		std::int32_t     gold{ 0 };       // yours
		bool             hearthfire{ false };
		std::vector<Row> rows;            // one per material, in table order
		std::array<float, Selling::kCityCount> hours{};
		bool             away{ false };
		std::int32_t     awayKind{ 0 };
		std::string      awayCity;
		float            hoursLeft{ 0.0f };
	};

	[[nodiscard]] std::size_t              MaterialCount();
	[[nodiscard]] std::span<const Section> Sections();
	// Adds what a_section needs (all its furnishings included) x a_houses to a_counts.
	void AddSection(std::size_t a_section, std::int32_t a_houses, std::vector<std::int32_t>& a_counts);

	[[nodiscard]] std::int32_t UnitPrice(std::int32_t a_value, float a_factor);

	// Game thread
	Snapshot Build(RE::FormID a_follower);
	void     Send(RE::FormID a_follower, int a_city, std::vector<std::int32_t> a_counts);
}
