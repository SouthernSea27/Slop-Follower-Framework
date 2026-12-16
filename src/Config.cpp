#include "Config.h"
#include "Forms.h"
#include "Horses.h"

namespace SFF
{
	Settings& Config()
	{
		static Settings s;
		return s;
	}

	std::filesystem::path ConfigPath()
	{
		return std::filesystem::path("Data/SKSE/Plugins/SFF.ini");
	}

	namespace
	{
		using KV = std::map<std::string, std::string, std::less<>>;

		std::string Trim(std::string s)
		{
			auto issp = [](unsigned char c) { return std::isspace(c) != 0; };
			while (!s.empty() && issp(s.front())) s.erase(s.begin());
			while (!s.empty() && issp(s.back())) s.pop_back();
			return s;
		}

		KV ReadIni(const std::filesystem::path& a_path)
		{
			KV kv;
			std::ifstream in(a_path);
			std::string line, section;
			while (std::getline(in, line)) {
				line = Trim(line);
				if (line.empty() || line[0] == ';' || line[0] == '#') continue;
				if (line.front() == '[' && line.back() == ']') {
					section = line.substr(1, line.size() - 2);
					continue;
				}
				auto eq = line.find('=');
				if (eq == std::string::npos) continue;
				auto key = Trim(line.substr(0, eq));
				auto val = Trim(line.substr(eq + 1));
				if (auto sc = val.find(';'); sc != std::string::npos) val = Trim(val.substr(0, sc));
				kv[section + "." + key] = val;
			}
			return kv;
		}

		void Get(const KV& kv, std::string_view k, bool& v)
		{
			if (auto it = kv.find(k); it != kv.end()) v = (it->second == "1" || it->second == "true" || it->second == "True");
		}
		void Get(const KV& kv, std::string_view k, std::int32_t& v)
		{
			if (auto it = kv.find(k); it != kv.end()) try { v = std::stoi(it->second, nullptr, 0); } catch (...) {}
		}
		void Get(const KV& kv, std::string_view k, std::uint32_t& v)
		{
			if (auto it = kv.find(k); it != kv.end()) try { v = static_cast<std::uint32_t>(std::stoul(it->second, nullptr, 0)); } catch (...) {}
		}
		void Get(const KV& kv, std::string_view k, float& v)
		{
			if (auto it = kv.find(k); it != kv.end()) try { v = std::stof(it->second); } catch (...) {}
		}
		template <class E>
		void GetEnum(const KV& kv, std::string_view k, E& v)
		{
			auto i = static_cast<std::int32_t>(v);
			Get(kv, k, i);
			v = static_cast<E>(i);
		}
	}

