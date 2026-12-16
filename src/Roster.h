#pragma once

#include "Config.h"

namespace SFF
{
	struct Follower
	{
		RE::FormID   refID{ 0 };
		std::string  name;  // cached on the game thread for the UI

		// Per-follower settings
		std::int32_t aggression{ 0 };        // index into AggressionNames (0 = NPC default)
		std::int32_t confidence{ 0 };        // index into ConfidenceNames
		std::int32_t combatStyle{ 0 };       // CombatStyleChoice
		float        hudX{ -1.0f };          // HUD widget top-left, fraction of the screen (-1 = automatic layout)
		float        hudY{ -1.0f };
		float        hudW{ -1.0f };          // HUD widget width, fraction of the screen width
		RE::FormID   horse{ 0 };             // their horse (reference), 0 = none
		RE::FormID   home{ 0 };              // custom home marker (reference), 0 = their own home
		float        speedPct{ 100.0f };     // % of the NPC's own SpeedMult
		float        leashDistance{ 0.0f };  // 0 = use the global catch-up distance
		bool         waiting{ false };
		bool         outfitLocked{ false };
		bool         recharge{ true };
		std::int32_t wage{ -1 };             // -1 = automatic
		std::int32_t essentialMode{ 0 };     // EssentialFollowerNames (0 = use global)
		std::int32_t friendlyFireMode{ 0 };  // FriendlyFireFollowerNames (0 = use global)
		bool         insideFirst{ false };   // interior limit: goes inside before the others
		bool         heldOutside{ false };   // interior limit: waiting outside for you
		std::int32_t tripCity{ -1 };         // selling trip: index into Selling::kCities, -1 = not away
		float        tripReturnDay{ 0.0f };  // GameDaysPassed when they come back
		std::int32_t tripGold{ 0 };          // what the loot sold for
		std::int32_t tripKind{ 0 };          // 0 = selling loot, 1 = buying Hearthfire supplies
		std::vector<std::pair<RE::FormID, std::int32_t>> tripItems;  // supplies they bring back
		[[nodiscard]] bool Away() const { return tripCity >= 0; }

		// Bookkeeping
		bool          fromVanilla{ false };
		bool          wasHireling{ false };
		float         recruitDay{ 0.0f };
		float         lastPaidDay{ 0.0f };
		std::int32_t  unpaidPeriods{ 0 };
		std::uint16_t teachLevel{ 0 };       // player level the teach counter belongs to
		std::int32_t  teachCount{ 0 };
		std::vector<RE::FormID> taughtShouts;  // so they can be removed again
		std::vector<std::pair<RE::FormID, std::int32_t>> uniformGiven;  // uniform copies SFF issued
		bool          uniformLockedOutfit{ false };  // outfit lock was switched on by the uniform

		// Values captured at recruitment, restored on dismissal
		bool       originalsCaptured{ false };
		float      origAggression{ 0.0f };
		float      origConfidence{ 0.0f };
		float      origAssistance{ 0.0f };
		float      origSpeedMult{ 100.0f };
		RE::FormID origCombatStyle{ 0 };
		RE::FormID origOutfit{ 0 };

		// Runtime only (not saved)
		bool  boosted{ false };
		bool  yielded{ false };       // another mod is steering them (compatibility option)
		float distance{ 0.0f };
		std::uint16_t level{ 0 };
		bool  loaded{ false };
		bool  inCombat{ false };
		int   strandedTicks{ 0 };     // seconds spent far away / in another cell
		int   offPackageTicks{ 0 };   // seconds not running the follow package
		std::uint32_t lastPackageFix{ 0 };
		int   potionCooldown{ 0 };    // seconds until the next potion
		std::string homeName;         // cached for the UI and HUD
		std::unordered_map<std::uint32_t, std::chrono::steady_clock::time_point> fortifyUntil;  // actor value -> effect end

