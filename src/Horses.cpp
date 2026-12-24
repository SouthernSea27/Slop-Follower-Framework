#include "Horses.h"
#include "Config.h"
#include "Forms.h"
#include "Native.h"
#include "Papyrus.h"

namespace SFF::Horses
{
	namespace
	{
		constexpr std::int32_t kWaitPriority = 101;
		constexpr RE::FormID   kPlayerFaction = 0x00000DB1;

		std::atomic<RE::FormID> g_assignFor{ 0 };
		bool g_riding = false;      // debounced "you're riding" (game thread)
		bool g_rawRiding = false;   // last raw IsOnMount

		// ---- horse helpers ---------------------------------------------------
		RE::Actor* HorseOf(const Follower& a_f)
		{
			return a_f.horse ? RE::TESForm::LookupByID<RE::Actor>(a_f.horse) : nullptr;
		}

		void SetOwner(RE::Actor* a_horse, RE::TESNPC* a_owner)
		{
			Papyrus::CallMethod(a_horse, "ObjectReference", "SetActorOwner", a_owner);
		}

		// An unridden horse stays around where it was left (it is brought to its rider
		// when you mount up), so it doesn't trail the group on foot.
		void ApplyPackages(const Follower&, RE::Actor* a_horse)
		{
			auto& forms = Forms::Get();
			if (!a_horse || !forms.sandboxPackage) return;
			if (forms.followPackage) Papyrus::CallStatic("ActorUtil", "RemovePackageOverride", a_horse, forms.followPackage);
			Papyrus::CallStatic("ActorUtil", "RemovePackageOverride", a_horse, forms.sandboxPackage);
			Papyrus::CallStatic("ActorUtil", "AddPackageOverride", a_horse, forms.sandboxPackage, kWaitPriority, 0);
			Native::EvaluateSoon(a_horse->GetFormID());
		}

		void ClearPackages(RE::Actor* a_horse, bool a_evaluate = true)
		{
			auto& forms = Forms::Get();
			if (!a_horse) return;
			if (forms.followPackage) Papyrus::CallStatic("ActorUtil", "RemovePackageOverride", a_horse, forms.followPackage);
			if (forms.sandboxPackage) Papyrus::CallStatic("ActorUtil", "RemovePackageOverride", a_horse, forms.sandboxPackage);
			if (a_evaluate) Native::EvaluateSoon(a_horse->GetFormID());
		}

		std::unordered_map<RE::FormID, bool> g_ridden;  // horse -> carrying its rider (game thread)

		bool IsHorse(RE::Actor* a_actor)
		{
			return a_actor && a_actor->HasKeywordString("ActorTypeHorse");
		}

		bool OwnedByPlayer(RE::Actor* a_horse)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (!player) return false;
#ifdef SFF_VR
			if (auto* info = player->GetVRInfoRuntimeData(); info && info->lastRiddenMount.get().get() == a_horse) return true;
#else
			if (player->GetInfoRuntimeData().lastRiddenMount.get().get() == a_horse) return true;
#endif
			auto* owner = a_horse->GetOwner();
			return owner && (owner == player->GetActorBase() || owner->GetFormID() == kPlayerFaction);
		}

