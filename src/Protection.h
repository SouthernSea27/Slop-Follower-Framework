#pragma once

#include "Roster.h"

// Essential/protected status and friendly fire protection.
//
// Essential status is set on the follower's own reference (not their base record), so
// other NPCs sharing the same base are untouched. The original flags are remembered and
// put back when the follower leaves.
//
// Friendly fire: damage from you or another follower to a follower who is immune is
// undone as it lands (weapons, unarmed, and damage over time), and hostile spell effects
// from you or your followers aren't applied to them at all.
namespace SFF::Protection
{
	void Install();  // hooks; call once after SKSE is ready

	// Game thread, once a second per follower (roster locked).
	void Tick(const Follower& a_f, RE::Actor* a_actor);
	// Put the follower's own essential/protected flags back (dismissal, death).
	void Restore(RE::Actor* a_actor);
	// Log what their protection looked like when they died (diagnostics).
	void LogDeath(RE::Actor* a_actor, const Follower& a_f);

	// Game thread, once a second: who counts as friendly and who is immune.
	void Publish(const std::vector<Follower>& a_list);

	[[nodiscard]] int EffectiveEssential(const Follower& a_f);  // EssentialNames index
	[[nodiscard]] bool IsImmune(const Follower& a_f);
}
