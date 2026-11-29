#pragma once

#include "Config.h"

// All forms SFF touches, resolved once at kDataLoaded.
namespace SFF::Forms
{
	inline constexpr auto PluginName = "SFF.esp"sv;

	// SFF.esp local FormIDs (ESL range)
	namespace Local
	{
		inline constexpr RE::FormID ManagedFaction = 0x801;
		inline constexpr RE::FormID DialogueQuest = 0x802;
		inline constexpr RE::FormID SummonEffect = 0x812;
		inline constexpr RE::FormID SummonPower = 0x813;
		inline constexpr RE::FormID EmptyOutfit = 0x814;
		inline constexpr RE::FormID FollowRidingPackage = 0x818;  // PlayerFollowerPackage copy with "Ride Horse?" on
		inline constexpr RE::FormID SummonEffectSpell = 0x816;
		inline constexpr RE::FormID SummonSpell = 0x817;
		inline constexpr RE::FormID RecruitEffect = 0x819;
		inline constexpr RE::FormID RecruitPower = 0x81A;
		inline constexpr RE::FormID SaleChest = 0x81B;     // container base: loot to sell
		inline constexpr RE::FormID UniformChest = 0x81C;  // container base: party uniform
	}

	// Skyrim.esm FormIDs (from Mutagen.Bethesda.FormKeys.SkyrimSE)
	namespace Vanilla
	{
		inline constexpr RE::FormID DialogueFollower = 0x000750BA;
		inline constexpr RE::FormID CurrentFollowerFaction = 0x0005C84E;
		inline constexpr RE::FormID PotentialFollowerFaction = 0x0005C84D;
		inline constexpr RE::FormID DismissedFollowerFaction = 0x0005C84C;
		inline constexpr RE::FormID CurrentHireling = 0x000BD738;
		inline constexpr RE::FormID PlayerFollowerCount = 0x000BCC98;
		inline constexpr RE::FormID PlayerFollowerPackage = 0x0005C84B;
		inline constexpr RE::FormID PlayerFollowerCombatOverridePackage = 0x0005C851;
		inline constexpr RE::FormID FollowerPackageTemplate = 0x000D530D;
		inline constexpr RE::FormID PlayerFollowerCombatOverridePackageList = 0x0005C852;
		inline constexpr RE::FormID SandboxCurrentLocation1024 = 0x000BFB6B;
		inline constexpr RE::FormID DialogueFollowerFollowTopic = 0x00075083;
		inline constexpr RE::FormID DialogueFollowerWaitTopic = 0x00075084;
		inline constexpr RE::FormID DialogueFollowerTradeTopic = 0x00060020;
		inline constexpr RE::FormID DialogueFollowerDismissTopic = 0x0005C80C;
		inline constexpr RE::FormID Gold001 = 0x0000000F;

	}

	struct Resolved
	{
		// SFF.esp
		RE::TESFaction*      managedFaction{ nullptr };
		RE::TESQuest*        dialogueQuest{ nullptr };
		RE::EffectSetting*   summonEffect{ nullptr };
		RE::SpellItem*       summonPower{ nullptr };
		RE::EffectSetting*   summonEffectSpell{ nullptr };
		RE::SpellItem*       summonSpell{ nullptr };
		RE::EffectSetting*   recruitEffect{ nullptr };  // optional: recruit anyone
		RE::SpellItem*       recruitPower{ nullptr };
		RE::TESBoundObject*  saleChest{ nullptr };
		RE::TESBoundObject*  uniformChest{ nullptr };
		RE::BGSOutfit*       emptyOutfit{ nullptr };

		// Skyrim.esm
		RE::TESQuest*        dialogueFollower{ nullptr };
		RE::TESFaction*      currentFollowerFaction{ nullptr };
		RE::TESFaction*      potentialFollowerFaction{ nullptr };
		RE::TESFaction*      dismissedFollowerFaction{ nullptr };
		RE::TESFaction*      currentHireling{ nullptr };
		RE::TESGlobal*       playerFollowerCount{ nullptr };
		RE::TESPackage*      followPackage{ nullptr };
		RE::TESPackage*      followRidingPackage{ nullptr };  // SFF.esp
		RE::TESPackage*      sandboxPackage{ nullptr };
		RE::TESBoundObject*  gold{ nullptr };
		// Vanilla combat style used for each CombatStyleChoice (index 0 unused)
		RE::TESCombatStyle*  combatStyles[static_cast<int>(CombatStyleChoice::kTotal)]{};

		bool pluginLoaded{ false };
	};

	Resolved&   Get();
	bool        Load();  // returns false if SFF.esp is missing
	RE::TESCombatStyle* StyleFor(std::int32_t a_choice);
}
