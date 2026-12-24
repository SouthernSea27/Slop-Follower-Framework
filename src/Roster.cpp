#include "Potions.h"
#include "Protection.h"
#include "Selling.h"
#include "Horses.h"
#include "Roster.h"
#include "Forms.h"
#include "Native.h"
#include "Papyrus.h"

namespace SFF
{
	using AV = RE::ActorValue;
	using Mod = RE::ACTOR_VALUE_MODIFIER;

	namespace
	{
		constexpr std::int32_t kFollowPriority = 100;
		constexpr std::int32_t kWaitPriority = 101;
		// While following, the sandbox package sits below the follow package as a fallback
		// for moments when following doesn't apply (you standing still). Without it the
		// engine falls through to the NPC's own packages, which is how housecarls set off
		// for their house for a moment before the follow package took over again.
		constexpr std::int32_t kIdleFallbackPriority = 1;
		constexpr std::size_t  kMaxFormer = 50;  // former followers list, most recent first

		float SoulCharge(RE::SOUL_LEVEL a_level)
		{
			switch (a_level) {
			case RE::SOUL_LEVEL::kPetty:   return 250.0f;
			case RE::SOUL_LEVEL::kLesser:  return 500.0f;
			case RE::SOUL_LEVEL::kCommon:  return 1000.0f;
			case RE::SOUL_LEVEL::kGreater: return 2000.0f;
			case RE::SOUL_LEVEL::kGrand:   return 3000.0f;
			default:                       return 0.0f;
			}
		}

		std::int32_t ItemCount(RE::TESObjectREFR* a_ref, RE::TESBoundObject* a_obj)
		{
			if (!a_ref || !a_obj) return 0;
			auto counts = a_ref->GetInventoryCounts([a_obj](RE::TESBoundObject& o) { return &o == a_obj; });
			auto it = counts.find(a_obj);
			return it != counts.end() ? it->second : 0;
		}

		bool PlayerAirborne(RE::PlayerCharacter* a_player)
		{
			if (!a_player) return false;
			if (a_player->IsInMidair()) return true;
			bool gliding = false;
			if (a_player->GetGraphVariableBool("bParaGliding", gliding) && gliding) return true;
			if (auto* st = a_player->AsActorState()) {
				const auto fly = st->GetFlyState();
				if (fly != RE::FLY_STATE::kNone && fly != RE::FLY_STATE::kPerching) return true;
			}
			return false;
		}
	}

