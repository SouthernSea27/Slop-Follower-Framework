#pragma once

#include "Keys.h"

namespace SFF
{
	// Combat settings are stored as list indices; 0 always means "NPC default".
	// Aggression and Confidence map index-1 onto the vanilla actor value.
	inline constexpr const char* AggressionNames[] = {
		"NPC default", "Unaggressive", "Aggressive", "Very Aggressive", "Frenzied"
	};
	inline constexpr const char* ConfidenceNames[] = {
		"NPC default", "Cowardly", "Cautious", "Average", "Brave", "Foolhardy"
	};

	enum class CombatStyleChoice : std::int32_t
	{
		kDefault = 0,
		kArcher,
		kMage,
		kWarrior,
		kKnight,
		kBarbarian,
		kDualWielder,
		kSpellsword,
		kTwoHander,
		kAssassin,
		kAssassinRanged,
		kThief,
		kThiefRanged,
		kBrawler,
		kConjurer,
		kStaffMage,
		kWarlock,
		kTotal
	};
	inline constexpr const char* CombatStyleNames[] = {
		"NPC default", "Archer", "Mage", "Warrior", "Knight (sword and shield)", "Barbarian", "Dual wielder", "Spellsword",
		"Two-hander", "Assassin", "Assassin (ranged)", "Thief", "Thief (ranged)", "Brawler (unarmed)", "Conjurer",
		"Staff mage", "Warlock"
	};
	static_assert(std::size(CombatStyleNames) == static_cast<std::size_t>(CombatStyleChoice::kTotal));

	// Notification kinds, each switchable on the Settings tab.
	enum class Note : std::int32_t
	{
		kRoster = 0,  // joining, leaving, follower limit
		kDeath,
		kSummon,
		kGold,
		kWages,
		kTraining,
		kRecharge,
		kUniform,
		kHome,
		kHorses,
		kCombat,
		kHud,
		kTotal,
		kAlways = 100  // warnings that are always shown
	};
	inline constexpr const char* NoteKeys[] = { "Roster", "Death", "Summon", "Gold", "Wages", "Training", "Recharge", "Uniform", "Home", "Horses", "Combat", "Hud" };
	inline constexpr const char* NoteLabels[] = {
		"Followers joining or leaving", "Follower deaths", "Calling followers", "Gold spent", "Wages",
		"Training and teaching", "Weapon recharges", "Party uniform", "Home changes", "Horses", "Stop combat", "HUD shown or hidden"
	};
	static_assert(std::size(NoteKeys) == static_cast<std::size_t>(Note::kTotal) && std::size(NoteLabels) == static_cast<std::size_t>(Note::kTotal));

	// Essential/protected status. Per follower, index 0 means "use the global setting".
	inline constexpr const char* EssentialNames[] = { "NPC default", "Essential", "Protected", "Mortal" };
	inline constexpr const char* EssentialFollowerNames[] = { "Use global setting", "NPC default", "Essential", "Protected", "Mortal" };
	inline constexpr const char* FriendlyFireFollowerNames[] = { "Use global setting", "Immune", "Not immune" };

	enum class SalaryScope : std::int32_t
	{
		kAll = 0,
		kHirelingsOnly,
		kNonHirelings
	};

	struct Settings
	{
		// Roster
		std::int32_t maxFollowers{ 10 };  // 1..100
		bool         adoptVanillaRecruits{ true };
		bool         activationMenu{ true };   // E on a follower opens the quick menu
		std::int32_t activationMenuStyle{ 0 }; // 0 framework window, 1 SkyUI look
		bool         notifications{ true };   // all notifications
		std::array<bool, static_cast<std::size_t>(Note::kTotal)> notes{ true, true, true, true, true, true, true, true, true, true, true, true };
		[[nodiscard]] bool NoteOn(Note a_kind) const
		{
			if (a_kind == Note::kAlways) return true;
			return notifications && notes[static_cast<std::size_t>(a_kind)];
		}

		// Movement
		float        followerSpacing{ 192.0f };  // GMST fFollowSpaceBetweenFollowers (vanilla 192)
		bool         catchUp{ true };
		float        catchUpDistance{ 1024.0f };
		float        catchUpSpeedMult{ 1.6f };
		bool         autoTeleport{ true };
		float        teleportDistance{ 4096.0f };
		bool         idleSandbox{ true };        // wander around while you stand still (off: they stay put)

		// Protection
		std::int32_t essentialStatus{ 0 };       // EssentialNames
		bool         friendlyFireImmune{ true }; // default for followers (needs the optional friendly fire feature)
		bool         blockScriptedKills{ false };// essential followers can't be killed by scripts either (death chance mods)

