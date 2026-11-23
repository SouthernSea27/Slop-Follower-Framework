#pragma once

#include "Roster.h"

// Optional: followers own and ride horses.
//
// Riding uses the vanilla mechanism: followers with a horse get SFF.esp's copy of
// PlayerFollowerPackage whose "Ride Horse?" input is on, and the horse is owned by
// // the follower, so the follower mounts it while you ride. Unridden, the horse stays
// where it was left; when you mount up outdoors it is brought beside its follower,
// who is told to get on.
namespace SFF::Horses
{
	// Coats for "Buy horse". Each stable horse is a named copy of a plain, nameless
	// horse of the same coat; SFF spawns that plain horse (its template).
	struct Breed
	{
		const char* name;
		RE::FormID  stableBase;  // Skyrim.esm stable horse whose template is used
	};
	inline constexpr Breed kBreeds[] = {
		{ "Black", 0x00109E3D },
		{ "Palomino", 0x00109E3E },
		{ "Dapple grey", 0x00109E40 },
		{ "Bay", 0x00109AB1 },
		{ "Piebald", 0x00109E41 },
	};
	inline constexpr std::int32_t kPrice = 1000;  // vanilla stable price

	void Sync();                                    // game thread: apply the toggle (ride flag, horse packages)
	void StartAssign(RE::FormID a_follower);        // the next horse you activate goes to this follower
	bool TryAssign(RE::TESObjectREFR* a_target);    // activation hook; true = handled
	void Buy(RE::FormID a_follower, std::size_t a_breed);
	void Refresh(const Follower& a_f);              // unridden horse stays where it is
	void Release(Follower& a_f);                    // horse goes back to you (on dismissal / "Take horse back")
	void Tick(Follower& a_f, RE::Actor* a_actor, RE::PlayerCharacter* a_player);  // once a second
	std::string HorseName(RE::FormID a_horse);
	// Whether you count as riding for follower behaviour: follows IsOnMount once it has
	// held for two checks in a row, so a flicker during (dis)mount animations doesn't
	// flip followers' packages back and forth.
	bool Riding();
	bool UpdateRiding(RE::PlayerCharacter* a_player);  // once a second; true = changed
}
