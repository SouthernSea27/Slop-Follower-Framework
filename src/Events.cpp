#include "Events.h"
#include "Config.h"
#include "Forms.h"
#include "Roster.h"
#include "UI.h"

namespace SFF::Events
{
	namespace
	{
		int g_lastInterior = -1;  // -1 unknown (just loaded), 0 exterior, 1 interior

		void Task(std::function<void()> a_fn)
		{
			SKSE::GetTaskInterface()->AddTask(std::move(a_fn));
		}

		class TopicSink : public RE::BSTEventSink<RE::TESTopicInfoEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::TESTopicInfoEvent* a_event, RE::BSTEventSource<RE::TESTopicInfoEvent>*) override
			{
#if defined(SFF_RUNTIME17) || defined(SFF_VR)
				// Libraries disagree on whether the speaker sits at 0x00 or 0x08 (the other
				// slot is a callback object); take whichever slot holds an actor. Form ID and
				// type are at 0x10 / 0x14 either way.
				if (!a_event) return RE::BSEventNotifyControl::kContinue;
				const auto* raw = reinterpret_cast<const std::byte*>(a_event);
				RE::Actor* speaker = nullptr;
				for (std::size_t off : { std::size_t{ 0x08 }, std::size_t{ 0x00 } }) {
					auto* r = *reinterpret_cast<RE::TESObjectREFR* const*>(raw + off);
					if (r && (speaker = r->As<RE::Actor>())) break;
				}
				if (!speaker) return RE::BSEventNotifyControl::kContinue;
				if (*reinterpret_cast<const std::uint32_t*>(raw + 0x14) != 1) return RE::BSEventNotifyControl::kContinue;  // topic end
				const auto id = *reinterpret_cast<const RE::FormID*>(raw + 0x10);
#else
				using T = RE::TESTopicInfoEvent::TopicInfoEventType;
				if (!a_event || !a_event->speakerRef) return RE::BSEventNotifyControl::kContinue;
				auto* speaker = a_event->speakerRef->As<RE::Actor>();
				if (!speaker) return RE::BSEventNotifyControl::kContinue;

				if (a_event->type != T::kTopicEnd) return RE::BSEventNotifyControl::kContinue;
				const auto id = a_event->topicInfoFormID;
#endif
				const auto ref = speaker->GetFormID();

