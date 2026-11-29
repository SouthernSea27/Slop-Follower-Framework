#include "Forms.h"

namespace SFF::Forms
{
	Resolved& Get()
	{
		static Resolved r;
		return r;
	}

	template <class T>
	static T* LookupVanilla(RE::FormID a_id)
	{
		auto* form = RE::TESForm::LookupByID<T>(a_id);
		if (!form) {
			logger::warn("Vanilla form {:08X} not found", a_id);
		}
		return form;
	}

	namespace
	{
		// Vanilla Skyrim.esm combat styles behind each Combat style choice.
		void ResolveCombatStyles(Resolved& r)
		{
			using C = CombatStyleChoice;
			struct Entry { C choice; RE::FormID id; const char* edid; };
			static constexpr Entry table[] = {
				{ C::kArcher,      0x0003BE1D, "csHumanMissile" },
				{ C::kMage,        0x0003BE1C, "csHumanMagic" },
				{ C::kWarrior,     0x0003DECE, "csHumanBoss1H" },
				{ C::kKnight,      0x0003CF5A, "csHumanTankLvl1" },
				{ C::kBarbarian,   0x0003D2C8, "csHumanBerserkerLvl1" },
				{ C::kDualWielder, 0x000F960C, "csThalmorMeleeDual" },
				{ C::kSpellsword,  0x00107812, "csSpellsword" },
				{ C::kTwoHander,      0x0003DECF, "csHumanBoss2H" },
				{ C::kAssassin,       0x001051F9, "csWEAssassinMelee" },
				{ C::kAssassinRanged, 0x001051FA, "csWEAssassinMissile" },
				{ C::kThief,          0x00103509, "csWEThiefMelee" },
				{ C::kThiefRanged,    0x0010350A, "csWEThiefMissile" },
				{ C::kBrawler,        0x0010555D, "csWEBrawler" },
				{ C::kConjurer,       0x0010554E, "csWERangedConjurer" },
				{ C::kStaffMage,      0x0010611C, "csWEMageShieldStaff" },
				{ C::kWarlock,        0x00044CD0, "csWarlock" },
			};
			for (const auto& e : table) {
				auto* cs = RE::TESForm::LookupByID<RE::TESCombatStyle>(e.id);
				r.combatStyles[static_cast<int>(e.choice)] = cs;
				if (cs) {
					logger::info("Combat style '{}': {} ({:08X})", CombatStyleNames[static_cast<int>(e.choice)], e.edid, e.id);
				} else {
					logger::warn("Combat style '{}': {} ({:08X}) not found; NPC default is used instead",
						CombatStyleNames[static_cast<int>(e.choice)], e.edid, e.id);
				}
			}
		}
	}

	RE::TESCombatStyle* StyleFor(std::int32_t a_choice)
	{
		if (a_choice <= 0 || a_choice >= static_cast<std::int32_t>(CombatStyleChoice::kTotal)) return nullptr;
		return Get().combatStyles[a_choice];
	}

	bool Load()
	{
		auto& r = Get();
		auto* dh = RE::TESDataHandler::GetSingleton();

		r.dialogueFollower = LookupVanilla<RE::TESQuest>(Vanilla::DialogueFollower);
		r.currentFollowerFaction = LookupVanilla<RE::TESFaction>(Vanilla::CurrentFollowerFaction);
		r.potentialFollowerFaction = LookupVanilla<RE::TESFaction>(Vanilla::PotentialFollowerFaction);
		r.dismissedFollowerFaction = LookupVanilla<RE::TESFaction>(Vanilla::DismissedFollowerFaction);
		r.currentHireling = LookupVanilla<RE::TESFaction>(Vanilla::CurrentHireling);
		r.playerFollowerCount = LookupVanilla<RE::TESGlobal>(Vanilla::PlayerFollowerCount);
		r.followPackage = LookupVanilla<RE::TESPackage>(Vanilla::PlayerFollowerPackage);
		r.sandboxPackage = LookupVanilla<RE::TESPackage>(Vanilla::SandboxCurrentLocation1024);
		r.gold = LookupVanilla<RE::TESBoundObject>(Vanilla::Gold001);
		ResolveCombatStyles(r);

		if (!dh || !dh->LookupModByName(PluginName)) {
			logger::error("{} is not loaded; dialogue, faction and summon power are unavailable", PluginName);
			r.pluginLoaded = false;
			return false;
		}

		auto look = [&]<class T>(RE::FormID a_local) -> T* {
			auto* f = dh->LookupForm<T>(a_local, PluginName);
			if (!f) {
				logger::error("{}: form {:03X} missing or wrong type", PluginName, a_local);
			}
			return f;
		};

		r.managedFaction = look.template operator()<RE::TESFaction>(Local::ManagedFaction);
		r.dialogueQuest = look.template operator()<RE::TESQuest>(Local::DialogueQuest);
		r.summonEffect = look.template operator()<RE::EffectSetting>(Local::SummonEffect);
		r.summonPower = look.template operator()<RE::SpellItem>(Local::SummonPower);
		r.summonEffectSpell = look.template operator()<RE::EffectSetting>(Local::SummonEffectSpell);
		r.summonSpell = look.template operator()<RE::SpellItem>(Local::SummonSpell);
		r.recruitEffect = look.template operator()<RE::EffectSetting>(Local::RecruitEffect);
		r.recruitPower = look.template operator()<RE::SpellItem>(Local::RecruitPower);
		r.saleChest = look.template operator()<RE::TESObjectCONT>(Local::SaleChest);
		r.uniformChest = look.template operator()<RE::TESObjectCONT>(Local::UniformChest);
		r.emptyOutfit = look.template operator()<RE::BGSOutfit>(Local::EmptyOutfit);
		r.followRidingPackage = look.template operator()<RE::TESPackage>(Local::FollowRidingPackage);

		r.pluginLoaded = r.managedFaction != nullptr;
		logger::info("Forms resolved (plugin loaded: {})", r.pluginLoaded);
		return r.pluginLoaded;
	}
}