		// Summon
		bool         grantSummonPower{ true };
		bool         grantSummonSpell{ false };
		bool         summonIncludesWaiting{ false };
		bool         summonOpensPicker{ true };  // power/hotkey open a picker instead of calling everyone

		// Training
		bool         trainWithFollowers{ true };
		std::int32_t trainingCostPerLevel{ 10 };  // gold = cost * current player skill
		bool         vanillaTrainingLimit{ true };  // 5 per character level
		bool         teachSkills{ true };
		std::int32_t teachPerLevel{ 5 };          // per follower per player level
		bool         teachSpells{ true };
		bool         teachSpellsRequireSkill{ true };
		bool         teachShouts{ false };               // experimental
		bool         teachShoutsAllowAllyKnockdown{ false };  // Unrelenting Force
		bool         teachShoutsAllowQuest{ false };          // Call Dragon, Dragonrend, ...

		// Payments
		bool         goldToFollower{ false };  // false: gold is spent (vanilla trainers would keep it)

		// Uniform
		float        uniformCostMult{ 1.0f };   // gold per copy = item value x this (0 = free)
		bool         uniformLocksOutfit{ true };

		// Interface
		float        windowOpacity{ 1.0f };
		bool         highContrast{ true };
		std::uint32_t accentColor{ 0x8CBFFF };  // RGB used for high-contrast controls
		bool         skyuiTheme{ false };       // SkyUI look for all SFF windows

		struct WinSize
		{
			float w{ 0.0f };
			float h{ 0.0f };
		};
		WinSize      mainSize, pickerSize, uniformSize, quickSize, quickSkySize;

		// Equipment
		bool         rechargeEnchantments{ true };
		float        rechargeThreshold{ 0.25f };  // recharge when charge falls below this fraction

		// Potions
		bool         usePotions{ true };          // restore health/magicka/stamina when low
		float        potionThreshold{ 0.4f };     // drink below this fraction
		bool         useFortifyPotions{ true };   // fortify potions during combat

		// Optional
		bool         editStats{ false };          // stat editor on each follower's page
		bool         stopCombatButton{ false };   // "Stop combat" in the call followers menu
		bool         hudWidget{ false };          // follower health/magicka/stamina on the HUD
		std::int32_t hudCorner{ 0 };              // 0 top left, 1 top right, 2 bottom left, 3 bottom right
		float        hudOffsetX{ 40.0f };
		float        hudOffsetY{ 40.0f };
		float        hudBarWidth{ 180.0f };       // HUD units (the HUD is about 1280 wide)
		float        hudBgOpacity{ 0.35f };       // widget background, 0 = none
		bool         hudAutoHide{ false };        // hide after a while, show again when health/magicka/stamina change
		float        hudHideDelay{ 6.0f };        // seconds
		bool         hudShowSalary{ false };
		bool         hudShowResists{ false };
		bool         hudShowHome{ false };
		bool         followerHorses{ false };     // followers ride their own horses
		bool         compatOtherMods{ false };    // step aside when another mod steers a follower (Walk With Me etc.)
		bool         flyingModSupport{ false };   // don't auto-teleport followers into midair while gliding/flying
		bool         friendlyFire{ false };       // friendly fire protection
		bool         interiorLimit{ false };      // experimental: only some followers go into interiors
		std::int32_t interiorFollowers{ 2 };      // how many come inside
		bool         recruitAnyone{ false };      // recruit any NPC with a hotkey or a power
		bool         grantRecruitPower{ true };   // the Recruit power (with recruitAnyone)
		bool         formerFollowers{ false };    // show dismissed followers on the Followers tab for quick re-recruiting
		bool         sellTrips{ false };          // send followers to a city to sell loot
		bool         noTrainingLimits{ false };   // cheat: every follower training/teaching limit off (gold costs stay)
		bool         hfSupplyRuns{ false };       // cheat: send followers to buy Hearthfire building materials

		// Salary
		bool         salary{ false };
		SalaryScope  salaryScope{ SalaryScope::kAll };
		std::int32_t salaryPeriodDays{ 7 };
		std::int32_t salaryBase{ 50 };
		std::int32_t salaryPerLevel{ 5 };
		std::int32_t salaryGracePeriods{ 2 };
		bool         leaveWhenUnpaid{ true };

		// Hotkeys (DirectInput scan codes; optional modifier held first)
		Keys::Hotkey menuHotkey{ 0x41, 0 };  // F7
		Keys::Hotkey summonHotkey{ 0, 0 };
		Keys::Hotkey hudHotkey{ 0x2D, 0 };   // X: show/hide the follower HUD bars
		Keys::Hotkey recruitHotkey{ 0, 0 };  // recruit the NPC under the crosshair (optional feature)

		void Load();
		void Save() const;
		void ApplyToGame() const;  // globals, GMSTs
	};

	Settings& Config();
	std::filesystem::path ConfigPath();
}