		[[nodiscard]] RE::Actor* Actor() const;
		[[nodiscard]] std::int32_t EffectiveWage() const;
	};

	struct FormerFollower
	{
		RE::FormID  refID{ 0 };
		std::string name;
	};

	class Roster
	{
	public:
		static Roster& Get();

		std::recursive_mutex& Mutex() { return lock_; }

		// --- Game thread only ---------------------------------------------
		bool Recruit(RE::Actor* a_actor, bool a_fromVanilla);
		void RecruitAnyone(RE::Actor* a_actor);  // optional: hotkey / power
		bool Rehire(RE::FormID a_ref);           // recruit a former follower and summon them
		void ForgetFormer(RE::FormID a_ref);     // remove from former followers list
		void Dismiss(RE::FormID a_ref, bool a_sendHome, const char* a_reason = nullptr);
		void SetWaiting(RE::FormID a_ref, bool a_wait);
		void SetAllWaiting(bool a_wait);
		void Summon(RE::FormID a_ref);
		void SummonAll();
		void StopAllCombat();                // calm followers and whoever is fighting you or them
		void SetHomeHere(RE::FormID a_ref);  // home = where you're standing
		void RefreshPackages(RE::FormID a_ref);  // re-pick follow behaviour (e.g. horse given or taken)
		void ClearHome(RE::FormID a_ref);    // back to their own home
		void CopyHome(RE::FormID a_from, const std::vector<RE::FormID>& a_to);
		void OpenInventory(RE::FormID a_ref);
		void PayNow(RE::FormID a_ref);
		void Apply(Follower& a_f);           // combat, speed, outfit
		void Update();                       // 1 Hz tick
		void OnDeath(RE::Actor* a_actor);
		void ReapplyAll();                   // after load
		void OnPlayerCellChange(bool a_interior);  // interior follower limit
		void AdoptVanillaFollower();         // checks DialogueFollower's FollowerAlias

		// --- Any thread (lock first) ----------------------------------------
		[[nodiscard]] bool        IsManaged(RE::FormID a_ref) const;
		[[nodiscard]] Follower*   Find(RE::FormID a_ref);
		[[nodiscard]] std::vector<Follower>&       List() { return list_; }
		[[nodiscard]] std::vector<FormerFollower>& Former() { return former_; }
		[[nodiscard]] std::size_t Count() const { return list_.size(); }

		// Player-side vanilla training limit (5 per level)
		std::uint16_t trainLevel{ 0 };
		std::int32_t  trainCount{ 0 };

		// Serialization
		void Save(SKSE::SerializationInterface* a_intfc);
		void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length);
		void Revert();

	private:
		void CaptureOriginals(Follower& a_f, RE::Actor* a_actor);
		void RestoreOriginals(Follower& a_f, RE::Actor* a_actor);
		void ApplyPackages(Follower& a_f, RE::Actor* a_actor);
		void ClearPackages(RE::Actor* a_actor);
		bool SteeredByOtherMod(RE::Actor* a_actor) const;
		void SetSpeed(RE::Actor* a_actor, float a_speedMult);
		void TickMovement(Follower& a_f, RE::Actor* a_actor, RE::PlayerCharacter* a_player);
		void TeleportBehind(RE::Actor* a_actor, RE::PlayerCharacter* a_player);
		void TickRecharge(Follower& a_f, RE::Actor* a_actor);
		void TickSalary(Follower& a_f, RE::Actor* a_actor, float a_now);

		mutable std::recursive_mutex lock_;
		std::vector<Follower>        list_;
		std::vector<FormerFollower>  former_;
		std::uint32_t                tick_{ 0 };
	};

	void Notify(Note a_kind, const std::string& a_msg);
	// Takes gold from the player (to the follower if goldToFollower), with sound + notification.
	bool PayGold(std::int32_t a_amount, RE::Actor* a_recipient, std::string_view a_what);
	float GameDaysPassed();
}