				// Vanilla follower command lines spoken by an SFF follower: the vanilla
				// script targets the (now empty) FollowerAlias, so do the action here.
				if (!Roster::Get().IsManaged(ref)) return RE::BSEventNotifyControl::kContinue;
				auto* info = RE::TESForm::LookupByID<RE::TESTopicInfo>(id);
				if (!info || !info->parentTopic) return RE::BSEventNotifyControl::kContinue;
				using namespace Forms::Vanilla;
				switch (info->parentTopic->GetFormID()) {
				case DialogueFollowerWaitTopic:    Task([ref]() { Roster::Get().SetWaiting(ref, true); }); break;
				case DialogueFollowerFollowTopic:  Task([ref]() { Roster::Get().SetWaiting(ref, false); }); break;
				case DialogueFollowerDismissTopic: Task([ref]() { Roster::Get().Dismiss(ref, false); }); break;
				default: break;  // Trade: the vanilla line opens the inventory on the speaker itself
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		class DeathSink : public RE::BSTEventSink<RE::TESDeathEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent* a_event, RE::BSTEventSource<RE::TESDeathEvent>*) override
			{
				if (a_event && a_event->dead && a_event->actorDying) {
					if (auto* a = a_event->actorDying->As<RE::Actor>(); a && Roster::Get().IsManaged(a->GetFormID())) {
						const auto ref = a->GetFormID();
						Task([ref]() { if (auto* x = RE::TESForm::LookupByID<RE::Actor>(ref)) Roster::Get().OnDeath(x); });
					}
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		class MagicSink : public RE::BSTEventSink<RE::TESMagicEffectApplyEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::TESMagicEffectApplyEvent* a_event, RE::BSTEventSource<RE::TESMagicEffectApplyEvent>*) override
			{
				auto& forms = Forms::Get();
				const bool ours = a_event &&
				                  ((forms.summonEffect && a_event->magicEffect == forms.summonEffect->GetFormID()) ||
				                   (forms.summonEffectSpell && a_event->magicEffect == forms.summonEffectSpell->GetFormID()));
				if (ours && a_event->caster && a_event->caster->IsPlayerRef()) {
					if (Config().summonOpensPicker) UI::OpenPicker(); else Task([]() { Roster::Get().SummonAll(); });
				}
				// Recruit power, cast on someone.
				if (a_event && forms.recruitEffect && a_event->magicEffect == forms.recruitEffect->GetFormID() &&
					a_event->caster && a_event->caster->IsPlayerRef() && a_event->target) {
					if (auto* t = a_event->target->As<RE::Actor>()) {
						const auto id = t->GetFormID();
						Task([id]() { if (auto* a = RE::TESForm::LookupByID<RE::Actor>(id)) Roster::Get().RecruitAnyone(a); });
					}
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		// Player entering a cell: interior follower limit (experimental option).
		class CellSink : public RE::BSTEventSink<RE::BGSActorCellEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::BGSActorCellEvent* a_event, RE::BSTEventSource<RE::BGSActorCellEvent>*) override
			{
				if (!a_event || a_event->flags.get() != RE::BGSActorCellEvent::CellFlag::kEnter) return RE::BSEventNotifyControl::kContinue;
				auto* cell = RE::TESForm::LookupByID<RE::TESObjectCELL>(a_event->cellID);
				if (!cell) return RE::BSEventNotifyControl::kContinue;
				const int now = cell->IsInteriorCell() ? 1 : 0;
				const int before = std::exchange(g_lastInterior, now);
				// Only real transitions: not the first cell after loading a save.
				if (before >= 0 && before != now) {
					Task([interior = now == 1]() { Roster::Get().OnPlayerCellChange(interior); });
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		class InputSink : public RE::BSTEventSink<RE::InputEvent*>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_events, RE::BSTEventSource<RE::InputEvent*>*) override
			{
				if (!a_events) return RE::BSEventNotifyControl::kContinue;
				for (auto* e = *a_events; e; e = e->next) {
					if (e->GetEventType() != RE::INPUT_EVENT_TYPE::kButton || e->GetDevice() != RE::INPUT_DEVICE::kKeyboard) continue;
					auto* b = e->AsButtonEvent();
					if (!b) continue;
					const auto key = b->GetIDCode();
					Keys::OnButton(key, b->IsPressed());
					if (!b->IsDown() || UI::IsBinding()) continue;

					auto* ui = RE::UI::GetSingleton();
					if (!ui || ui->IsMenuOpen(RE::Console::MENU_NAME) || ui->IsMenuOpen(RE::MainMenu::MENU_NAME) ||
						ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)) {
						continue;
					}
					const auto& cfg = Config();
					// Two-key combos win over a single key on the same main key.
					const Keys::Hotkey* keys[] = { &cfg.menuHotkey, &cfg.summonHotkey, &cfg.hudHotkey, &cfg.recruitHotkey };
					bool combo[4]{}, anyCombo = false;
					for (int i = 0; i < 4; ++i) {
						combo[i] = keys[i]->modifier && Keys::Matches(*keys[i], key);
						anyCombo = anyCombo || combo[i];
					}
					auto hit = [&](int i) { return combo[i] || (!anyCombo && !keys[i]->modifier && Keys::Matches(*keys[i], key)); };
					if (hit(0)) {
						UI::Toggle();
					} else if (hit(1) && !ui->GameIsPaused()) {
						if (cfg.summonOpensPicker) UI::OpenPicker(); else Task([]() { Roster::Get().SummonAll(); });
					} else if (hit(2) && !ui->GameIsPaused()) {
						UI::ToggleHud();
					} else if (hit(3) && !ui->GameIsPaused() && cfg.recruitAnyone) {
						Task([]() {
							auto* pick = RE::CrosshairPickData::GetSingleton();
#if defined(SFF_RUNTIME17) || defined(SFF_VR)
							auto ref = pick ? pick->GetActiveTarget().get() : RE::NiPointer<RE::TESObjectREFR>();
#else
							auto ref = pick ? pick->target.get() : RE::NiPointer<RE::TESObjectREFR>();
#endif
							if (auto* a = ref ? ref->As<RE::Actor>() : nullptr) Roster::Get().RecruitAnyone(a);
						});
					}
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	void ResetCellTracking() { g_lastInterior = -1; }

	void Register()
	{
		static TopicSink topic;
		static DeathSink death;
		static MagicSink magic;
		static InputSink input;
		static CellSink cell;

		if (auto* src = RE::ScriptEventSourceHolder::GetSingleton()) {
			src->AddEventSink<RE::TESTopicInfoEvent>(&topic);
			src->AddEventSink<RE::TESDeathEvent>(&death);
			src->AddEventSink<RE::TESMagicEffectApplyEvent>(&magic);
		}
		if (auto* player = RE::PlayerCharacter::GetSingleton()) {
			player->AsBGSActorCellEventSource()->AddEventSink<RE::BGSActorCellEvent>(&cell);
		}
		if (auto* idm = RE::BSInputDeviceManager::GetSingleton()) {
			idm->AddEventSink<RE::InputEvent*>(&input);
		}
		logger::info("Event sinks registered");
	}
}