	bool PayGold(std::int32_t a_amount, RE::Actor* a_recipient, std::string_view a_what)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* gold = Forms::Get().gold;
		if (!player || !gold || a_amount <= 0) return a_amount <= 0;
		if (ItemCount(player, gold) < a_amount) return false;
		auto* to = Config().goldToFollower ? a_recipient : nullptr;
		player->RemoveItem(gold, a_amount, RE::ITEM_REMOVE_REASON::kRemove, nullptr, to);
		Native::PlayFormSound(Native::kGoldDownSound);
		const auto name = a_recipient ? std::string(a_recipient->GetDisplayFullName()) : std::string();
		if (Config().NoteOn(Note::kGold)) RE::DebugNotification(fmt::format("{} gold removed ({}{}).", a_amount, a_what, name.empty() ? "" : " - " + name).c_str());
		logger::info("Paid {} gold for {} to {} (kept by follower: {})", a_amount, a_what, name, to != nullptr);
		return true;
	}

	void Notify(Note a_kind, const std::string& a_msg)
	{
		if (Config().NoteOn(a_kind)) {
			RE::DebugNotification(a_msg.c_str());
		}
		logger::info("{}", a_msg);
	}

	float GameDaysPassed()
	{
		auto* cal = RE::Calendar::GetSingleton();
		return cal ? cal->GetDaysPassed() : 0.0f;
	}

	RE::Actor* Follower::Actor() const
	{
		return RE::TESForm::LookupByID<RE::Actor>(refID);
	}

	std::int32_t Follower::EffectiveWage() const
	{
		if (wage >= 0) return wage;
		const auto& c = Config();
		return c.salaryBase + c.salaryPerLevel * static_cast<std::int32_t>(level);
	}

	Roster& Roster::Get()
	{
		static Roster r;
		return r;
	}

	bool Roster::IsManaged(RE::FormID a_ref) const
	{
		std::scoped_lock l(lock_);
		return std::ranges::any_of(list_, [a_ref](const Follower& f) { return f.refID == a_ref; });
	}

	Follower* Roster::Find(RE::FormID a_ref)
	{
		std::scoped_lock l(lock_);
		auto it = std::ranges::find_if(list_, [a_ref](const Follower& f) { return f.refID == a_ref; });
		return it != list_.end() ? std::addressof(*it) : nullptr;
	}

	// ---------------------------------------------------------------- originals

	void Roster::CaptureOriginals(Follower& a_f, RE::Actor* a_actor)
	{
		if (a_f.originalsCaptured) return;
		auto* av = a_actor->AsActorValueOwner();
		a_f.origAggression = av->GetBaseActorValue(AV::kAggression);
		a_f.origConfidence = av->GetBaseActorValue(AV::kConfidence);
		a_f.origAssistance = av->GetBaseActorValue(AV::kAssistance);
		a_f.origSpeedMult = av->GetBaseActorValue(AV::kSpeedMult);
		if (a_f.origSpeedMult <= 0.0f) a_f.origSpeedMult = 100.0f;
		if (auto* npc = a_actor->GetActorBase()) {
			a_f.origCombatStyle = npc->combatStyle ? npc->combatStyle->GetFormID() : 0;
			a_f.origOutfit = npc->defaultOutfit ? npc->defaultOutfit->GetFormID() : 0;
		}
		a_f.originalsCaptured = true;
	}

	void Roster::RestoreOriginals(Follower& a_f, RE::Actor* a_actor)
	{
		if (!a_f.originalsCaptured) return;
		auto* av = a_actor->AsActorValueOwner();
		av->SetBaseActorValue(AV::kAggression, a_f.origAggression);
		av->SetBaseActorValue(AV::kConfidence, a_f.origConfidence);
		av->SetBaseActorValue(AV::kAssistance, a_f.origAssistance);
		SetSpeed(a_actor, a_f.origSpeedMult);
		if (auto* npc = a_actor->GetActorBase()) {
			npc->SetCombatStyle(a_f.origCombatStyle ? RE::TESForm::LookupByID<RE::TESCombatStyle>(a_f.origCombatStyle) : nullptr);
		}
		if (a_f.outfitLocked && a_f.origOutfit) {
			if (auto* outfit = RE::TESForm::LookupByID<RE::BGSOutfit>(a_f.origOutfit)) {
				a_actor->SetDefaultOutfit(outfit, true);
			}
		}
	}

	std::string HomeName(RE::FormID a_home, RE::Actor* a_actor);  // below

	// ---------------------------------------------------------------- AI

	void Roster::ApplyPackages(Follower& a_f, RE::Actor* a_actor)
	{
		auto& forms = Forms::Get();
		if (!forms.followPackage) return;
		const bool wait = a_f.waiting || a_f.heldOutside || a_f.Away();
		if (a_f.yielded) {
			// Another mod is steering them (compatibility option): SFF's packages stay off.
			if (forms.followPackage) Papyrus::CallStatic("ActorUtil", "RemovePackageOverride", a_actor, forms.followPackage);
			if (forms.followRidingPackage) Papyrus::CallStatic("ActorUtil", "RemovePackageOverride", a_actor, forms.followRidingPackage);
			if (forms.sandboxPackage) Papyrus::CallStatic("ActorUtil", "RemovePackageOverride", a_actor, forms.sandboxPackage);
			Native::EvaluateSoon(a_actor->GetFormID());
			return;
		}
		// While you ride, followers with a horse (horses option on) use SFF's copy of the
		// follow behaviour that has riding switched on; otherwise the vanilla one, which
		// makes them get off when you do.
		const bool ride = Config().followerHorses && a_f.horse && forms.followRidingPackage && Horses::Riding();
		auto* follow = ride ? forms.followRidingPackage : forms.followPackage;
		auto* other = follow == forms.followPackage ? forms.followRidingPackage : forms.followPackage;
		if (other) Papyrus::CallStatic("ActorUtil", "RemovePackageOverride", a_actor, other);
		Papyrus::CallStatic("ActorUtil", "AddPackageOverride", a_actor, follow, kFollowPriority, 0);
		if (wait && forms.sandboxPackage) {
			Papyrus::CallStatic("ActorUtil", "RemovePackageOverride", a_actor, forms.sandboxPackage);
			Papyrus::CallStatic("ActorUtil", "AddPackageOverride", a_actor, forms.sandboxPackage, kWaitPriority, 0);
		} else if (forms.sandboxPackage) {
			Papyrus::CallStatic("ActorUtil", "RemovePackageOverride", a_actor, forms.sandboxPackage);
			// No idle fallback while you ride: sandboxing makes a mounted follower get off
			// their horse every time you stop.
			const bool riding = Config().followerHorses && Horses::Riding();
			if (!riding && Config().idleSandbox) Papyrus::CallStatic("ActorUtil", "AddPackageOverride", a_actor, forms.sandboxPackage, kIdleFallbackPriority, 0);
		}
		a_actor->AsActorValueOwner()->SetActorValue(AV::kWaitingForPlayer, wait ? 1.0f : 0.0f);
		Native::EvaluateSoon(a_actor->GetFormID());
	}

	bool Roster::SteeredByOtherMod(RE::Actor* a_actor) const
	{
		// Mods like Walk With Me put the follower in one of their quest aliases with its own
		// AI packages. SFF's package override would win over those, so it steps aside.
		auto* extra = a_actor ? a_actor->extraList.GetByType<RE::ExtraAliasInstanceArray>() : nullptr;
		if (!extra) return false;
		auto& forms = Forms::Get();
		for (auto* data : extra->aliases) {
			if (!data || !data->quest || data->quest == forms.dialogueFollower || data->quest == forms.dialogueQuest) continue;
			if (data->instancedPackages && !data->instancedPackages->empty()) return true;
		}
		return false;
	}

	void Roster::ClearPackages(RE::Actor* a_actor)
	{
		auto& forms = Forms::Get();
		if (forms.followPackage) Papyrus::CallStatic("ActorUtil", "RemovePackageOverride", a_actor, forms.followPackage);
		if (forms.followRidingPackage) Papyrus::CallStatic("ActorUtil", "RemovePackageOverride", a_actor, forms.followRidingPackage);
		if (forms.sandboxPackage) Papyrus::CallStatic("ActorUtil", "RemovePackageOverride", a_actor, forms.sandboxPackage);
		a_actor->AsActorValueOwner()->SetActorValue(AV::kWaitingForPlayer, 0.0f);
		Native::EvaluateSoon(a_actor->GetFormID());
	}

	void Roster::SetSpeed(RE::Actor* a_actor, float a_speedMult)
	{
		auto* av = a_actor->AsActorValueOwner();
		if (std::fabs(av->GetBaseActorValue(AV::kSpeedMult) - a_speedMult) < 0.5f) return;
		av->SetBaseActorValue(AV::kSpeedMult, a_speedMult);
		// SpeedMult only takes effect after the movement controller re-reads
		// carry weight; nudge it.
#if defined(SFF_RUNTIME17) || defined(SFF_VR)
		av->ModBaseActorValue(AV::kCarryWeight, 0.01f);  // 16.10 name of the same function
		av->ModBaseActorValue(AV::kCarryWeight, -0.01f);
#else
		av->ModActorValue(AV::kCarryWeight, 0.01f);
		av->ModActorValue(AV::kCarryWeight, -0.01f);
#endif
	}

	// ---------------------------------------------------------------- apply settings

	void Roster::Apply(Follower& a_f)
	{
		auto* actor = a_f.Actor();
		if (!actor) return;
		auto& forms = Forms::Get();
		auto* av = actor->AsActorValueOwner();
		auto* npc = actor->GetActorBase();

		// Combat: aggression, confidence and combat style are independent; each
		// falls back to the NPC's own value when left on "NPC default".
		const float aggression = a_f.aggression > 0 ? static_cast<float>(a_f.aggression - 1) : a_f.origAggression;
		const float confidence = a_f.confidence > 0 ? static_cast<float>(a_f.confidence - 1) : a_f.origConfidence;
		const float assistance = a_f.origAssistance;
		RE::TESCombatStyle* style = a_f.origCombatStyle ? RE::TESForm::LookupByID<RE::TESCombatStyle>(a_f.origCombatStyle) : nullptr;
		if (auto* chosen = Forms::StyleFor(a_f.combatStyle)) style = chosen;
		av->SetBaseActorValue(AV::kAggression, aggression);
		av->SetBaseActorValue(AV::kConfidence, confidence);
		av->SetBaseActorValue(AV::kAssistance, assistance);
		if (npc && npc->combatStyle != style) {
			npc->SetCombatStyle(style);
		}

		// Speed (catch-up boost is layered on top in TickMovement)
		a_f.boosted = false;
		SetSpeed(actor, a_f.origSpeedMult * a_f.speedPct / 100.0f);

		// Outfit
		if (npc && forms.emptyOutfit) {
			const bool isEmpty = npc->defaultOutfit == forms.emptyOutfit;
			if (a_f.outfitLocked && !isEmpty) {
				actor->SetDefaultOutfit(forms.emptyOutfit, true);
			} else if (!a_f.outfitLocked && isEmpty && a_f.origOutfit) {
				if (auto* outfit = RE::TESForm::LookupByID<RE::BGSOutfit>(a_f.origOutfit)) {
					actor->SetDefaultOutfit(outfit, true);
				}
			}
		}
	}

	// ---------------------------------------------------------------- recruit / dismiss

	bool Roster::Recruit(RE::Actor* a_actor, bool a_fromVanilla)
	{
		std::scoped_lock l(lock_);
		if (!a_actor || a_actor->IsPlayerRef() || a_actor->IsDead()) return false;
		if (IsManaged(a_actor->GetFormID())) return true;

		const auto& cfg = Config();
		auto& forms = Forms::Get();
		if (static_cast<std::int32_t>(list_.size()) >= cfg.maxFollowers) {
			Notify(Note::kRoster, fmt::format("You can't lead more than {} followers.", cfg.maxFollowers));
			return false;
		}
		if (!Papyrus::HasPapyrusUtil()) {
			Notify(Note::kAlways, "SFF: PapyrusUtil is missing, so followers can't follow you. See the Conflicts tab.");
		}

		Follower f;
		f.refID = a_actor->GetFormID();
		f.name = a_actor->GetDisplayFullName();
		f.fromVanilla = a_fromVanilla;
		f.wasHireling = forms.currentHireling && a_actor->IsInFaction(forms.currentHireling);
		f.recruitDay = GameDaysPassed();
		f.lastPaidDay = f.recruitDay;
		f.level = a_actor->GetLevel();
		CaptureOriginals(f, a_actor);

		Native::SetFactionRank(a_actor, forms.dismissedFollowerFaction, -1);
		Native::SetFactionRank(a_actor, forms.managedFaction, 0);
		// Rank 0 in CurrentFollowerFaction (not just membership) is what vanilla
		// checks; it hides the vanilla "Follow me" line and lets other mods see a follower.
		Native::SetFactionRank(a_actor, forms.currentFollowerFaction, 0);
		Native::SetTeammate(a_actor, true);

		list_.push_back(f);
		std::erase_if(former_, [id = f.refID](const FormerFollower& x) { return x.refID == id; });
		auto& added = list_.back();
		ApplyPackages(added, a_actor);
		Apply(added);

		Notify(Note::kRoster, fmt::format("{} is now following you.", added.name));
		return true;
	}

	void Roster::RecruitAnyone(RE::Actor* a_actor)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!Config().recruitAnyone || !a_actor || !player || a_actor->IsPlayerRef()) return;
		const std::string name = a_actor->GetDisplayFullName();
		auto refuse = [&](std::string_view a_why) { Notify(Note::kRoster, fmt::format("{} {}", name, a_why)); };
		if (IsManaged(a_actor->GetFormID())) return refuse("is already following you.");
		if (a_actor->IsDead()) return refuse("is dead.");
		if (a_actor->IsChild()) return refuse("is too young to follow you.");
		if (a_actor->HasKeywordString("ActorTypeHorse")) return refuse("is a horse. Give horses to followers on their page instead.");
		if (a_actor->IsHostileToActor(player) || a_actor->IsInCombat()) return refuse("won't follow you while hostile or fighting.");
		Recruit(a_actor, false);
	}

	bool Roster::Rehire(RE::FormID a_ref)
	{
		std::scoped_lock l(lock_);
		if (!a_ref) return false;
		if (IsManaged(a_ref)) {
			std::erase_if(former_, [a_ref](const FormerFollower& x) { return x.refID == a_ref; });
			return true;
		}
		auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_ref);
		if (!actor || actor->IsDead()) {
			std::string name;
			if (auto it = std::ranges::find_if(former_, [a_ref](const FormerFollower& x) { return x.refID == a_ref; }); it != former_.end()) {
				name = it->name;
				former_.erase(it);
			}
			if (actor && actor->IsDead()) {
				Notify(Note::kRoster, fmt::format("{} has died and can't be recruited.", name.empty() ? std::string(actor->GetDisplayFullName()) : name));
			}
			return false;
		}
		if (!Recruit(actor, false)) return false;
		if (auto* player = RE::PlayerCharacter::GetSingleton()) {
			TeleportBehind(actor, player);
		}
		return true;
	}

	void Roster::ForgetFormer(RE::FormID a_ref)
	{
		std::scoped_lock l(lock_);
		std::erase_if(former_, [a_ref](const FormerFollower& x) { return x.refID == a_ref; });
	}

	void Roster::Dismiss(RE::FormID a_ref, bool a_sendHome, const char* a_reason)
	{
		std::scoped_lock l(lock_);
		auto it = std::ranges::find_if(list_, [a_ref](const Follower& f) { return f.refID == a_ref; });
		if (it == list_.end()) return;

		Follower f = *it;
		list_.erase(it);
		if (f.refID) {
			std::erase_if(former_, [id = f.refID](const FormerFollower& x) { return x.refID == id; });
			former_.insert(former_.begin(), FormerFollower{ f.refID, f.name });
			if (former_.size() > kMaxFormer) former_.resize(kMaxFormer);
		}
		Selling::PayOut(f);
		Horses::Release(f);

		auto* actor = f.Actor();
		if (!actor) return;
		auto& forms = Forms::Get();

		ClearPackages(actor);
		RestoreOriginals(f, actor);
		Protection::Restore(actor);
		Native::SetFactionRank(actor, forms.managedFaction, -1);
		Native::SetFactionRank(actor, forms.currentFollowerFaction, -1);  // vanilla "former follower" rank
		if (forms.currentHireling && actor->IsInFaction(forms.currentHireling)) Native::SetFactionRank(actor, forms.currentHireling, -1);
		Native::SetFactionRank(actor, forms.dismissedFollowerFaction, 0);
		actor->StopCombat();
		Native::SetTeammate(actor, false);
		if (auto* home = f.home ? RE::TESForm::LookupByID<RE::TESObjectREFR>(f.home) : nullptr) {
			// Custom home: go there and stay (the override keeps them sandboxing around it).
			actor->MoveTo(home);
			if (forms.sandboxPackage) Papyrus::CallStatic("ActorUtil", "AddPackageOverride", actor, forms.sandboxPackage, kFollowPriority, 0);
			Native::EvaluateSoon(actor->GetFormID());
		} else if (a_sendHome) {
			Papyrus::CallMethod(actor, "ObjectReference", "MoveToMyEditorLocation");
		}
		Notify(Note::kRoster, a_reason ? fmt::format("{} {}", f.name, a_reason) : fmt::format("{} has left your group.", f.name));
	}

	void Roster::OnDeath(RE::Actor* a_actor)
	{
		if (!a_actor) return;
		std::scoped_lock l(lock_);
		const auto id = a_actor->GetFormID();
		std::erase_if(former_, [id](const FormerFollower& x) { return x.refID == id; });
		auto it = std::ranges::find_if(list_, [id](const Follower& f) { return f.refID == id; });
		if (it == list_.end()) return;
		auto name = it->name;
		Protection::LogDeath(a_actor, *it);
		auto& forms = Forms::Get();
		Native::SetFactionRank(a_actor, forms.managedFaction, -1);
		Native::SetFactionRank(a_actor, forms.currentFollowerFaction, -1);
		Native::SetTeammate(a_actor, false);
		ClearPackages(a_actor);
		Protection::Restore(a_actor);
		Horses::Release(*it);
		list_.erase(it);
		Notify(Note::kDeath, fmt::format("{} has died.", name));
	}

	// ---------------------------------------------------------------- commands

	void Roster::SetWaiting(RE::FormID a_ref, bool a_wait)
	{
		std::scoped_lock l(lock_);
		auto* f = Find(a_ref);
		if (!f) return;
		auto* actor = f->Actor();
		if (!actor) return;
		f->waiting = a_wait;
		if (!a_wait) f->heldOutside = false;
		ApplyPackages(*f, actor);
		Horses::Refresh(*f);
	}

	void Roster::SetAllWaiting(bool a_wait)
	{
		std::scoped_lock l(lock_);
		for (auto& f : list_) {
			if (auto* a = f.Actor()) {
				f.waiting = a_wait;
				if (!a_wait) f.heldOutside = false;
				ApplyPackages(f, a);
				Horses::Refresh(f);
			}
		}
	}

	void Roster::Summon(RE::FormID a_ref)
	{
		std::scoped_lock l(lock_);
		auto* f = Find(a_ref);
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!f || !player) return;
		auto* actor = f->Actor();
		if (!actor || actor->IsDead()) return;
		if (f->Away()) {
			Notify(Note::kSummon, fmt::format("{} is away on a trip to town and can't hear you.", f->name));
			return;
		}
		if (f->waiting || f->heldOutside) {
			f->waiting = false;
			f->heldOutside = false;
			ApplyPackages(*f, actor);
		}
		TeleportBehind(actor, player);
	}

	void Roster::SummonAll()
	{
		std::scoped_lock l(lock_);
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player) return;
		std::int32_t n = 0;
		for (auto& f : list_) {
			if (f.Away() || (f.waiting && !Config().summonIncludesWaiting)) continue;
			auto* actor = f.Actor();
			if (!actor || actor->IsDead()) continue;
			if (f.waiting || f.heldOutside) {
				f.waiting = false;
				f.heldOutside = false;
				ApplyPackages(f, actor);
			}
			TeleportBehind(actor, player);
			++n;
		}
		Notify(Note::kSummon, n ? fmt::format("{} follower{} answered your call.", n, n == 1 ? "" : "s") : "No followers answered your call.");
	}

	void Roster::OpenInventory(RE::FormID a_ref)
	{
		auto* f = Find(a_ref);
		if (!f) return;
		if (auto* actor = f->Actor()) {
#if defined(SFF_RUNTIME17) || defined(SFF_VR)
			Papyrus::CallMethod(actor, "Actor", "OpenInventory", true);  // Papyrus fallback for runtimes without OpenContainer.
#else
			actor->OpenContainer(static_cast<std::int32_t>(RE::ContainerMenu::ContainerMode::kNPCMode));
#endif
		}
	}

	void Roster::PayNow(RE::FormID a_ref)
	{
		std::scoped_lock l(lock_);
		auto* f = Find(a_ref);
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* gold = Forms::Get().gold;
		if (!f || !player || !gold) return;
		auto* actor = f->Actor();
		if (!actor) return;
		const auto wage = f->EffectiveWage();
		if (!PayGold(wage, actor, "wages")) {
			Notify(Note::kWages, fmt::format("You can't afford {}'s wage of {} gold.", f->name, wage));
			return;
		}
		f->lastPaidDay = GameDaysPassed();
		f->unpaidPeriods = 0;
	}

	// ---------------------------------------------------------------- vanilla adoption

	void Roster::AdoptVanillaFollower()
	{
		auto& forms = Forms::Get();
		if (!Config().adoptVanillaRecruits || !forms.dialogueFollower) return;

		RE::BGSRefAlias* alias = nullptr;
		for (auto* base : forms.dialogueFollower->aliases) {
			if (base && base->aliasName == "Follower"sv) {
				alias = skyrim_cast<RE::BGSRefAlias*>(base);
				break;
			}
		}
		if (!alias) return;

		auto& map = forms.dialogueFollower->refAliasMap;
		auto it = map.find(alias->aliasID);
		if (it == map.end()) return;
		auto ref = it->second.get();
		auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
		if (!actor || actor->IsDead()) return;

		const bool known = IsManaged(actor->GetFormID());
		if (!known && static_cast<std::int32_t>(Count()) >= Config().maxFollowers) {
			return;  // roster full: leave them as the vanilla follower
		}

		// Free the vanilla slot so the next NPC can be recruited normally
		// (and so fee mods like Dynamic Mercenary Fees keep working).
		bool cleared = Papyrus::CallAliasMethod(alias, "FollowerAliasScript", "Clear") ||
		               Papyrus::CallAliasMethod(alias, "ReferenceAlias", "Clear");
		if (!cleared) {
			logger::warn("Could not clear DialogueFollower.Follower alias");
			return;
		}
		if (forms.playerFollowerCount) forms.playerFollowerCount->value = 0.0f;
		if (!known) {
			Recruit(actor, true);
		}
	}

	// ---------------------------------------------------------------- periodic

	void Roster::TickMovement(Follower& a_f, RE::Actor* a_actor, RE::PlayerCharacter* a_player)
	{
		const auto& cfg = Config();
		// Compatibility: while another mod steers them, SFF doesn't move, boost or teleport them.
		const bool steered = cfg.compatOtherMods && SteeredByOtherMod(a_actor);
		if (steered != a_f.yielded) {
			a_f.yielded = steered;
			logger::info("{}: {}", a_f.name, steered ? "another mod is steering them, SFF steps aside" : "back under SFF");
			ApplyPackages(a_f, a_actor);
		}
		if (steered) {
			if (a_f.boosted) {
				a_f.boosted = false;
				SetSpeed(a_actor, a_f.origSpeedMult * a_f.speedPct / 100.0f);
			}
			a_f.strandedTicks = 0;
			a_f.offPackageTicks = 0;
			return;
		}
		if (a_f.waiting || a_f.heldOutside || a_f.Away()) {
			if (a_f.boosted) {
				a_f.boosted = false;
				SetSpeed(a_actor, a_f.origSpeedMult * a_f.speedPct / 100.0f);
			}
			return;
		}

		// Mounted: rider and horse move as one, driven by the riding behaviour. Don't
		// boost the rider's speed, re-apply packages or teleport them off the horse.
		if (a_actor->IsOnMount() && a_f.loaded) {
			if (a_f.boosted) {
				a_f.boosted = false;
				SetSpeed(a_actor, a_f.origSpeedMult * a_f.speedPct / 100.0f);
			}
			a_f.strandedTicks = 0;
			a_f.offPackageTicks = 0;
			return;
		}

		const bool sameSpace = a_actor->GetWorldspace() == a_player->GetWorldspace() &&
		                       (a_player->GetWorldspace() || a_actor->GetParentCell() == a_player->GetParentCell());
		const bool combat = a_player->IsInCombat() || a_actor->IsInCombat();

		// Stragglers: only teleport if they're still stuck after a few seconds. Followers
		// normally come through load doors on their own a moment after you; teleporting
		// them instantly interrupted that and dropped them on top of you.
		constexpr int kStrandedSeconds = 6;
		const bool stranded = !a_f.loaded || !sameSpace || a_f.distance > cfg.teleportDistance;
		if (cfg.autoTeleport && stranded && !combat) {
			if (cfg.flyingModSupport && PlayerAirborne(a_player)) {
				// Hold off while the player is gliding or flying; once they land, catch up shortly after.
				a_f.strandedTicks = std::min(a_f.strandedTicks + 1, kStrandedSeconds - 2);
			} else if (++a_f.strandedTicks >= kStrandedSeconds) {
				a_f.strandedTicks = 0;
				TeleportBehind(a_actor, a_player);
				return;
			}
		} else {
			a_f.strandedTicks = 0;
		}

		// Watchdog: if a loaded, idle follower isn't running the follow package, put it back.
		auto& forms = Forms::Get();
		// (Off with the compatibility option: other mods may steer followers with their own overrides.)
		if (forms.followPackage && !cfg.compatOtherMods && a_f.loaded && sameSpace && !combat && a_f.distance > 512.0f) {
			auto* pkg = a_actor->GetCurrentPackage();
			if (pkg != forms.followPackage && (!forms.followRidingPackage || pkg != forms.followRidingPackage)) {  // waiting followers return earlier
				if (++a_f.offPackageTicks >= 3 && tick_ - a_f.lastPackageFix >= 30) {
					logger::info("{} was running package {:08X} instead of following; re-applying follow",
						a_f.name, pkg ? pkg->GetFormID() : 0);
					a_f.offPackageTicks = 0;
					a_f.lastPackageFix = tick_;
					ApplyPackages(a_f, a_actor);
				}
			} else {
				a_f.offPackageTicks = 0;
			}
		}

		if (!cfg.catchUp || a_actor->IsInCombat()) {
			if (a_f.boosted) {
				a_f.boosted = false;
				SetSpeed(a_actor, a_f.origSpeedMult * a_f.speedPct / 100.0f);
			}
			return;
		}
		const float leash = a_f.leashDistance > 0.0f ? a_f.leashDistance : cfg.catchUpDistance;
		const float base = a_f.origSpeedMult * a_f.speedPct / 100.0f;
		if (!a_f.boosted && a_f.distance > leash) {
			a_f.boosted = true;
			SetSpeed(a_actor, base * cfg.catchUpSpeedMult);
		} else if (a_f.boosted && a_f.distance < leash * 0.6f) {
			a_f.boosted = false;
			SetSpeed(a_actor, base);
		}
	}

	void Roster::TeleportBehind(RE::Actor* a_actor, RE::PlayerCharacter* a_player)
	{
		a_actor->MoveTo(a_player);
		// Step back along the player's facing so they don't land on top of you.
		const float z = a_player->GetAngleZ();
		auto pos = a_player->GetPosition();
		pos.x -= std::sin(z) * 160.0f;
		pos.y -= std::cos(z) * 160.0f;
		a_actor->SetPosition(pos, true);
		Native::EvaluateSoon(a_actor->GetFormID());
	}

	void Roster::TickRecharge(Follower& a_f, RE::Actor* a_actor)
	{
		const auto& cfg = Config();
		if (!cfg.rechargeEnchantments || !a_f.recharge) return;

		auto* av = a_actor->AsActorValueOwner();
		auto inv = a_actor->GetInventory();

		struct Gem
		{
			RE::TESSoulGem*    gem;
			RE::ExtraDataList* xList;
			float              charge;
		};
		std::vector<Gem> gems;
		for (auto& [obj, data] : inv) {
			if (!obj || data.first <= 0 || !obj->Is(RE::FormType::SoulGem)) continue;
			auto* gem = obj->As<RE::TESSoulGem>();
			if (gem->HasKeywordString("ReusableSoulGem")) continue;  // never consume Azura's Star / Black Star
			std::int32_t withExtra = 0;
			if (data.second && data.second->extraLists) {
				for (auto* xl : *data.second->extraLists) {
					if (!xl) continue;
					const auto lvl = xl->GetSoulLevel();
					if (lvl != RE::SOUL_LEVEL::kNone) {
						gems.push_back({ gem, xl, SoulCharge(lvl) });
						++withExtra;
					}
				}
			}
			if (gem->GetContainedSoul() != RE::SOUL_LEVEL::kNone && data.first > withExtra) {
				gems.push_back({ gem, nullptr, SoulCharge(gem->GetContainedSoul()) });
			}
		}
		if (gems.empty()) return;
		std::ranges::sort(gems, {}, &Gem::charge);

		for (auto& [obj, data] : inv) {
			if (!obj || !obj->IsWeapon() || !data.second || !data.second->extraLists) continue;
			auto* weap = obj->As<RE::TESObjectWEAP>();
			for (auto* xl : *data.second->extraLists) {
				if (!xl) continue;
				const bool right = xl->HasType(RE::ExtraDataType::kWorn);
				const bool left = xl->HasType(RE::ExtraDataType::kWornLeft);
				if (!right && !left) continue;

				float maxCharge = 0.0f;
				if (weap->formEnchanting) {
					maxCharge = weap->amountofEnchantment;
				} else if (auto* xe = xl->GetByType<RE::ExtraEnchantment>(); xe && xe->enchantment) {
					maxCharge = xe->charge;
				}
				if (maxCharge <= 0.0f) continue;

				const auto chargeAV = right ? AV::kRightItemCharge : AV::kLeftItemCharge;
				const float current = av->GetActorValue(chargeAV);
				if (current >= maxCharge * cfg.rechargeThreshold) continue;

				const float need = maxCharge - current;
				auto pick = std::ranges::find_if(gems, [need](const Gem& g) { return g.charge >= need; });
				if (pick == gems.end()) pick = std::prev(gems.end());

				const float amount = std::min(pick->charge, need);
				a_actor->RemoveItem(pick->gem, 1, RE::ITEM_REMOVE_REASON::kRemove, pick->xList, nullptr);
#if defined(SFF_RUNTIME17) || defined(SFF_VR)
				av->ModActorValue(Mod::kDamage, chargeAV, amount);  // 16.10 name of the same function
#else
				av->RestoreActorValue(Mod::kDamage, chargeAV, amount);
#endif
				if (auto* xc = xl->GetByType<RE::ExtraCharge>()) {
					xc->charge = std::min(maxCharge, xc->charge + amount);
				}
				Notify(Note::kRecharge, fmt::format("{} recharged {}.", a_f.name, weap->GetName()));
				return;  // one gem per tick; the next tick handles the other hand
			}
		}
	}

	void Roster::TickSalary(Follower& a_f, RE::Actor* a_actor, float a_now)
	{
		const auto& cfg = Config();
		if (!cfg.salary) return;
		if (cfg.salaryScope == SalaryScope::kHirelingsOnly && !a_f.wasHireling) return;
		if (cfg.salaryScope == SalaryScope::kNonHirelings && a_f.wasHireling) return;
		if (a_now - a_f.lastPaidDay < static_cast<float>(cfg.salaryPeriodDays)) return;

		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* gold = Forms::Get().gold;
		if (!player || !gold) return;

		const auto wage = a_f.EffectiveWage();
		a_f.lastPaidDay += static_cast<float>(cfg.salaryPeriodDays);
		if (PayGold(wage, a_actor, "wages")) {
			a_f.unpaidPeriods = 0;
			return;
		}
		++a_f.unpaidPeriods;
		if (cfg.leaveWhenUnpaid && a_f.unpaidPeriods > cfg.salaryGracePeriods) {
			const auto id = a_f.refID;
			SKSE::GetTaskInterface()->AddTask([id]() { Roster::Get().Dismiss(id, false, "left because you couldn't pay them."); });
		} else {
			Notify(Note::kWages, fmt::format("You couldn't pay {} ({} missed).", a_f.name, a_f.unpaidPeriods));
		}
	}

	void Roster::Update()
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player || !player->Is3DLoaded()) return;
		++tick_;

		AdoptVanillaFollower();

		std::scoped_lock l(lock_);
		// Mounting or dismounting changes which packages followers should have.
		if (Horses::UpdateRiding(player) && Config().followerHorses) {
			for (auto& f : list_) {
				if (auto* a = f.Actor(); a && !f.waiting) ApplyPackages(f, a);
			}
		}
		const float now = GameDaysPassed();
		const auto ppos = player->GetPosition();

		for (auto& f : list_) {
			auto* actor = f.Actor();
			if (!actor) continue;
			if (actor->IsDead()) {
				const auto id = f.refID;
				SKSE::GetTaskInterface()->AddTask([id]() {
					if (auto* a = RE::TESForm::LookupByID<RE::Actor>(id)) Roster::Get().OnDeath(a);
				});
				continue;
			}
			f.name = actor->GetDisplayFullName();
			f.level = actor->GetLevel();
			f.loaded = actor->Is3DLoaded();
			f.inCombat = actor->IsInCombat();
			f.distance = f.loaded ? ppos.GetDistance(actor->GetPosition()) : 1.0e9f;
			f.homeName = HomeName(f.home, actor);

			if (f.heldOutside && !Config().interiorLimit) {
				f.heldOutside = false;
				ApplyPackages(f, actor);
			}
			Protection::Tick(f, actor);
			TickMovement(f, actor, player);
			if (f.loaded && tick_ % 5 == 0) TickRecharge(f, actor);
			if (f.loaded) Potions::Tick(f, actor);
			Horses::Tick(f, actor, player);
			Selling::Tick(f, actor, player);
			if (tick_ % 10 == 0) TickSalary(f, actor, now);
		}
		Protection::Publish(list_);
	}

	void Roster::OnPlayerCellChange(bool a_interior)
	{
		std::scoped_lock l(lock_);
		const auto& cfg = Config();
		if (!a_interior || !cfg.interiorLimit) {
			// Back outside (or the option is off): everyone waiting at the door rejoins you.
			for (auto& f : list_) {
				if (!f.heldOutside) continue;
				f.heldOutside = false;
				if (auto* a = f.Actor()) ApplyPackages(f, a);
			}
			return;
		}
		// Going inside: only the first N followers (those marked "goes inside first", then
		// roster order) come along; the rest wait where they are, outside the door.
		std::vector<Follower*> coming;
		for (auto& f : list_) {
			if (!f.waiting && !f.heldOutside && !f.Away() && f.Actor()) coming.push_back(&f);
		}
		const auto limit = static_cast<std::size_t>(std::max(0, cfg.interiorFollowers));
		if (coming.size() <= limit) return;
		std::stable_sort(coming.begin(), coming.end(), [](const Follower* a, const Follower* b) { return a->insideFirst && !b->insideFirst; });
		std::vector<std::string> names;
		for (std::size_t i = limit; i < coming.size(); ++i) {
			auto& f = *coming[i];
			f.heldOutside = true;
			if (auto* a = f.Actor()) ApplyPackages(f, a);
			names.push_back(f.name);
		}
		std::string who = names.front();
		if (names.size() == 2) who += " and " + names[1];
		else if (names.size() > 2) who += fmt::format(" and {} others", names.size() - 1);
		Notify(Note::kRoster, fmt::format("{} {} outside.", who, names.size() == 1 ? "waits" : "wait"));
	}

	std::string HomeName(RE::FormID a_home, RE::Actor* a_actor)
	{
		auto* m = a_home ? RE::TESForm::LookupByID<RE::TESObjectREFR>(a_home) : nullptr;
		if (!m) {
			// Their own home: name the place the game sends them back to.
			std::string where;
			if (a_actor) {
				if (auto* loc = a_actor->GetEditorLocation(); loc && loc->GetName() && *loc->GetName()) {
					where = loc->GetName();
				} else {
					RE::NiPoint3 pos, rot;
					RE::TESForm* worldOrCell = nullptr;
					if (a_actor->GetEditorLocation(pos, rot, worldOrCell, nullptr) && worldOrCell && worldOrCell->GetName() && *worldOrCell->GetName()) {
						where = worldOrCell->GetName();
					}
				}
			}
			return where.empty() ? std::string("Their own home") : "Their own home (" + where + ")";
		}
		if (auto* loc = m->GetCurrentLocation(); loc && loc->GetName() && *loc->GetName()) return loc->GetName();
		if (auto* cell = m->GetParentCell(); cell && cell->GetName() && *cell->GetName()) return cell->GetName();
		return "A spot you picked";
	}

	void Roster::RefreshPackages(RE::FormID a_ref)
	{
		std::scoped_lock l(lock_);
		if (auto* f = Find(a_ref)) {
			if (auto* a = f->Actor()) ApplyPackages(*f, a);
		}
	}

	void Roster::SetHomeHere(RE::FormID a_ref)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* marker = RE::TESForm::LookupByID<RE::TESBoundObject>(0x0000003B);  // XMarker
		if (!player || !marker) return;
		auto ref = player->PlaceObjectAtMe(marker, true);
		if (!ref) return;
		std::scoped_lock l(lock_);
		if (auto* f = Find(a_ref)) {
			f->home = ref->GetFormID();
			f->homeName = HomeName(f->home, f->Actor());
			Notify(Note::kHome, fmt::format("{}'s home is now {}.", f->name, f->homeName));
		}
	}

	void Roster::ClearHome(RE::FormID a_ref)
	{
		std::scoped_lock l(lock_);
		if (auto* f = Find(a_ref)) {
			f->home = 0;
			f->homeName = HomeName(0, f->Actor());
			Notify(Note::kHome, fmt::format("{} will go back to their own home.", f->name));
		}
	}

	void Roster::CopyHome(RE::FormID a_from, const std::vector<RE::FormID>& a_to)
	{
		std::scoped_lock l(lock_);
		auto* src = Find(a_from);
		if (!src) return;
		int n = 0;
		for (auto id : a_to) {
			if (auto* f = Find(id); f && f != src) {
				f->home = src->home;
				f->homeName = HomeName(f->home, f->Actor());
				++n;
			}
		}
		Notify(Note::kHome, fmt::format("Home set to {} for {} follower{}.", src->homeName, n, n == 1 ? "" : "s"));
	}

	void Roster::StopAllCombat()
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* procs = RE::ProcessLists::GetSingleton();
		if (!player || !procs) return;
		std::unordered_set<RE::Actor*> calm;
		std::unordered_set<RE::FormID> ours;
		{
			std::scoped_lock l(lock_);
			for (auto& f : list_) {
				ours.insert(f.refID);
				if (auto* a = f.Actor(); a && a->Is3DLoaded() && !a->IsDead()) calm.insert(a);
			}
		}
		procs->ForEachHighActor([&](RE::Actor* a_actor) {
			if (!a_actor || a_actor->IsDead() || !a_actor->IsInCombat()) return RE::BSContainer::ForEachResult::kContinue;
			auto target = a_actor->GetActorRuntimeData().currentCombatTarget.get();
			if (target && (target->IsPlayerRef() || ours.contains(target->GetFormID()))) calm.insert(a_actor);
			return RE::BSContainer::ForEachResult::kContinue;
		});
		for (auto* a : calm) procs->StopCombatAndAlarmOnActor(a, false);
		procs->StopCombatAndAlarmOnActor(player, false);
		logger::info("Stop combat: calmed {} actors", calm.size());
		Notify(Note::kCombat, "Combat stopped.");
	}

	void Roster::ReapplyAll()
	{
		std::scoped_lock l(lock_);
		auto& forms = Forms::Get();
		for (auto& f : list_) {
			auto* actor = f.Actor();
			if (!actor) continue;
			Native::SetFactionRank(actor, forms.managedFaction, 0);
			Native::SetFactionRank(actor, forms.currentFollowerFaction, 0);
			Native::SetTeammate(actor, true);
			ApplyPackages(f, actor);
			Apply(f);
		}
	}

	// ---------------------------------------------------------------- serialization

	namespace
	{
		template <class T>
		bool W(SKSE::SerializationInterface* a, const T& v) { return a->WriteRecordData(&v, sizeof(T)); }
		template <class T>
		bool R(SKSE::SerializationInterface* a, T& v) { return a->ReadRecordData(&v, sizeof(T)) == sizeof(T); }
	}

	void Roster::Save(SKSE::SerializationInterface* a)
	{
		std::scoped_lock l(lock_);
		W(a, trainLevel);
		W(a, trainCount);
		W(a, static_cast<std::uint32_t>(list_.size()));
		for (auto& f : list_) {
			W(a, f.refID);
			W(a, std::int32_t{ 0 });  // legacy combat preset slot (pre-v4)
			W(a, f.speedPct);
			W(a, f.leashDistance);
			W(a, f.waiting);
			W(a, f.outfitLocked);
			W(a, f.recharge);
			W(a, f.wage);
			W(a, f.fromVanilla);
			W(a, f.wasHireling);
			W(a, f.recruitDay);
			W(a, f.lastPaidDay);
			W(a, f.unpaidPeriods);
			W(a, f.teachLevel);
			W(a, f.teachCount);
			W(a, f.originalsCaptured);
			W(a, f.origAggression);
			W(a, f.origConfidence);
			W(a, f.origAssistance);
			W(a, f.origSpeedMult);
			W(a, f.origCombatStyle);
			W(a, f.origOutfit);
			W(a, static_cast<std::uint32_t>(f.taughtShouts.size()));
			for (auto id : f.taughtShouts) W(a, id);
			W(a, static_cast<std::uint32_t>(f.uniformGiven.size()));
			for (auto& [id, n] : f.uniformGiven) {
				W(a, id);
				W(a, n);
			}
			W(a, f.uniformLockedOutfit);
			W(a, f.aggression);
			W(a, f.confidence);
			W(a, f.combatStyle);
			W(a, f.hudX);
			W(a, f.hudY);
			W(a, f.hudW);
			W(a, f.horse);
			W(a, f.home);
			W(a, f.essentialMode);
			W(a, f.friendlyFireMode);
			W(a, f.insideFirst);
			W(a, f.heldOutside);
			W(a, f.tripCity);
			W(a, f.tripReturnDay);
			W(a, f.tripGold);
			W(a, f.tripKind);
			W(a, static_cast<std::uint32_t>(f.tripItems.size()));
			for (auto& [id, n] : f.tripItems) {
				W(a, id);
				W(a, n);
			}
		}
		W(a, static_cast<std::uint32_t>(former_.size()));
		for (auto& x : former_) {
			W(a, x.refID);
		}
	}

	void Roster::Load(SKSE::SerializationInterface* a, std::uint32_t a_version, std::uint32_t)
	{
		std::scoped_lock l(lock_);
		list_.clear();
		former_.clear();
		if (a_version < 1 || a_version > 10) {
			logger::warn("Unknown roster record version {}", a_version);
			return;
		}
		R(a, trainLevel);
		R(a, trainCount);
		std::uint32_t n = 0;
		R(a, n);
		for (std::uint32_t i = 0; i < n; ++i) {
			Follower f;
			std::int32_t combat = 0;
			bool ok = R(a, f.refID) && R(a, combat) && R(a, f.speedPct) && R(a, f.leashDistance) && R(a, f.waiting) &&
			          R(a, f.outfitLocked) && R(a, f.recharge) && R(a, f.wage) && R(a, f.fromVanilla) && R(a, f.wasHireling) &&
			          R(a, f.recruitDay) && R(a, f.lastPaidDay) && R(a, f.unpaidPeriods) && R(a, f.teachLevel) &&
			          R(a, f.teachCount) && R(a, f.originalsCaptured) && R(a, f.origAggression) && R(a, f.origConfidence) &&
			          R(a, f.origAssistance) && R(a, f.origSpeedMult) && R(a, f.origCombatStyle) && R(a, f.origOutfit);
			if (!ok) {
				logger::error("Roster record truncated at entry {}", i);
				break;
			}
			if (a_version >= 2) {
				std::uint32_t ns = 0;
				R(a, ns);
				for (std::uint32_t k = 0; k < ns; ++k) {
					RE::FormID sid = 0;
					if (R(a, sid) && a->ResolveFormID(sid, sid)) f.taughtShouts.push_back(sid);
				}
			}
			if (a_version >= 3) {
				std::uint32_t nu = 0;
				R(a, nu);
				for (std::uint32_t k = 0; k < nu; ++k) {
					RE::FormID uid = 0;
					std::int32_t cnt = 0;
					if (R(a, uid) && R(a, cnt) && a->ResolveFormID(uid, uid)) f.uniformGiven.emplace_back(uid, cnt);
				}
				R(a, f.uniformLockedOutfit);
			}
			if (a_version >= 4) {
				R(a, f.aggression);
				R(a, f.confidence);
				R(a, f.combatStyle);
				if (a_version >= 5) {
					R(a, f.hudX);
					R(a, f.hudY);
					R(a, f.hudW);
					R(a, f.horse);
					if (f.horse && !a->ResolveFormID(f.horse, f.horse)) f.horse = 0;
				}
				if (a_version >= 6) {
					R(a, f.home);
					if (f.home && !a->ResolveFormID(f.home, f.home)) f.home = 0;
				}
				if (a_version >= 7) {
					R(a, f.essentialMode);
					R(a, f.friendlyFireMode);
					R(a, f.insideFirst);
					R(a, f.heldOutside);
					f.essentialMode = std::clamp(f.essentialMode, 0, static_cast<std::int32_t>(std::size(EssentialFollowerNames)) - 1);
					f.friendlyFireMode = std::clamp(f.friendlyFireMode, 0, static_cast<std::int32_t>(std::size(FriendlyFireFollowerNames)) - 1);
				}
				if (a_version >= 8) {
					R(a, f.tripCity);
					R(a, f.tripReturnDay);
					R(a, f.tripGold);
					if (f.tripCity >= Selling::kCityCount) f.tripCity = -1;
				}
				if (a_version >= 9) {
					R(a, f.tripKind);
					std::uint32_t ni = 0;
					R(a, ni);
					for (std::uint32_t k = 0; k < ni; ++k) {
						RE::FormID iid = 0;
						std::int32_t cnt = 0;
						if (R(a, iid) && R(a, cnt) && a->ResolveFormID(iid, iid)) f.tripItems.emplace_back(iid, cnt);
					}
				}
			} else {
				// Old single "Behaviour" preset -> separate settings
				switch (combat) {
				case 1: f.aggression = 2; f.confidence = 5; break;  // Aggressive: Aggressive + Foolhardy
				case 2: f.aggression = 1; f.confidence = 4; break;  // Defensive: Unaggressive + Brave
				case 3: f.aggression = 1; f.confidence = 1; break;  // Passive: Unaggressive + Cowardly
				case 4: f.combatStyle = static_cast<std::int32_t>(CombatStyleChoice::kArcher); break;
				case 5: f.combatStyle = static_cast<std::int32_t>(CombatStyleChoice::kWarrior); break;
				case 6: f.combatStyle = static_cast<std::int32_t>(CombatStyleChoice::kMage); break;
				default: break;
				}
			}
			f.aggression = std::clamp(f.aggression, 0, static_cast<std::int32_t>(std::size(AggressionNames)) - 1);
			f.confidence = std::clamp(f.confidence, 0, static_cast<std::int32_t>(std::size(ConfidenceNames)) - 1);
			f.combatStyle = std::clamp(f.combatStyle, 0, static_cast<std::int32_t>(CombatStyleChoice::kTotal) - 1);
			RE::FormID resolved = 0;
			if (!a->ResolveFormID(f.refID, resolved)) continue;
			f.refID = resolved;
			if (f.origCombatStyle && !a->ResolveFormID(f.origCombatStyle, f.origCombatStyle)) f.origCombatStyle = 0;
			if (f.origOutfit && !a->ResolveFormID(f.origOutfit, f.origOutfit)) f.origOutfit = 0;
			if (auto* actor = f.Actor()) f.name = actor->GetDisplayFullName();
			list_.push_back(std::move(f));
		}
		if (a_version >= 10) {
			std::uint32_t nf = 0;
			if (R(a, nf)) {
				for (std::uint32_t k = 0; k < nf; ++k) {
					RE::FormID fid = 0;
					if (!R(a, fid)) break;
					RE::FormID resolved = 0;
					if (!a->ResolveFormID(fid, resolved) || !resolved) continue;
					if (IsManaged(resolved)) continue;
					if (std::ranges::any_of(former_, [resolved](const FormerFollower& x) { return x.refID == resolved; })) continue;
					auto* actor = RE::TESForm::LookupByID<RE::Actor>(resolved);
					if (actor && actor->IsDead()) continue;
					std::string name = actor ? std::string(actor->GetDisplayFullName()) : fmt::format("{:08X}", resolved);
					former_.push_back({ resolved, std::move(name) });
				}
			}
		}
		logger::info("Loaded {} followers, {} former", list_.size(), former_.size());
	}

	void Roster::Revert()
	{
		std::scoped_lock l(lock_);
		list_.clear();
		former_.clear();
		trainLevel = 0;
		trainCount = 0;
	}
}
