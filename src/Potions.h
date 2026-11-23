#pragma once

#include "Roster.h"

namespace SFF::Potions
{
	// Game thread, once a second per loaded follower. Drinks a restore potion when
	// health/magicka/stamina is low and, in combat, fortify potions that fit how the
	// follower fights. Only potions in the follower's own inventory are used.
	void Tick(Follower& a_f, RE::Actor* a_actor);
}
