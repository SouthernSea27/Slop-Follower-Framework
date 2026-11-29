#pragma once

#include "Roster.h"

// Optional: put loot in the shared sale chest and send a follower to a city to sell it. They travel
// there (they really are in that city while away), sell at prices set by their Speech
// skill, and come back to you with the gold after a trip whose length depends on how far
// the city is.
namespace SFF::Selling
{
	struct City
	{
		const char* name;
		RE::FormID  location;  // Skyrim.esm location; its world marker is where they go
	};
	inline constexpr City kCities[] = {
		{ "Whiterun", 0x00018A56 }, { "Solitude", 0x00018A5A }, { "Windhelm", 0x00018A57 },
		{ "Riften", 0x00018A58 },   { "Markarth", 0x00018A59 }, { "Falkreath", 0x00018A49 },
		{ "Morthal", 0x00018A53 },  { "Dawnstar", 0x00018A50 }, { "Winterhold", 0x00018A51 },
	};
	inline constexpr int kCityCount = static_cast<int>(std::size(kCities));

	struct Row
	{
		RE::FormID   item{ 0 };
		std::string  name;
		std::string  kind;   // Weapon, Armor, Potion, Ingredient, Book, Misc, Ammo, Scroll
		std::int32_t count{ 0 };
		std::int32_t value{ 0 };  // per item
	};

	struct Snapshot
	{
		RE::FormID               follower{ 0 };
		std::string              name;
		std::vector<Row>         rows;   // what's in the sale chest
		std::int32_t             speech{ 15 };
		float                    priceDivisor{ 3.3f };  // sell price = value / this
		std::array<float, kCityCount> hours{};          // round trip, game hours (0 = city not found)
		bool                     away{ false };
		std::string              awayCity;
		float                    hoursLeft{ 0.0f };
		std::int32_t             awayGold{ 0 };
		std::int32_t             awayKind{ 0 };  // Follower::tripKind
	};

	// Game thread
	Snapshot Build(RE::FormID a_follower);
	void     Send(RE::FormID a_follower, int a_city);  // takes everything in the sale chest
	void     Tick(Follower& a_f, RE::Actor* a_actor, RE::PlayerCharacter* a_player);  // once a second (roster locked)
	void     PayOut(Follower& a_f);  // dismissed while away: you still get the gold

	[[nodiscard]] std::int32_t Price(std::int32_t a_value, std::int32_t a_count, float a_divisor);

	// Shared with the Hearthfire supply runs.
	[[nodiscard]] float              Divisor(std::int32_t a_speech);  // vanilla barter factor for this Speech
	[[nodiscard]] float              TripHours(int a_city, RE::PlayerCharacter* a_player);
	[[nodiscard]] RE::TESObjectREFR* CityMarker(int a_city);
}
