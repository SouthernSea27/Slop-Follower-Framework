#include "Protection.h"
#include "Config.h"

namespace SFF::Protection
{
	namespace
	{
		using Flag = RE::Actor::BOOL_FLAGS;

		struct Original
		{
			bool       essential{ false };
			bool       protect{ false };
			RE::FormID base{ 0 };
			bool       baseEssential{ false };
			bool       baseProtected{ false };
		};
		std::unordered_map<RE::FormID, Original> g_original;  // reference -> its flags before SFF, game thread only

		using BaseFlag = RE::ACTOR_BASE_DATA::Flag;
		bool HasBaseFlag(RE::TESNPC* a_npc, BaseFlag a_flag) { return a_npc->actorData.actorBaseFlags.all(a_flag); }
		void SetBaseFlag(RE::TESNPC* a_npc, BaseFlag a_flag, bool a_on)
		{
			if (a_on) a_npc->actorData.actorBaseFlags.set(a_flag);
			else a_npc->actorData.actorBaseFlags.reset(a_flag);
		}

		std::shared_mutex                g_setLock;
		std::unordered_set<RE::FormID>   g_followers;  // everyone in the roster
		std::unordered_set<RE::FormID>   g_immune;     // followers protected from friendly fire
		std::unordered_set<RE::FormID>   g_unkillable; // essential followers when "block scripted kills" is on

		bool HasFlag(RE::Actor* a_actor, Flag a_flag) { return a_actor->GetActorRuntimeData().boolFlags.all(a_flag); }
		void SetFlag(RE::Actor* a_actor, Flag a_flag, bool a_on)
		{
			auto& flags = a_actor->GetActorRuntimeData().boolFlags;
			if (a_on) flags.set(a_flag);
			else flags.reset(a_flag);
		}

		// Is a_source you or one of your followers, and a_target an immune follower?
		bool IsFriendlyFire(RE::TESObjectREFR* a_target, RE::TESObjectREFR* a_source)
		{
			if (!a_target || !a_source || a_target == a_source || !Config().friendlyFire) return false;
			const auto target = a_target->GetFormID();
			const auto source = a_source->GetFormID();
			std::shared_lock l(g_setLock);
			if (!g_immune.contains(target)) return false;
			return a_source->IsPlayerRef() || g_followers.contains(source);
		}

		// Actor::HandleHealthDamage (vfunc 0x104): called as health damage lands, with
		// who caused it. Friendly damage to an immune follower is restored right away.
		struct HealthDamage
		{
			static void thunk(RE::Actor* a_this, RE::Actor* a_attacker, float a_damage)
			{
				if (a_attacker && IsFriendlyFire(a_this, a_attacker)) {
					const float amount = std::fabs(a_damage);
					if (amount > 0.0f) {
						a_this->AsActorValueOwner()->RestoreActorValue(RE::ActorValue::kHealth, amount);
					}
					return;  // no hit reaction, no grudge
				}
				func(a_this, a_attacker, a_damage);
			}
			static inline REL::Relocation<decltype(thunk)> func;
#ifdef SFF_VR
			static constexpr std::size_t idx = 0x105;  // Skyrim VR inserts ModifyRotationZ at 0xA6.
#else
			static constexpr std::size_t idx = 0x104;
#endif
		};

		// Actor::KillImpl (vfunc 0x10E): every death goes through here, including scripted
		// Kill() calls from other mods (death chance mods and the like), which ignore the
		// essential flag. With the option on, essential followers simply aren't killed;
		// one knocked down stays down and recovers as usual.
		struct KillImpl
		{
			static void thunk(RE::Actor* a_this, RE::Actor* a_attacker, float a_damage, bool a_sendEvent, bool a_ragdollInstant)
			{
				if (a_this && Config().blockScriptedKills) {
					bool block = false;
					{
						std::shared_lock l(g_setLock);
						block = g_unkillable.contains(a_this->GetFormID());
					}
					if (block) {
						logger::info("Blocked a kill on essential follower {} (attacker: {})", a_this->GetDisplayFullName(),
							a_attacker ? (a_attacker->IsPlayerRef() ? "the player" : a_attacker->GetDisplayFullName()) : "none/script");
						return;
					}
				}
				func(a_this, a_attacker, a_damage, a_sendEvent, a_ragdollInstant);
			}
			static inline REL::Relocation<decltype(thunk)> func;
#ifdef SFF_VR
			static constexpr std::size_t idx = 0x10F;  // Shifted by the VR-only ModifyRotationZ slot.
#else
			static constexpr std::size_t idx = 0x10E;
#endif
		};

		// MagicTarget::AddTarget (vfunc 0x01 of the actor's MagicTarget part): hostile
		// effects from you or your followers aren't applied to an immune follower.
		struct AddTarget
		{
			static bool thunk(RE::MagicTarget* a_this, RE::MagicTarget::AddTargetData& a_data)
			{
				const auto* effect = a_data.effect;
				const auto* base = effect ? effect->baseEffect : nullptr;
				if (base && base->IsHostile() && a_data.caster) {
					if (auto* target = a_this->GetTargetStatsObject(); target && IsFriendlyFire(target, a_data.caster)) {
						return false;
					}
				}
				return func(a_this, a_data);
			}
			static inline REL::Relocation<decltype(thunk)> func;
			static constexpr std::size_t idx = 0x01;
		};
	}

