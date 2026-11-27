#include "Potions.h"
#include "Config.h"

namespace SFF::Potions
{
	namespace
	{
		using AV = RE::ActorValue;
		using Clock = std::chrono::steady_clock;

		constexpr int kTicksBetweenDrinks = 2;  // seconds

		struct Info
		{
			RE::AlchemyItem* item{ nullptr };
			bool             restore{ false };
			AV               restoreAV{ AV::kNone };
			float            restoreAmount{ 0.0f };   // total amount restored
			std::uint32_t    restoreDuration{ 0 };    // seconds, 0 = instant
			std::vector<std::pair<AV, std::uint32_t>> fortify;  // actor value, duration (s)
		};

		bool IsVital(AV a_av) { return a_av == AV::kHealth || a_av == AV::kMagicka || a_av == AV::kStamina; }

		// Regeneration of a vital counts as restoring it.
		AV VitalOfRegen(AV a_av)
		{
			switch (a_av) {
			case AV::kHealRate:
			case AV::kHealRateMult:    return AV::kHealth;
			case AV::kMagickaRate:
			case AV::kMagickaRateMult: return AV::kMagicka;
			case AV::kStaminaRate:
			case AV::kStaminaRateMult: return AV::kStamina;
			default:                   return AV::kNone;
			}
		}

		// Restore = Health/Magicka/Stamina restored at once or over time (many potion mods
		// make restore potions work over a few seconds), or their regeneration. These are only
		// used below the threshold. Fortify = any other beneficial timed effect.
		// Potions with a harmful effect are never used.
		std::optional<Info> Classify(RE::AlchemyItem* a_item)
		{
			if (!a_item || a_item->IsFood() || a_item->IsPoison()) return std::nullopt;
			Info info;
			info.item = a_item;
			for (auto* eff : a_item->effects) {
				auto* mgef = eff ? eff->baseEffect : nullptr;
				if (!mgef) continue;
				if (mgef->IsDetrimental() || mgef->IsHostile()) return std::nullopt;
				const auto av = mgef->data.primaryAV;
				const auto arch = mgef->GetArchetype();
				const auto dur = eff->effectItem.duration;
				const float mag = eff->effectItem.magnitude;
				using Arch = RE::EffectArchetypes::ArchetypeID;
				const AV regen = VitalOfRegen(av);
				if (arch == Arch::kValueModifier && IsVital(av) && mag > 0.0f) {
					const float total = dur > 0 ? mag * static_cast<float>(dur) : mag;  // over time: per second x seconds
					if (total > info.restoreAmount) {
						info.restore = true;
						info.restoreAV = av;
						info.restoreAmount = total;
						info.restoreDuration = dur;
					}
				} else if (regen != AV::kNone && mag > 0.0f) {
					if (!info.restore) {
						info.restore = true;
						info.restoreAV = regen;
						info.restoreAmount = 0.0f;  // unknown amount: a last resort
						info.restoreDuration = dur;
					}
				} else if (dur > 0 && av != AV::kNone) {
					info.fortify.emplace_back(av, dur);
				}
			}
			if (!info.restore && info.fortify.empty()) return std::nullopt;
			return info;
		}

		// Skill an actor value belongs to: the skill itself, its damage modifier
		// (OneHandedModifier...) or its power modifier (OneHandedPowerModifier...).
		std::optional<AV> SkillOf(AV a_av)
		{
			const auto i = static_cast<std::int32_t>(a_av);
			const auto first = static_cast<std::int32_t>(AV::kOneHanded), last = static_cast<std::int32_t>(AV::kEnchanting);
			if (i >= first && i <= last) return a_av;
			const auto mod = static_cast<std::int32_t>(AV::kOneHandedModifier) - first;
			if (i - mod >= first && i - mod <= last) return static_cast<AV>(i - mod);
			const auto pow = static_cast<std::int32_t>(AV::kOneHandedPowerModifier) - first;
			if (i - pow >= first && i - pow <= last) return static_cast<AV>(i - pow);
			return std::nullopt;
		}

		struct Loadout
		{
			bool oneHanded{ false }, twoHanded{ false }, archery{ false }, block{ false };
			bool heavy{ false }, light{ false };
			std::unordered_set<AV> schools;
		};

		Loadout ReadLoadout(RE::Actor* a_actor)
		{
			Loadout l;
			for (bool left : { false, true }) {
				auto* obj = a_actor->GetEquippedObject(left);
				if (!obj) continue;
				if (auto* w = obj->As<RE::TESObjectWEAP>()) {
					using T = RE::WEAPON_TYPE;
					switch (w->GetWeaponType()) {
					case T::kOneHandSword:
					case T::kOneHandDagger:
					case T::kOneHandAxe:
					case T::kOneHandMace: l.oneHanded = true; break;
					case T::kTwoHandSword:
					case T::kTwoHandAxe: l.twoHanded = true; break;
					case T::kBow:
					case T::kCrossbow: l.archery = true; break;
					default: break;
					}
				} else if (auto* s = obj->As<RE::SpellItem>()) {
					l.schools.insert(s->GetAssociatedSkill());
				} else if (auto* a = obj->As<RE::TESObjectARMO>(); a && a->IsShield()) {
					l.block = true;
				}
			}
			if (auto* body = a_actor->GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kBody)) {
				l.heavy = body->IsHeavyArmor();
				l.light = body->IsLightArmor();
			}
			return l;
		}