	void Settings::Load()
	{
		const auto kv = ReadIni(ConfigPath());
		if (kv.empty()) {
			logger::info("No SFF.ini found, using defaults");
			Save();
			return;
		}
		Get(kv, "Roster.MaxFollowers", maxFollowers);
		Get(kv, "Roster.AdoptVanillaRecruits", adoptVanillaRecruits);
		Get(kv, "Roster.ActivationMenu", activationMenu);
		Get(kv, "Roster.ActivationMenuStyle", activationMenuStyle);
		Get(kv, "Roster.Notifications", notifications);
		for (std::size_t i = 0; i < notes.size(); ++i) Get(kv, std::string("Notifications.") + NoteKeys[i], notes[i]);

		Get(kv, "Movement.FollowerSpacing", followerSpacing);
		Get(kv, "Movement.CatchUp", catchUp);
		Get(kv, "Movement.IdleSandbox", idleSandbox);
		Get(kv, "Protection.EssentialStatus", essentialStatus);
		Get(kv, "Protection.FriendlyFireImmune", friendlyFireImmune);
		Get(kv, "Protection.BlockScriptedKills", blockScriptedKills);
		Get(kv, "Optional.CompatOtherMods", compatOtherMods);
		Get(kv, "Optional.FlyingModSupport", flyingModSupport);
		Get(kv, "Optional.FriendlyFire", friendlyFire);
		Get(kv, "Optional.InteriorLimit", interiorLimit);
		Get(kv, "Optional.InteriorFollowers", interiorFollowers);
		Get(kv, "Optional.RecruitAnyone", recruitAnyone);
		Get(kv, "Optional.GrantRecruitPower", grantRecruitPower);
		Get(kv, "Optional.FormerFollowers", formerFollowers);
		Get(kv, "Optional.SellTrips", sellTrips);
		Get(kv, "Optional.NoTrainingLimits", noTrainingLimits);
		Get(kv, "Optional.HearthfireSupplyRuns", hfSupplyRuns);
		essentialStatus = std::clamp(essentialStatus, 0, static_cast<std::int32_t>(std::size(EssentialNames)) - 1);
		interiorFollowers = std::clamp(interiorFollowers, 0, 99);
		Get(kv, "Movement.CatchUpDistance", catchUpDistance);
		Get(kv, "Movement.CatchUpSpeedMult", catchUpSpeedMult);
		Get(kv, "Movement.AutoTeleport", autoTeleport);
		Get(kv, "Movement.TeleportDistance", teleportDistance);

		Get(kv, "Summon.GrantPower", grantSummonPower);
		Get(kv, "Summon.GrantSpell", grantSummonSpell);
		Get(kv, "Summon.IncludeWaiting", summonIncludesWaiting);
		Get(kv, "Summon.OpenPicker", summonOpensPicker);
		Get(kv, "Training.TeachShouts", teachShouts);
		Get(kv, "Training.TeachShoutsAllowUnrelentingForce", teachShoutsAllowAllyKnockdown);
		Get(kv, "Training.TeachShoutsAllowQuest", teachShoutsAllowQuest);
		Get(kv, "Payments.GoldToFollower", goldToFollower);
		Get(kv, "Interface.WindowOpacity", windowOpacity);
		Get(kv, "Uniform.CostMult", uniformCostMult);
		Get(kv, "Uniform.LockOutfit", uniformLocksOutfit);
		Get(kv, "Interface.HighContrast", highContrast);
		Get(kv, "Interface.AccentColor", accentColor);
		Get(kv, "Interface.SkyUITheme", skyuiTheme);
		auto getSize = [&](const char* a_name, WinSize& a_sz) {
			Get(kv, std::string("Interface.") + a_name + "W", a_sz.w);
			Get(kv, std::string("Interface.") + a_name + "H", a_sz.h);
		};
		getSize("Main", mainSize);
		getSize("Picker", pickerSize);
		getSize("Uniform", uniformSize);
		getSize("Quick", quickSize);
		getSize("QuickSkyUI", quickSkySize);

		Get(kv, "Training.TrainWithFollowers", trainWithFollowers);
		Get(kv, "Training.CostPerLevel", trainingCostPerLevel);
		Get(kv, "Training.VanillaLimit", vanillaTrainingLimit);
		Get(kv, "Training.TeachSkills", teachSkills);
		Get(kv, "Training.TeachPerLevel", teachPerLevel);
		Get(kv, "Training.TeachSpells", teachSpells);
		Get(kv, "Training.TeachSpellsRequireSkill", teachSpellsRequireSkill);

		Get(kv, "Equipment.RechargeEnchantments", rechargeEnchantments);
		Get(kv, "Equipment.RechargeThreshold", rechargeThreshold);

		Get(kv, "Potions.UsePotions", usePotions);
		Get(kv, "Potions.Threshold", potionThreshold);
		Get(kv, "Potions.UseFortify", useFortifyPotions);
		Get(kv, "Optional.EditStats", editStats);
		Get(kv, "Optional.StopCombatButton", stopCombatButton);
		Get(kv, "Optional.HudWidget", hudWidget);
		Get(kv, "Optional.HudCorner", hudCorner);
		Get(kv, "Optional.HudOffsetX", hudOffsetX);
		Get(kv, "Optional.HudOffsetY", hudOffsetY);
		Get(kv, "Optional.HudBarWidth", hudBarWidth);
		Get(kv, "Optional.HudBackgroundOpacity", hudBgOpacity);
		Get(kv, "Optional.HudAutoHide", hudAutoHide);
		Get(kv, "Optional.HudHideDelay", hudHideDelay);
		Get(kv, "Optional.HudShowSalary", hudShowSalary);
		Get(kv, "Optional.HudShowResistances", hudShowResists);
		Get(kv, "Optional.HudShowHome", hudShowHome);
		Get(kv, "Optional.FollowerHorses", followerHorses);
		Get(kv, "Salary.Enabled", salary);
		GetEnum(kv, "Salary.Scope", salaryScope);
		Get(kv, "Salary.PeriodDays", salaryPeriodDays);
		Get(kv, "Salary.Base", salaryBase);
		Get(kv, "Salary.PerLevel", salaryPerLevel);
		Get(kv, "Salary.GracePeriods", salaryGracePeriods);
		Get(kv, "Salary.LeaveWhenUnpaid", leaveWhenUnpaid);

		Get(kv, "Hotkeys.Menu", menuHotkey.key);
		Get(kv, "Hotkeys.MenuModifier", menuHotkey.modifier);
		Get(kv, "Hotkeys.SummonAll", summonHotkey.key);
		Get(kv, "Hotkeys.SummonAllModifier", summonHotkey.modifier);
		Get(kv, "Hotkeys.HudToggle", hudHotkey.key);
		Get(kv, "Hotkeys.HudToggleModifier", hudHotkey.modifier);
		Get(kv, "Hotkeys.Recruit", recruitHotkey.key);
		Get(kv, "Hotkeys.RecruitModifier", recruitHotkey.modifier);

		maxFollowers = std::clamp(maxFollowers, 1, 100);
		activationMenuStyle = std::clamp(activationMenuStyle, 0, 1);  // old UIExtensions styles (1, 2) -> SkyUI look
		windowOpacity = std::clamp(windowOpacity, 0.2f, 1.0f);
		accentColor &= 0xFFFFFF;
		uniformCostMult = std::clamp(uniformCostMult, 0.0f, 5.0f);
		rechargeThreshold = std::clamp(rechargeThreshold, 0.05f, 0.95f);
		salaryPeriodDays = std::max(1, salaryPeriodDays);
		potionThreshold = std::clamp(potionThreshold, 0.05f, 0.95f);
		hudCorner = std::clamp(hudCorner, 0, 3);
		hudOffsetX = std::clamp(hudOffsetX, 0.0f, 2000.0f);
		hudOffsetY = std::clamp(hudOffsetY, 0.0f, 2000.0f);
		hudBarWidth = std::clamp(hudBarWidth, 60.0f, 400.0f);
		hudBgOpacity = std::clamp(hudBgOpacity, 0.0f, 1.0f);
		hudHideDelay = std::clamp(hudHideDelay, 1.0f, 120.0f);
		logger::info("SFF.ini loaded");
	}