	void Install()
	{
		REL::Relocation<std::uintptr_t> character{ RE::VTABLE_Character[0] };
		HealthDamage::func = character.write_vfunc(HealthDamage::idx, HealthDamage::thunk);
		KillImpl::func = character.write_vfunc(KillImpl::idx, KillImpl::thunk);
		REL::Relocation<std::uintptr_t> magicTarget{ RE::VTABLE_Character[4] };  // Character's MagicTarget part
		AddTarget::func = magicTarget.write_vfunc(AddTarget::idx, AddTarget::thunk);
		logger::info("Installed friendly fire hooks");
	}

	int EffectiveEssential(const Follower& a_f)
	{
		return a_f.essentialMode > 0 ? a_f.essentialMode - 1 : Config().essentialStatus;
	}

	bool IsImmune(const Follower& a_f)
	{
		if (a_f.friendlyFireMode == 1) return true;
		if (a_f.friendlyFireMode == 2) return false;
		return Config().friendlyFireImmune;
	}

	void Tick(const Follower& a_f, RE::Actor* a_actor)
	{
		if (!a_actor) return;
		const int mode = EffectiveEssential(a_f);
		const auto id = a_actor->GetFormID();
		if (mode == 0) {  // NPC default: undo anything SFF changed
			Restore(a_actor);
			return;
		}
		const bool wantEssential = mode == 1;
		const bool wantProtected = mode == 2;
		// The game decides who may die from the reference's own flags, and rebuilds those
		// from the NPC record (plus quest aliases) at times, e.g. when entering combat. Setting
		// only the reference left a gap where an "essential" follower could still be killed,
		// so the follower's NPC record gets the same flags (put back when they leave).
		auto* npc = a_actor->GetActorBase();
		const bool isEssential = HasFlag(a_actor, Flag::kEssential);
		const bool isProtected = HasFlag(a_actor, Flag::kProtected);
		const bool baseOk = !npc || (HasBaseFlag(npc, BaseFlag::kEssential) == wantEssential && HasBaseFlag(npc, BaseFlag::kProtected) == wantProtected);
		if (isEssential == wantEssential && isProtected == wantProtected && baseOk) return;
		Original orig{ isEssential, isProtected };
		if (npc) {
			orig.base = npc->GetFormID();
			orig.baseEssential = HasBaseFlag(npc, BaseFlag::kEssential);
			orig.baseProtected = HasBaseFlag(npc, BaseFlag::kProtected);
		}
		g_original.try_emplace(id, orig);
		SetFlag(a_actor, Flag::kEssential, wantEssential);
		SetFlag(a_actor, Flag::kProtected, wantProtected);
		if (npc) {
			SetBaseFlag(npc, BaseFlag::kEssential, wantEssential);
			SetBaseFlag(npc, BaseFlag::kProtected, wantProtected);
		}
	}

	void Restore(RE::Actor* a_actor)
	{
		if (!a_actor) return;
		auto it = g_original.find(a_actor->GetFormID());
		if (it == g_original.end()) return;
		SetFlag(a_actor, Flag::kEssential, it->second.essential);
		SetFlag(a_actor, Flag::kProtected, it->second.protect);
		if (auto* npc = it->second.base ? RE::TESForm::LookupByID<RE::TESNPC>(it->second.base) : nullptr) {
			SetBaseFlag(npc, BaseFlag::kEssential, it->second.baseEssential);
			SetBaseFlag(npc, BaseFlag::kProtected, it->second.baseProtected);
		}
		g_original.erase(it);
	}

	void LogDeath(RE::Actor* a_actor, const Follower& a_f)
	{
		if (!a_actor) return;
		auto* npc = a_actor->GetActorBase();
		auto* killer = a_actor->GetActorRuntimeData().myKiller.get().get();
		logger::warn("{} died: setting {} ({}), reference essential {} protected {}, NPC record essential {} protected {}, killed by {}",
			a_f.name, EffectiveEssential(a_f), EssentialNames[EffectiveEssential(a_f)],
			HasFlag(a_actor, Flag::kEssential), HasFlag(a_actor, Flag::kProtected),
			npc && HasBaseFlag(npc, BaseFlag::kEssential), npc && HasBaseFlag(npc, BaseFlag::kProtected),
			killer ? (killer->IsPlayerRef() ? std::string("the player") : std::string(killer->GetDisplayFullName())) : std::string("unknown (script or other)"));
	}

	void Publish(const std::vector<Follower>& a_list)
	{
		std::unique_lock l(g_setLock);
		g_followers.clear();
		g_immune.clear();
		g_unkillable.clear();
		for (auto& f : a_list) {
			g_followers.insert(f.refID);
			if (IsImmune(f)) g_immune.insert(f.refID);
			// Essential by SFF's setting, or "NPC default" for someone the game made essential.
			const int mode = EffectiveEssential(f);
			const auto* actor = f.Actor();
			if (mode == 1 || (mode == 0 && actor && actor->GetActorRuntimeData().boolFlags.all(Flag::kEssential))) g_unkillable.insert(f.refID);
		}
	}
}