		bool Useful(AV a_av, const Loadout& a_l)
		{
			if (auto skill = SkillOf(a_av)) {
				switch (*skill) {
				case AV::kOneHanded:   return a_l.oneHanded;
				case AV::kTwoHanded:   return a_l.twoHanded;
				case AV::kArchery:     return a_l.archery;
				case AV::kBlock:       return a_l.block;
				case AV::kHeavyArmor:  return a_l.heavy;
				case AV::kLightArmor:  return a_l.light;
				case AV::kAlteration:
				case AV::kConjuration:
				case AV::kDestruction:
				case AV::kIllusion:
				case AV::kRestoration: return a_l.schools.contains(*skill);
				default:               return false;  // smithing, speech, sneak...
				}
			}
			switch (a_av) {
			case AV::kHealth:
			case AV::kStamina:
			case AV::kHealRate:
			case AV::kStaminaRate:
			case AV::kHealRateMult:
			case AV::kStaminaRateMult:
			case AV::kDamageResist:
			case AV::kPoisonResist:
			case AV::kResistFire:
			case AV::kResistShock:
			case AV::kResistFrost:
			case AV::kResistMagic:
			case AV::kAttackDamageMult:
			case AV::kWeaponSpeedMult:
				return true;
			case AV::kMagicka:
			case AV::kMagickaRate:
			case AV::kMagickaRateMult:
				return !a_l.schools.empty();
			default:
				return false;
			}
		}

		void Drink(RE::Actor* a_actor, RE::AlchemyItem* a_item)
		{
			// NPCs drink a potion when it is equipped (same as Papyrus EquipItem).
			RE::ActorEquipManager::GetSingleton()->EquipObject(a_actor, a_item, nullptr, 1, nullptr, false, false, true, false);
			logger::info("{} drank {}", a_actor->GetDisplayFullName(), a_item->GetName());
		}
	}

	void Tick(Follower& a_f, RE::Actor* a_actor)
	{
		const auto& cfg = Config();
		if (!cfg.usePotions && !cfg.useFortifyPotions) return;
		if (a_f.potionCooldown > 0) {
			--a_f.potionCooldown;
			return;
		}
		if (!a_actor->IsInCombat() || a_actor->IsDead()) return;

		std::vector<Info> potions;
		auto inv = a_actor->GetInventory([](RE::TESBoundObject& a_obj) { return a_obj.Is(RE::FormType::AlchemyItem); });
		for (auto& [obj, data] : inv) {
			if (data.first <= 0) continue;
			if (auto info = Classify(obj->As<RE::AlchemyItem>())) potions.push_back(std::move(*info));
		}
		if (potions.empty()) return;

		auto* av = a_actor->AsActorValueOwner();

		// 1) Restore whichever vital is lowest below the threshold.
		if (cfg.usePotions) {
			AV need = AV::kNone;
			float worst = cfg.potionThreshold, missing = 0.0f;
			for (AV v : { AV::kHealth, AV::kStamina, AV::kMagicka }) {
				const float max = av->GetPermanentActorValue(v);
				if (max <= 0.0f) continue;
				const float cur = av->GetActorValue(v);
				const float frac = cur / max;
				if (frac < worst) {
					worst = frac;
					need = v;
					missing = max - cur;
				}
			}
			const auto now = Clock::now();
			if (need != AV::kNone) {
				// A restore that works over time is still running: don't drink another for it.
				const auto key = 0x10000u + static_cast<std::uint32_t>(need);
				if (auto it = a_f.fortifyUntil.find(key); it != a_f.fortifyUntil.end() && it->second > now) need = AV::kNone;
			}
			if (need != AV::kNone) {
				// Smallest potion that covers what's missing, else the strongest one.
				const Info* best = nullptr;
				for (auto& p : potions) {
					if (!p.restore || p.restoreAV != need) continue;
					if (!best) { best = &p; continue; }
					const bool pCovers = p.restoreAmount >= missing, bCovers = best->restoreAmount >= missing;
					if ((pCovers && (!bCovers || p.restoreAmount < best->restoreAmount)) ||
						(!pCovers && !bCovers && p.restoreAmount > best->restoreAmount)) {
						best = &p;
					}
				}
				if (best) {
					if (best->restoreDuration > 0) {
						a_f.fortifyUntil[0x10000u + static_cast<std::uint32_t>(need)] = now + std::chrono::seconds(best->restoreDuration);
					}
					Drink(a_actor, best->item);
					a_f.potionCooldown = kTicksBetweenDrinks;
					return;
				}
			}
		}

		// 2) One fortify potion at a time, only for effects that aren't already running
		//    and that match the follower's weapons, spells and armour.
		if (cfg.useFortifyPotions) {
			const auto now = Clock::now();
			const auto loadout = ReadLoadout(a_actor);
			for (auto& p : potions) {
				if (p.fortify.empty() || p.restore) continue;  // restore potions only below the threshold
				bool useful = false, running = false;
				for (auto& [v, dur] : p.fortify) {
					if (Useful(v, loadout)) useful = true;
					if (auto it = a_f.fortifyUntil.find(static_cast<std::uint32_t>(v)); it != a_f.fortifyUntil.end() && it->second > now) running = true;
				}
				if (!useful || running) continue;
				for (auto& [v, dur] : p.fortify) {
					a_f.fortifyUntil[static_cast<std::uint32_t>(v)] = now + std::chrono::seconds(dur);
				}
				Drink(a_actor, p.item);
				a_f.potionCooldown = kTicksBetweenDrinks;
				return;
			}
		}
	}
}