	void Settings::Save() const
	{
		std::error_code ec;
		std::filesystem::create_directories(ConfigPath().parent_path(), ec);
		std::ofstream o(ConfigPath(), std::ios::trunc);
		if (!o) {
			logger::error("Could not write {}", ConfigPath().string());
			return;
		}
		auto b = [](bool v) { return v ? "1" : "0"; };
		o << "; Slop Follower Framework settings. Edited in-game via SKSE Menu Framework.\n\n";
		o << "[Roster]\n"
		  << "MaxFollowers=" << maxFollowers << " ; 1-100\n"
		  << "AdoptVanillaRecruits=" << b(adoptVanillaRecruits) << "\n"
		  << "ActivationMenu=" << b(activationMenu) << " ; E on a follower opens their menu\n"
		  << "ActivationMenuStyle=" << activationMenuStyle << " ; 0 framework window, 1 SkyUI look\n"
		  << "Notifications=" << b(notifications) << " ; master switch\n\n";
		o << "[Notifications]\n";
		for (std::size_t i = 0; i < notes.size(); ++i) o << NoteKeys[i] << "=" << b(notes[i]) << " ; " << NoteLabels[i] << "\n";
		o << "\n";
		o << "[Movement]\n"
		  << "FollowerSpacing=" << followerSpacing << "\n"
		  << "CatchUp=" << b(catchUp) << "\n"
		  << "CatchUpDistance=" << catchUpDistance << "\n"
		  << "CatchUpSpeedMult=" << catchUpSpeedMult << "\n"
		  << "AutoTeleport=" << b(autoTeleport) << "\n"
		  << "TeleportDistance=" << teleportDistance << "\n"
		  << "IdleSandbox=" << b(idleSandbox) << " ; wander while you stand still\n\n";
		o << "[Protection]\n"
		  << "EssentialStatus=" << essentialStatus << " ; 0 NPC default, 1 essential, 2 protected, 3 mortal\n"
		  << "FriendlyFireImmune=" << b(friendlyFireImmune) << " ; default, needs Optional.FriendlyFire\n"
		  << "BlockScriptedKills=" << b(blockScriptedKills) << " ; essential followers can't be killed by other mods' scripts either\n\n";
		o << "[Summon]\n"
		  << "GrantPower=" << b(grantSummonPower) << "\n"
		  << "GrantSpell=" << b(grantSummonSpell) << "\n"
		  << "IncludeWaiting=" << b(summonIncludesWaiting) << "\n"
		  << "OpenPicker=" << b(summonOpensPicker) << " ; power/hotkey open a picker\n\n";
		o << "[Training]\n"
		  << "TrainWithFollowers=" << b(trainWithFollowers) << "\n"
		  << "CostPerLevel=" << trainingCostPerLevel << "\n"
		  << "VanillaLimit=" << b(vanillaTrainingLimit) << "\n"
		  << "TeachSkills=" << b(teachSkills) << "\n"
		  << "TeachPerLevel=" << teachPerLevel << "\n"
		  << "TeachSpells=" << b(teachSpells) << "\n"
		  << "TeachSpellsRequireSkill=" << b(teachSpellsRequireSkill) << "\n"
		  << "TeachShouts=" << b(teachShouts) << " ; experimental\n"
		  << "TeachShoutsAllowUnrelentingForce=" << b(teachShoutsAllowAllyKnockdown) << "\n"
		  << "TeachShoutsAllowQuest=" << b(teachShoutsAllowQuest) << " ; risky\n\n";
		o << "[Payments]\n"
		  << "GoldToFollower=" << b(goldToFollower) << " ; 0 = gold is spent, 1 = follower keeps it\n\n";
		o << "[Uniform]\n"
		  << "CostMult=" << uniformCostMult << " ; gold per copy = item value x this, 0 = free\n"
		  << "LockOutfit=" << b(uniformLocksOutfit) << "\n\n";
		o << "[Interface]\n"
		  << "WindowOpacity=" << windowOpacity << "\n"
		  << "HighContrast=" << b(highContrast) << "\n"
		  << "AccentColor=0x" << std::hex << accentColor << std::dec << " ; RGB for high-contrast controls\n"
		  << "SkyUITheme=" << b(skyuiTheme) << " ; SkyUI look for all windows\n"
		  << "; window sizes in pixels, 0 = default\n";
		auto putSize = [&](const char* a_name, const WinSize& a_sz) {
			o << a_name << "W=" << a_sz.w << "\n" << a_name << "H=" << a_sz.h << "\n";
		};
		putSize("Main", mainSize);
		putSize("Picker", pickerSize);
		putSize("Uniform", uniformSize);
		putSize("Quick", quickSize);
		putSize("QuickSkyUI", quickSkySize);
		o << "\n";
		o << "[Equipment]\n"
		  << "RechargeEnchantments=" << b(rechargeEnchantments) << "\n"
		  << "RechargeThreshold=" << rechargeThreshold << "\n\n";
		o << "[Potions]\n"
		  << "UsePotions=" << b(usePotions) << " ; restore health/magicka/stamina when low\n"
		  << "Threshold=" << potionThreshold << " ; drink below this fraction\n"
		  << "UseFortify=" << b(useFortifyPotions) << " ; fortify potions during combat\n\n";
		o << "[Optional]\n"
		  << "EditStats=" << b(editStats) << "\n"
		  << "StopCombatButton=" << b(stopCombatButton) << " ; in the call followers menu\n"
		  << "HudWidget=" << b(hudWidget) << "\n"
		  << "HudCorner=" << hudCorner << " ; 0 top left, 1 top right, 2 bottom left, 3 bottom right\n"
		  << "HudOffsetX=" << hudOffsetX << "\n"
		  << "HudOffsetY=" << hudOffsetY << "\n"
		  << "HudBarWidth=" << hudBarWidth << "\n"
		  << "HudBackgroundOpacity=" << hudBgOpacity << " ; 0-1\n"
		  << "HudAutoHide=" << b(hudAutoHide) << " ; hide after HudHideDelay seconds, show again when health/magicka/stamina change\n"
		  << "HudHideDelay=" << hudHideDelay << "\n"
		  << "HudShowSalary=" << b(hudShowSalary) << "\n"
		  << "HudShowResistances=" << b(hudShowResists) << "\n"
		  << "HudShowHome=" << b(hudShowHome) << "\n"
		  << "FollowerHorses=" << b(followerHorses) << "\n"
		  << "CompatOtherMods=" << b(compatOtherMods) << " ; step aside for Walk With Me and similar mods\n"
		  << "FlyingModSupport=" << b(flyingModSupport) << " ; don't auto-teleport followers into midair while gliding or flying\n"
		  << "FriendlyFire=" << b(friendlyFire) << " ; friendly fire protection\n"
		  << "InteriorLimit=" << b(interiorLimit) << " ; experimental\n"
		  << "InteriorFollowers=" << interiorFollowers << "\n"
		  << "RecruitAnyone=" << b(recruitAnyone) << " ; recruit any NPC with a hotkey or the Recruit power\n"
		  << "GrantRecruitPower=" << b(grantRecruitPower) << "\n"
		  << "FormerFollowers=" << b(formerFollowers) << " ; list dismissed followers on the Followers tab for quick re-recruiting\n"
		  << "SellTrips=" << b(sellTrips) << " ; send followers to a city to sell loot\n"
		  << "NoTrainingLimits=" << b(noTrainingLimits) << " ; cheat: no limits on training or teaching, gold costs unchanged\n"
		  << "HearthfireSupplyRuns=" << b(hfSupplyRuns) << " ; cheat: send followers to buy Hearthfire building materials\n\n";
		o << "[Salary]\n"
		  << "Enabled=" << b(salary) << "\n"
		  << "Scope=" << static_cast<std::int32_t>(salaryScope) << " ; 0 all, 1 hirelings only, 2 non-hirelings\n"
		  << "PeriodDays=" << salaryPeriodDays << "\n"
		  << "Base=" << salaryBase << "\n"
		  << "PerLevel=" << salaryPerLevel << "\n"
		  << "GracePeriods=" << salaryGracePeriods << "\n"
		  << "LeaveWhenUnpaid=" << b(leaveWhenUnpaid) << "\n\n";
		o << "[Hotkeys]\n"
		  << "; DirectInput scan codes in hex, 0 = unbound. Modifier = key held before the main key.\n"
		  << std::hex
		  << "Menu=0x" << menuHotkey.key << " ; " << Keys::ToString(menuHotkey) << "\n"
		  << "MenuModifier=0x" << menuHotkey.modifier << "\n"
		  << "SummonAll=0x" << summonHotkey.key << " ; " << Keys::ToString(summonHotkey) << "\n"
		  << "SummonAllModifier=0x" << summonHotkey.modifier << "\n"
		  << "HudToggle=0x" << hudHotkey.key << " ; " << Keys::ToString(hudHotkey) << "\n"
		  << "HudToggleModifier=0x" << hudHotkey.modifier << "\n"
		  << "Recruit=0x" << recruitHotkey.key << " ; " << Keys::ToString(recruitHotkey) << " (needs Optional.RecruitAnyone)\n"
		  << "RecruitModifier=0x" << recruitHotkey.modifier << "\n"
		  << std::dec;
	}

	void Settings::ApplyToGame() const
	{
		auto& f = Forms::Get();

		if (auto* gs = RE::GameSettingCollection::GetSingleton()) {
			if (auto* s = gs->GetSetting("fFollowSpaceBetweenFollowers")) {
				s->data.f = followerSpacing;
			}
		}

		if (auto* player = RE::PlayerCharacter::GetSingleton()) {
			auto grant = [player](RE::SpellItem* a_spell, bool a_want) {
				if (!a_spell) return;
				const bool has = player->HasSpell(a_spell);
				if (a_want && !has) {
					player->AddSpell(a_spell);
				} else if (!a_want && has) {
					player->RemoveSpell(a_spell);
				}
			};
			grant(f.summonPower, grantSummonPower);
			grant(f.summonSpell, grantSummonSpell);
			grant(f.recruitPower, recruitAnyone && grantRecruitPower);
		}
		Horses::Sync();
	}
}