		void Give(Follower& a_f, RE::Actor* a_horse)
		{
			auto* follower = a_f.Actor();
			if (!follower || !a_horse) return;
			// Take it from any other follower first.
			auto& r = Roster::Get();
			for (auto& other : r.List()) {
				if (&other != &a_f && other.horse == a_horse->GetFormID()) other.horse = 0;
			}
			if (a_f.horse && a_f.horse != a_horse->GetFormID()) Release(a_f);
			a_f.horse = a_horse->GetFormID();
			SetOwner(a_horse, follower->GetActorBase());
			if (Config().followerHorses) ApplyPackages(a_f, a_horse);
			r.RefreshPackages(a_f.refID);
			Notify(Note::kHorses, fmt::format("{} now rides {}.", a_f.name, HorseName(a_f.horse)));
		}
	}

	std::string HorseName(RE::FormID a_horse)
	{
		auto* h = a_horse ? RE::TESForm::LookupByID<RE::Actor>(a_horse) : nullptr;
		if (!h) return "their horse";
		const char* n = h->GetDisplayFullName();
		return n && *n ? std::string(n) : std::string("their horse");
	}

	void Sync()
	{
		const bool on = Config().followerHorses;
		auto& r = Roster::Get();
		std::scoped_lock l(r.Mutex());
		if (!Forms::Get().followRidingPackage) logger::warn("Horses: SFF.esp has no riding follow package; update SFF.esp");
		for (auto& f : r.List()) {
			r.RefreshPackages(f.refID);  // riding or vanilla follow behaviour
			auto* horse = HorseOf(f);
			if (!horse) continue;
			RE::NiPointer<RE::Actor> rider;
			const bool ridden = horse->GetMountedBy(rider) && rider;
			if (on && !ridden) ApplyPackages(f, horse);
			else ClearPackages(horse);
		}
	}

	bool Riding() { return g_riding; }

	bool UpdateRiding(RE::PlayerCharacter* a_player)
	{
		const bool raw = a_player && a_player->IsOnMount();
		const bool stable = raw == g_rawRiding;
		g_rawRiding = raw;
		if (stable && raw != g_riding) {
			g_riding = raw;
			logger::info("Horses: you {}", raw ? "are riding" : "got off");
			return true;
		}
		return false;
	}

	void StartAssign(RE::FormID a_follower)
	{
		g_assignFor = a_follower;
		auto& r = Roster::Get();
		std::scoped_lock l(r.Mutex());
		if (auto* f = r.Find(a_follower)) Notify(Note::kHorses, fmt::format("Activate one of your horses to give it to {}.", f->name));
	}

	bool TryAssign(RE::TESObjectREFR* a_target)
	{
		const auto forId = g_assignFor.load();
		if (!forId) return false;
		auto* horse = a_target ? a_target->As<RE::Actor>() : nullptr;
		if (!IsHorse(horse) || horse->IsDead()) return false;
		g_assignFor = 0;
		if (!OwnedByPlayer(horse)) {
			Notify(Note::kHorses, "That horse isn't yours to give.");
			return true;
		}
		auto& r = Roster::Get();
		std::scoped_lock l(r.Mutex());
		if (auto* f = r.Find(forId)) Give(*f, horse);
		return true;
	}

	void Buy(RE::FormID a_follower, std::size_t a_breed)
	{
		if (a_breed >= std::size(kBreeds)) return;
		auto* stable = RE::TESForm::LookupByID<RE::TESNPC>(kBreeds[a_breed].stableBase);
		if (!stable) {
			logger::warn("Horses: stable horse {:08X} not found", kBreeds[a_breed].stableBase);
			return;
		}
		// The plain horse the stable horse is built from; fall back to the stable horse itself.
		RE::TESNPC* base = stable;
		bool plain = false;
		if (auto* tpl = stable->baseTemplateForm ? stable->baseTemplateForm->As<RE::TESNPC>() : nullptr) {
			base = tpl;
			plain = true;
		}
		logger::info("Horses: buying {} from base {:08X} ({})", kBreeds[a_breed].name, base->GetFormID(), plain ? "plain template" : "stable horse, renamed");

		auto& r = Roster::Get();
		std::scoped_lock l(r.Mutex());
		auto* f = r.Find(a_follower);
		auto* follower = f ? f->Actor() : nullptr;
		if (!follower) return;
		if (!PayGold(kPrice, nullptr, "horse")) {
			Notify(Note::kHorses, fmt::format("A horse costs {} gold.", kPrice));
			return;
		}
		auto ref = follower->PlaceObjectAtMe(base, true);
		auto* horse = ref ? ref->As<RE::Actor>() : nullptr;
		if (!horse) {
			logger::warn("Horses: could not place a horse");
			return;
		}
		if (!plain) horse->SetDisplayName("Horse", true);  // don't duplicate the stable horse's name
		Give(*f, horse);
	}

	void Refresh(const Follower& a_f)
	{
		if (!Config().followerHorses) return;
		auto* horse = HorseOf(a_f);
		if (!horse) return;
		RE::NiPointer<RE::Actor> rider;
		if (horse->GetMountedBy(rider) && rider) return;  // ridden: the rider steers it
		ApplyPackages(a_f, horse);
	}

	void Release(Follower& a_f)
	{
		auto* horse = HorseOf(a_f);
		a_f.horse = 0;
		if (!horse) return;
		ClearPackages(horse);
		if (auto* player = RE::PlayerCharacter::GetSingleton()) SetOwner(horse, player->GetActorBase());
		Roster::Get().RefreshPackages(a_f.refID);  // back to the vanilla follow behaviour (no-op after dismissal)
	}

	void Tick(Follower& a_f, RE::Actor* a_actor, RE::PlayerCharacter* a_player)
	{
		if (!a_f.horse || !Config().followerHorses) return;
		auto* horse = HorseOf(a_f);
		if (!horse || horse->IsDead()) {
			Notify(Note::kHorses, fmt::format("{}'s horse is gone.", a_f.name));
			a_f.horse = 0;
			return;
		}
		RE::NiPointer<RE::Actor> rider;
		const bool ridden = horse->GetMountedBy(rider) && rider;
		const bool riddenByOwner = ridden && rider.get() == a_actor;
		const bool riding = g_riding;  // debounced, same state the follow packages use
		static std::unordered_map<RE::FormID, int> s_nudge;     // follower -> seconds until the next mount try
		static std::unordered_map<RE::FormID, int> s_dismount;  // follower -> seconds until the next dismount try

		// You ride: bring their horse to them if it's away, then have them get on.
		auto* cell = a_actor->GetParentCell();
		const bool outdoors = cell && cell->IsExteriorCell() && a_actor->GetWorldspace() == a_player->GetWorldspace();
		if (riding && !ridden && !a_actor->IsOnMount() && !a_f.waiting && outdoors && a_actor->Is3DLoaded() && !a_actor->IsInCombat()) {
			int& n = s_nudge[a_f.refID];
			const bool nearRider = horse->Is3DLoaded() && horse->GetWorldspace() == a_actor->GetWorldspace() &&
			                       horse->GetPosition().GetDistance(a_actor->GetPosition()) < 400.0f;
			if (!nearRider) {
				horse->MoveTo(a_actor);
				const float z = a_actor->GetAngleZ();
				auto pos = a_actor->GetPosition();
				pos.x += std::cos(z) * 180.0f;  // beside them
				pos.y -= std::sin(z) * 180.0f;
				horse->SetPosition(pos, true);
				Native::EvaluateSoon(horse->GetFormID());
				logger::info("Horses: brought {}'s horse over", a_f.name);
				n = 1;  // let it load, then mount
			} else if (--n <= 0) {
				n = 4;
				Papyrus::CallMethod(horse, "ObjectReference", "Activate", static_cast<RE::TESObjectREFR*>(a_actor), false);
				logger::info("Horses: asked {} to mount their horse", a_f.name);
			}
		} else {
			s_nudge[a_f.refID] = 0;
		}

		// You got off: they do too. The follow behaviour has already switched back to the
		// walking one; one nudge if they're still up shortly after, then a long pause.
		if (!riding && riddenByOwner) {
			int& n = s_dismount[a_f.refID];
			if (n == 0) n = 3;            // give the package switch a moment first
			else if (--n == 0) {
				Papyrus::CallMethod(a_actor, "Actor", "Dismount");
				logger::info("Horses: asked {} to get off their horse", a_f.name);
				n = 8;
			}
		} else {
			s_dismount[a_f.refID] = 0;
		}

		// While its follower rides it, horse and rider are one: the horse drops its own
		// packages so only the rider's behaviour steers it; off again, it stays put.
		bool& was = g_ridden[a_f.horse];
		if (riddenByOwner != was) {
			was = riddenByOwner;
			if (riddenByOwner) ClearPackages(horse, false);
			else ApplyPackages(a_f, horse);
		}
	}
}
