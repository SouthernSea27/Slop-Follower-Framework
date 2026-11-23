#include "Hooks.h"
#include "Config.h"
#include "Roster.h"
#include "Horses.h"
#include "UI.h"

namespace SFF::Hooks
{
	namespace
	{
		// TESNPC::Activate (vfunc 0x37): runs when anyone activates an NPC reference.
		struct NPCActivate
		{
			static bool thunk(RE::TESNPC* a_this, RE::TESObjectREFR* a_target, RE::TESObjectREFR* a_activator,
				std::uint8_t a_arg3, RE::TESBoundObject* a_object, std::int32_t a_count)
			{
				if (a_activator && a_activator->IsPlayerRef() && Horses::TryAssign(a_target)) {
					return true;  // horse given to a follower instead of mounting it
				}
				if (ShouldIntercept(a_target, a_activator)) {
					UI::OpenQuickMenu(a_target->GetFormID());
					return true;  // handled: no vanilla dialogue
				}
				return func(a_this, a_target, a_activator, a_arg3, a_object, a_count);
			}

			static bool ShouldIntercept(RE::TESObjectREFR* a_target, RE::TESObjectREFR* a_activator)
			{
				if (!Config().activationMenu || !UI::HasQuickMenu()) return false;
				if (!a_target || !a_activator || !a_activator->IsPlayerRef()) return false;
				auto* actor = a_target->As<RE::Actor>();
				if (!actor || actor->IsDead() || !Roster::Get().IsManaged(actor->GetFormID())) return false;
				auto* player = RE::PlayerCharacter::GetSingleton();
				if (player && player->IsSneaking()) return false;  // sneak + activate keeps vanilla behaviour
				return true;
			}

			static inline REL::Relocation<decltype(thunk)> func;
			static constexpr std::size_t idx = 0x37;
		};
	}

	void Install()
	{
		REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_TESNPC[0] };
		NPCActivate::func = vtbl.write_vfunc(NPCActivate::idx, NPCActivate::thunk);
		logger::info("Installed TESNPC::Activate hook");
	}

	void TalkTo(RE::FormID a_ref)
	{
		// Give the menu a moment to close and unpause before dialogue opens.
		std::thread([a_ref]() {
			std::this_thread::sleep_for(150ms);
			SKSE::GetTaskInterface()->AddTask([a_ref]() {
				auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_ref);
				auto* player = RE::PlayerCharacter::GetSingleton();
				auto* npc = ref ? ref->GetBaseObject() : nullptr;
				if (!ref || !player || !npc || !npc->Is(RE::FormType::NPC)) return;
				NPCActivate::func(static_cast<RE::TESNPC*>(npc), ref, player, 0, nullptr, 1);
			});
		}).detach();
	}
}
