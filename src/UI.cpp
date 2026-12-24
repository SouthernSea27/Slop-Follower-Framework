#include "UI.h"
#include "HudBars.h"
#include "Horses.h"
#include "Config.h"
#include "Conflicts.h"
#include "Events.h"
#include "Forms.h"
#include "Hooks.h"
#include "Roster.h"
#include "Selling.h"
#include "Supplies.h"
#include "Storage.h"
#include "Training.h"
#include "Uniform.h"

// Pulls in <windows.h>; must come after CommonLib (PCH.h is force-included).
#include <cfloat>
#include "SKSEMenuFramework.h"

namespace SFF::UI
{
	using namespace ImGuiMCP;

	namespace
	{
		MENU_WINDOW              g_window = nullptr;
		MENU_WINDOW              g_picker = nullptr;
		std::unordered_set<RE::FormID> g_pickSel;  // render thread only
		std::atomic<bool>        g_pickReset{ false };
		MENU_WINDOW              g_uniformWin = nullptr;
		MENU_WINDOW              g_quick = nullptr;
		MENU_WINDOW              g_hudEdit = nullptr;
		struct HudEditEntry
		{
			RE::FormID  id;
			std::string name;
			int         lines{ 0 };
		};
		std::atomic<bool>          g_hudHidden{ false };  // hotkey
		std::mutex                 g_hudListLock;
		std::vector<HudEditEntry>  g_hudList;   // followers currently shown on the HUD
		std::atomic<bool>          g_hudEditReset{ false };
		std::atomic<RE::FormID>  g_quickRef{ 0 };
		std::unordered_set<RE::FormID> g_uniSel;  // render thread only
		std::atomic<bool>        g_uniReset{ false };
		std::mutex               g_uniLock;
		Uniform::Snapshot        g_uni;
		std::chrono::steady_clock::time_point g_uniStamp{};
		std::atomic<bool>        g_uniPending{ false };
		int                      g_uniFilter = 0;  // 0 all, 1 armor, 2 weapon, 3 ammo
		char                     g_uniSearch[64] = {};
		// Sell loot window
		MENU_WINDOW              g_sellWin = nullptr;
		std::atomic<RE::FormID>  g_sellRef{ 0 };
		std::atomic<bool>        g_sellReset{ false };
		std::mutex               g_sellLock;
		Selling::Snapshot        g_sell;
		std::chrono::steady_clock::time_point g_sellStamp{};
		std::atomic<bool>        g_sellPending{ false };
		int                      g_sellCity = 0;

		// Hearthfire supplies window
		MENU_WINDOW              g_supWin = nullptr;
		std::atomic<RE::FormID>  g_supRef{ 0 };
		std::atomic<bool>        g_supReset{ false };
		std::mutex               g_supLock;
		Supplies::Snapshot       g_sup;
		std::chrono::steady_clock::time_point g_supStamp{};
		std::atomic<bool>        g_supPending{ false };
		int                      g_supCity = 0;
		std::vector<int>         g_supCounts;         // what to buy, per material
		std::vector<char>        g_supBase;           // planner: always-built sections ticked
		int                      g_supWing[3]{ 1, 1, 1 };  // planner: 0 = none, else option index + 1
		int                      g_supHouses = 1;
		bool                     g_supSubtract = true;
		std::atomic<RE::FormID>  g_selected{ 0 };
		std::atomic<bool>        g_showFollowersTab{ false };

		constexpr ImVec4 kGreen{ 0.45f, 0.85f, 0.45f, 1.0f };
		constexpr ImVec4 kYellow{ 0.95f, 0.80f, 0.35f, 1.0f };
		constexpr ImVec4 kRed{ 0.95f, 0.40f, 0.40f, 1.0f };
		constexpr ImVec4 kGrey{ 0.60f, 0.60f, 0.60f, 1.0f };
		constexpr ImVec4 kBlue{ 0.50f, 0.70f, 1.00f, 1.0f };

		void Task(std::function<void()> a_fn) { SKSE::GetTaskInterface()->AddTask(std::move(a_fn)); }

		// Edit a follower on the game thread, then re-apply its settings.
		void Edit(RE::FormID a_ref, std::function<void(Follower&)> a_fn, bool a_packages = false)
		{
			Task([a_ref, fn = std::move(a_fn), a_packages]() {
				auto& r = Roster::Get();
				std::scoped_lock l(r.Mutex());
				if (auto* f = r.Find(a_ref)) {
					fn(*f);
					if (a_packages) {
						r.SetWaiting(a_ref, f->waiting);
					}
					r.Apply(*f);
				}
			});
		}

		void SettingsChanged()
		{
			Config().Save();
			Task([]() { Config().ApplyToGame(); });
		}

		// ---- training cache, computed on the game thread -----------------
		struct Cache
		{
			RE::FormID                         ref{ 0 };
			std::vector<Training::SkillRow>    train;
			std::vector<Training::SkillRow>    teach;
			std::vector<Training::SpellRow>    spells;
			std::vector<Training::ShoutRow>    shouts;
			std::int32_t                       trainLeft{ 0 };
			std::int32_t                       teachLeft{ 0 };
			std::int32_t                       gold{ 0 };
			std::chrono::steady_clock::time_point stamp{};
		};
		std::mutex        g_cacheLock;
		Cache             g_cache;
		std::atomic<bool> g_cachePending{ false };

		void RequestCache(RE::FormID a_ref)
		{
			{
				std::scoped_lock l(g_cacheLock);
				const auto age = std::chrono::steady_clock::now() - g_cache.stamp;
				if (g_cache.ref == a_ref && age < 500ms) return;
			}
			if (g_cachePending.exchange(true)) return;
			Task([a_ref]() {
				Cache c;
				c.ref = a_ref;
				if (auto* a = RE::TESForm::LookupByID<RE::Actor>(a_ref)) {
					c.train = Training::TrainableFrom(a);
					c.teach = Training::TeachableTo(a);
					c.spells = Training::TeachableSpells(a);
					c.shouts = Training::TeachableShouts(a);
				}
				c.trainLeft = Training::TrainingsLeftThisLevel();
				c.teachLeft = Training::TeachesLeft(a_ref);
				if (auto* p = RE::PlayerCharacter::GetSingleton(); p && Forms::Get().gold) {
					auto* gold = Forms::Get().gold;
					auto counts = p->GetInventoryCounts([gold](RE::TESBoundObject& o) { return &o == gold; });
					if (auto it = counts.find(gold); it != counts.end()) c.gold = it->second;
				}
				c.stamp = std::chrono::steady_clock::now();
				{
					std::scoped_lock l(g_cacheLock);
					g_cache = std::move(c);
				}
				g_cachePending = false;
			});
		}

		// ---- optional: stat editor ---------------------------------------
		struct StatDef
		{
			RE::ActorValue av;
			const char*    label;
			float          minValue, maxValue, step;
			const char*    format;
		};
		using AVk = RE::ActorValue;
		constexpr StatDef kStatDefs[] = {
			// Attributes 0-2
			{ AVk::kHealth, "Health", 1.0f, 100000.0f, 10.0f, "%.0f" },
			{ AVk::kMagicka, "Magicka", 0.0f, 100000.0f, 10.0f, "%.0f" },
			{ AVk::kStamina, "Stamina", 0.0f, 100000.0f, 10.0f, "%.0f" },
			// Regeneration 3-5
			{ AVk::kHealRate, "Health regen (% per second)", 0.0f, 100.0f, 0.1f, "%.2f" },
			{ AVk::kMagickaRate, "Magicka regen (% per second)", 0.0f, 100.0f, 0.1f, "%.2f" },
			{ AVk::kStaminaRate, "Stamina regen (% per second)", 0.0f, 100.0f, 0.1f, "%.2f" },
			// Resistances 6-12
			{ AVk::kDamageResist, "Armor rating bonus", 0.0f, 10000.0f, 10.0f, "%.0f" },
			{ AVk::kResistFire, "Fire resistance (%)", -100.0f, 100.0f, 5.0f, "%.0f" },
			{ AVk::kResistFrost, "Frost resistance (%)", -100.0f, 100.0f, 5.0f, "%.0f" },
			{ AVk::kResistShock, "Shock resistance (%)", -100.0f, 100.0f, 5.0f, "%.0f" },
			{ AVk::kResistMagic, "Magic resistance (%)", -100.0f, 100.0f, 5.0f, "%.0f" },
			{ AVk::kPoisonResist, "Poison resistance (%)", -100.0f, 100.0f, 5.0f, "%.0f" },
			{ AVk::kResistDisease, "Disease resistance (%)", -100.0f, 100.0f, 5.0f, "%.0f" },
			// Combat 13-19
			{ AVk::kAttackDamageMult, "Attack damage multiplier", 0.1f, 10.0f, 0.1f, "%.2f" },
			{ AVk::kWeaponSpeedMult, "Weapon speed multiplier (0 = normal)", 0.0f, 5.0f, 0.1f, "%.2f" },
			{ AVk::kUnarmedDamage, "Unarmed damage", 0.0f, 1000.0f, 1.0f, "%.0f" },
			{ AVk::kCriticalChance, "Critical hit chance (%)", 0.0f, 100.0f, 1.0f, "%.0f" },
			{ AVk::kShoutRecoveryMult, "Shout cooldown multiplier", 0.0f, 5.0f, 0.1f, "%.2f" },
			{ AVk::kReflectDamage, "Reflect damage (%)", 0.0f, 100.0f, 1.0f, "%.0f" },
			{ AVk::kAbsorbChance, "Spell absorb chance (%)", 0.0f, 100.0f, 1.0f, "%.0f" },
			// Carrying 20
			{ AVk::kCarryWeight, "Carry weight", 0.0f, 100000.0f, 10.0f, "%.0f" },
		};
		struct StatGroup
		{
			const char* name;
			std::size_t first, count;
		};
		constexpr StatGroup kStatGroups[] = {
			{ "Attributes", 0, 3 },
			{ "Regeneration", 3, 3 },
			{ "Resistances", 6, 7 },
			{ "Combat", 13, 7 },
			{ "Carrying", 20, 1 },
		};
		static_assert(std::size(kStatDefs) == 21, "update kStatGroups when adding stats");
		constexpr std::size_t kStatCount = std::size(kStatDefs) + std::size(Training::Skills);

		RE::ActorValue StatAV(std::size_t a_i)
		{
			return a_i < std::size(kStatDefs) ? kStatDefs[a_i].av : Training::Skills[a_i - std::size(kStatDefs)].av;
		}

		struct StatsCache
		{
			RE::FormID ref{ 0 };
			float      base[kStatCount]{};     // permanent value: base + saved modifiers (what the editor sets)
			float      current[kStatCount]{};  // with gear, effects and damage
			std::chrono::steady_clock::time_point stamp{};
		};
		std::mutex        g_statsLock;
		StatsCache        g_stats;
		std::atomic<bool> g_statsPending{ false };

		void RequestStats(RE::FormID a_ref)
		{
			{
				std::scoped_lock l(g_statsLock);
				if (g_stats.ref == a_ref && std::chrono::steady_clock::now() - g_stats.stamp < 400ms) return;
			}
			if (g_statsPending.exchange(true)) return;
			Task([a_ref]() {
				StatsCache c;
				c.ref = a_ref;
				if (auto* a = RE::TESForm::LookupByID<RE::Actor>(a_ref)) {
					auto* av = a->AsActorValueOwner();
					for (std::size_t i = 0; i < kStatCount; ++i) {
						c.base[i] = av->GetPermanentActorValue(StatAV(i));
						c.current[i] = av->GetActorValue(StatAV(i));
					}
				}
				c.stamp = std::chrono::steady_clock::now();
				{
					std::scoped_lock l(g_statsLock);
					g_stats = c;
				}
				g_statsPending = false;
			});
		}

		// Clears any NaN/Inf stored for a_av in the actor's baseValues or modifiers map so a
		// corrupted stat can be recovered. Keys in LocalMap are stored as (actorValue + 1).
		void ScrubNonFinite(RE::Actor* a_actor, RE::ActorValue a_av)
		{
			auto& storage = a_actor->GetActorRuntimeData().avStorage;
			const auto key = static_cast<char>(static_cast<int>(a_av) + 1);
			auto findIdx = [key](const RE::BSFixedString& a_keys) -> std::optional<std::size_t> {
				const char* s = a_keys.data();
				if (!s) return std::nullopt;
				for (std::size_t i = 0; s[i] != '\0'; ++i) {
					if (s[i] == key) return i;
				}
				return std::nullopt;
			};
			if (storage.baseValues.entries) {
				if (auto idx = findIdx(storage.baseValues.actorValues)) {
					float& v = storage.baseValues.entries[*idx];
					if (!std::isfinite(v)) v = 0.0f;
				}
			}
			if (storage.modifiers.entries) {
				if (auto idx = findIdx(storage.modifiers.actorValues)) {
					auto& mods = storage.modifiers.entries[*idx];
					for (float& m : mods.modifiers) {
						if (!std::isfinite(m)) m = 0.0f;
					}
				}
			}
		}

		void SetStat(RE::FormID a_ref, RE::ActorValue a_av, float a_value)
		{
			if (!std::isfinite(a_value)) return;
			Task([a_ref, a_av, a_value]() {
				if (auto* a = RE::TESForm::LookupByID<RE::Actor>(a_ref)) {
					// NPC base values are recalculated from the NPC record when the game loads, so
					// SetBaseActorValue / ModBaseActorValue are lost on reload. Apply the difference
					// to the kPermanent modifier (same as console modav), which is saved.
					auto* av = a->AsActorValueOwner();
					if (!std::isfinite(av->GetPermanentActorValue(a_av)) || !std::isfinite(av->GetBaseActorValue(a_av))) {
						ScrubNonFinite(a, a_av);
					}
					const float cur = av->GetPermanentActorValue(a_av);
					if (!std::isfinite(cur)) {
						av->SetBaseActorValue(a_av, a_value);
						return;
					}
					const float delta = a_value - cur;
					if (!std::isfinite(delta) || std::abs(delta) < 0.0001f) return;
#if defined(SFF_RUNTIME17) || defined(SFF_VR)
					av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, a_av, delta);
#else
					av->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, a_av, delta);
#endif
					logger::info("Set {} actor value {} to {} (permanent modifier {:+})", a->GetDisplayFullName(), static_cast<int>(a_av), a_value, delta);
				}
			});
			std::scoped_lock l(g_statsLock);
			g_stats.stamp = {};
		}

		// ---- widgets -----------------------------------------------------
		void HelpMarker(const char* a_text)
		{
			ImGuiMCP::SameLine();
			ImGuiMCP::TextDisabled("(?)");
			if (ImGuiMCP::IsItemHovered(0)) {
				ImGuiMCP::SetTooltip("%s", a_text);
			}
		}

		bool Check(const char* a_label, bool* a_v, const char* a_help = nullptr)
		{
			const bool c = ImGuiMCP::Checkbox(a_label, a_v);
			if (a_help) HelpMarker(a_help);
			if (c) SettingsChanged();
			return c;
		}

		// ---- hotkey capture ---------------------------------------------
		// The menu framework swallows game input while its windows are open, so the
		// binder polls the keyboard directly each frame instead of using input events.
		struct Binder
		{
			Keys::Hotkey*              target{ nullptr };
			std::vector<std::uint32_t> order;   // keys in the order they went down (max 2)
			std::vector<std::uint32_t> current; // keys down this frame
			bool                       sawDown{ false };
			int                        settle{ 0 };  // frames to wait for the Bind click to release
		};
		Binder g_bind;

		std::uint32_t VkToDx(int a_vk)
		{
			switch (a_vk) {
			case VK_PAUSE:    return 0xC5;
			case VK_NUMLOCK:  return 0x45;
			case VK_SNAPSHOT: return 0xB7;
			default: break;
			}
			const UINT sc = MapVirtualKeyW(static_cast<UINT>(a_vk), MAPVK_VK_TO_VSC_EX);
			if (!sc) return 0;
			const bool extended = (sc & 0xFF00) == 0xE000 || (sc & 0xFF00) == 0xE100;
			const std::uint32_t code = (sc & 0xFF) | (extended ? 0x80u : 0u);
			return code < 256 ? code : 0;
		}

		// Esc or Tab closes the topmost SFF window, one window per press. It fires when
		// the key is RELEASED: the press happened while the window was blocking game
		// input, so the game only ever sees the key-up and doesn't open its own menu.
		std::atomic<int> g_escState{ 0 };  // 0 idle, 1 armed by a press over an SFF window
		std::chrono::steady_clock::time_point g_escArmedAt{};

		bool TakeEsc(bool a_canHandle)
		{
			const bool down = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0 || (GetAsyncKeyState(VK_TAB) & 0x8000) != 0;
			const auto now = std::chrono::steady_clock::now();
			if (down) {
				if (g_escState == 0 && a_canHandle) {
					g_escState = 1;
					g_escArmedAt = now;
				}
				return false;
			}
			if (g_escState != 1) return false;
			if (now - g_escArmedAt > 2s) {  // nobody claimed it (window closed some other way)
				g_escState = 0;
				return false;
			}
			if (!a_canHandle) return false;
			g_escState = 0;
			return true;
		}

		void PollBinder()
		{
			if (!g_bind.target) return;
			if (g_bind.settle > 0) {
				--g_bind.settle;
				return;
			}
			g_bind.current.clear();
			for (int vk = 0x08; vk <= 0xFE; ++vk) {
				if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU) continue;  // use the L/R variants
				if ((GetAsyncKeyState(vk) & 0x8000) == 0) continue;
				if (const auto code = VkToDx(vk); code && std::ranges::find(g_bind.current, code) == g_bind.current.end()) {
					g_bind.current.push_back(code);
				}
			}
			for (auto code : g_bind.current) {
				if (g_bind.order.size() < 2 && std::ranges::find(g_bind.order, code) == g_bind.order.end()) {
					g_bind.order.push_back(code);
				}
			}
			if (!g_bind.current.empty()) {
				g_bind.sawDown = true;
				return;
			}
			if (!g_bind.sawDown) return;

			// Everything released: commit.
			if (!(g_bind.order.size() == 1 && g_bind.order[0] == 0x01)) {  // Esc alone cancels
				if (g_bind.order.size() == 1) {
					*g_bind.target = { g_bind.order[0], 0 };
				} else if (g_bind.order.size() == 2) {
					*g_bind.target = { g_bind.order[1], g_bind.order[0] };
				}
				Config().Save();
			}
			g_bind = {};
		}

		void KeyBind(const char* a_label, Keys::Hotkey* a_hk)
		{
			ImGuiMCP::PushID(a_label);
			ImGuiMCP::Text("%s:", a_label);
			ImGuiMCP::SameLine(220.0f, -1.0f);
			if (g_bind.target == a_hk) {
				std::string sofar;
				for (auto c : g_bind.order) sofar += (sofar.empty() ? "" : " + ") + Keys::CodeName(c);
				ImGuiMCP::TextColored(kYellow, "%s", sofar.empty() ? "Press a key or two keys together (Esc cancels)..." : (sofar + "  (release to confirm)").c_str());
			} else {
				ImGuiMCP::TextColored(kBlue, "%s", Keys::ToString(*a_hk).c_str());
				ImGuiMCP::SameLine(420.0f, -1.0f);
				ImGuiMCP::BeginDisabled(g_bind.target != nullptr);
				if (ImGuiMCP::Button("Bind")) {
					g_bind = {};
					g_bind.target = a_hk;
					g_bind.settle = 2;
				}
				ImGuiMCP::SameLine();
				if (ImGuiMCP::Button("Clear")) {
					*a_hk = {};
					Config().Save();
				}
				ImGuiMCP::EndDisabled();
			}
			ImGuiMCP::PopID();
		}

		const char* StatusText(const Follower& f, ImVec4& a_col)
		{
			if (f.inCombat) { a_col = kRed; return "In combat"; }
			if (f.waiting) { a_col = kYellow; return "Waiting"; }
			if (f.heldOutside) { a_col = kYellow; return "Waiting outside"; }
			if (f.Away()) { a_col = kBlue; return f.tripKind == 1 ? "Away buying supplies" : "Away selling loot"; }
			if (f.yielded) { a_col = kBlue; return "Steered by another mod"; }
			if (!f.loaded) { a_col = kGrey; return "Elsewhere"; }
			a_col = kGreen;
			return f.boosted ? "Catching up" : "Following";
		}

		// ---- Followers tab ------------------------------------------------
		void DrawDetail(const Follower& f)
		{
			const auto ref = f.refID;
			const auto& cfg = Config();

			ImVec4 col{};
			const char* status = StatusText(f, col);
			ImGuiMCP::Text("%s", f.name.c_str());
			ImGuiMCP::SameLine();
			ImGuiMCP::TextDisabled("Lv %u", f.level);
			ImGuiMCP::SameLine();
			ImGuiMCP::TextColored(col, "%s", status);
			if (f.loaded) {
				ImGuiMCP::SameLine();
				ImGuiMCP::TextDisabled("%.0f units away", f.distance);
			}
			ImGuiMCP::Separator();

			if (ImGuiMCP::CollapsingHeader("Commands", ImGuiTreeNodeFlags_DefaultOpen)) {
				if (ImGuiMCP::Button(f.waiting ? "Follow me" : "Wait here")) {
					Task([ref, w = !f.waiting]() { Roster::Get().SetWaiting(ref, w); });
				}
				ImGuiMCP::SameLine();
				if (ImGuiMCP::Button("Summon")) Task([ref]() { Roster::Get().Summon(ref); });
				ImGuiMCP::SameLine();
				if (ImGuiMCP::Button("Inventory")) {
					if (g_window) g_window->IsOpen = false;
					Task([ref]() { Roster::Get().OpenInventory(ref); });
				}
				ImGuiMCP::SameLine();
				if (cfg.sellTrips) {
					if (ImGuiMCP::Button("Sale chest")) {
						if (g_window) g_window->IsOpen = false;
						Task([]() { Storage::Open(Storage::Chest::kSale); });
					}
					ImGuiMCP::SameLine();
					if (ImGuiMCP::Button("Send to sell...")) OpenSell(ref);
					ImGuiMCP::SameLine();
				}
				if (cfg.hfSupplyRuns) {
					if (ImGuiMCP::Button("Buy supplies...")) OpenSupplies(ref);
					ImGuiMCP::SameLine();
				}
				if (ImGuiMCP::Button("Dismiss")) Task([ref]() { Roster::Get().Dismiss(ref, false); });
				ImGuiMCP::SameLine();
				if (ImGuiMCP::Button("Send home")) Task([ref]() { Roster::Get().Dismiss(ref, true); });
				HelpMarker("Dismiss lets them walk home. Send home teleports them to where they normally live.");
			}

			if (ImGuiMCP::CollapsingHeader("Combat", ImGuiTreeNodeFlags_DefaultOpen)) {
				int aggr = f.aggression, conf = f.confidence, style = f.combatStyle;
				ImGuiMCP::SetNextItemWidth(260.0f);
				if (ImGuiMCP::Combo("Aggression", &aggr, AggressionNames, static_cast<int>(std::size(AggressionNames)), -1)) {
					Edit(ref, [aggr](Follower& x) { x.aggression = aggr; });
				}
				HelpMarker("Unaggressive: only fights when attacked or helping.\nAggressive: attacks enemies on sight.\n"
				           "Very Aggressive: also attacks neutrals.\nFrenzied: attacks anyone.");
				ImGuiMCP::SetNextItemWidth(260.0f);
				if (ImGuiMCP::Combo("Confidence", &conf, ConfidenceNames, static_cast<int>(std::size(ConfidenceNames)), -1)) {
					Edit(ref, [conf](Follower& x) { x.confidence = conf; });
				}
				HelpMarker("How readily they flee: Cowardly runs from everything, Foolhardy never flees.");
				ImGuiMCP::SetNextItemWidth(260.0f);
				if (ImGuiMCP::Combo("Combat style", &style, CombatStyleNames, static_cast<int>(CombatStyleChoice::kTotal), -1)) {
					Edit(ref, [style](Follower& x) { x.combatStyle = style; });
				}
				HelpMarker("Uses one of the game's own combat styles. A new style takes effect once they're out of combat.");
			}

			if (ImGuiMCP::CollapsingHeader("Movement", ImGuiTreeNodeFlags_DefaultOpen)) {
				float speed = f.speedPct;
				ImGuiMCP::SetNextItemWidth(260.0f);
				if (ImGuiMCP::SliderFloat("Speed (%)", &speed, 50.0f, 200.0f, "%.0f%%", 0)) {
					Edit(ref, [speed](Follower& x) { x.speedPct = speed; });
				}
				float leash = f.leashDistance;
				ImGuiMCP::SetNextItemWidth(260.0f);
				if (ImGuiMCP::SliderFloat("Stay within", &leash, 0.0f, 4096.0f, leash <= 0.0f ? "global" : "%.0f units", 0)) {
					Edit(ref, [leash](Follower& x) { x.leashDistance = leash; });
				}
				HelpMarker("When farther than this, they speed up to catch you. 0 uses the global catch-up distance.\n"
				           "How closely the group trails you is the global Follower spacing setting.");
				if (cfg.interiorLimit) {
					bool first = f.insideFirst;
					if (ImGuiMCP::Checkbox("Goes inside first", &first)) {
						Edit(ref, [first](Follower& x) { x.insideFirst = first; });
					}
					HelpMarker("Interior limit (Optional tab): followers marked here come inside before the others.");
				}
			}

			if (ImGuiMCP::CollapsingHeader("Protection")) {
				int ess = f.essentialMode;
				ImGuiMCP::SetNextItemWidth(260.0f);
				if (ImGuiMCP::Combo("Essential status", &ess, EssentialFollowerNames, static_cast<int>(std::size(EssentialFollowerNames)), -1)) {
					Edit(ref, [ess](Follower& x) { x.essentialMode = ess; });
				}
				HelpMarker("Essential: can't die, only goes down for a moment.\nProtected: only you can kill them.\n"
				           "Mortal: can die (characters a quest needs may still be kept alive by that quest).\n"
				           "NPC default: leaves it as the game set it. Undone when they leave your group.");
				if (cfg.friendlyFire) {
					int ff = f.friendlyFireMode;
					ImGuiMCP::SetNextItemWidth(260.0f);
					if (ImGuiMCP::Combo("Friendly fire", &ff, FriendlyFireFollowerNames, static_cast<int>(std::size(FriendlyFireFollowerNames)), -1)) {
						Edit(ref, [ff](Follower& x) { x.friendlyFireMode = ff; });
					}
					HelpMarker("Immune: your attacks and spells, and your other followers', don't hurt them.");
				}
			}

			if (ImGuiMCP::CollapsingHeader("Equipment", ImGuiTreeNodeFlags_DefaultOpen)) {
				bool locked = f.outfitLocked;
				if (ImGuiMCP::Checkbox("Wear only gear I give them", &locked)) {
					Edit(ref, [locked](Follower& x) { x.outfitLocked = locked; });
				}
				HelpMarker("Removes their default outfit so they stop switching back to it. Give them armour first.");
				ImGuiMCP::BeginDisabled(!cfg.rechargeEnchantments);
				bool rc = f.recharge;
				if (ImGuiMCP::Checkbox("Recharge enchanted weapons with soul gems", &rc)) {
					Edit(ref, [rc](Follower& x) { x.recharge = rc; });
				}
				ImGuiMCP::EndDisabled();
				HelpMarker("Uses filled soul gems from their own inventory when a weapon's charge drops low. Never uses Azura's Star or the Black Star.");
			}

			// Training: training with them and teaching them skills. Spells and shouts
			// have their own sections. Each part is collapsible.
			auto cached = [&](auto&& a_draw) {
				RequestCache(ref);
				std::scoped_lock l(g_cacheLock);
				if (g_cache.ref != ref) {
					ImGuiMCP::TextDisabled("Loading...");
					return;
				}
				a_draw();
			};
			if ((cfg.trainWithFollowers || cfg.teachSkills) && ImGuiMCP::CollapsingHeader("Training")) {
				cached([&]() {
					if (cfg.trainWithFollowers && ImGuiMCP::TreeNodeEx(fmt::format("Train with {}###trainwith", f.name).c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
						ImGuiMCP::TextDisabled("Your gold: %d   Trainings left this level: %s", g_cache.gold,
							cfg.vanillaTrainingLimit && !cfg.noTrainingLimits ? std::to_string(g_cache.trainLeft).c_str() : "no limit");
						if (g_cache.train.empty()) {
							ImGuiMCP::TextDisabled("They aren't better than you at anything.");
						} else if (ImGuiMCP::BeginTable("train", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders, ImVec2{ 0, 0 }, 0.0f)) {
							ImGuiMCP::TableSetupColumn("Skill", 0, 0.0f, 0);
							ImGuiMCP::TableSetupColumn("You", 0, 0.0f, 0);
							ImGuiMCP::TableSetupColumn("Them", 0, 0.0f, 0);
							ImGuiMCP::TableSetupColumn("", 0, 0.0f, 0);
							ImGuiMCP::TableHeadersRow();
							for (auto& row : g_cache.train) {
								ImGuiMCP::TableNextRow(0, 0.0f);
								ImGuiMCP::TableNextColumn(); ImGuiMCP::Text("%s", Training::Skills[row.index].label);
								ImGuiMCP::TableNextColumn(); ImGuiMCP::Text("%.0f", row.playerLevel);
								ImGuiMCP::TableNextColumn(); ImGuiMCP::Text("%.0f", row.followerLevel);
								ImGuiMCP::TableNextColumn();
								ImGuiMCP::PushID(static_cast<int>(row.index));
								ImGuiMCP::BeginDisabled(g_cache.trainLeft <= 0 || g_cache.gold < row.cost);
								if (ImGuiMCP::Button(fmt::format("Train ({} gold)", row.cost).c_str())) {
									Task([ref, i = row.index]() { Training::TrainWith(ref, i); });
									g_cache.stamp = {};
								}
								ImGuiMCP::EndDisabled();
								ImGuiMCP::PopID();
							}
							ImGuiMCP::EndTable();
						}
						ImGuiMCP::TreePop();
					}
					if (cfg.teachSkills && ImGuiMCP::TreeNodeEx(fmt::format("Teach {} skills###teachskills", f.name).c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
						ImGuiMCP::TextDisabled("Lessons left this level: %s",
							cfg.noTrainingLimits ? "no limit" : std::to_string(g_cache.teachLeft).c_str());
						if (g_cache.teach.empty()) {
							ImGuiMCP::TextDisabled("You aren't better than them at anything.");
						} else if (ImGuiMCP::BeginTable("teach", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders, ImVec2{ 0, 0 }, 0.0f)) {
							ImGuiMCP::TableSetupColumn("Skill", 0, 0.0f, 0);
							ImGuiMCP::TableSetupColumn("You", 0, 0.0f, 0);
							ImGuiMCP::TableSetupColumn("Them", 0, 0.0f, 0);
							ImGuiMCP::TableSetupColumn("", 0, 0.0f, 0);
							ImGuiMCP::TableHeadersRow();
							for (auto& row : g_cache.teach) {
								ImGuiMCP::TableNextRow(0, 0.0f);
								ImGuiMCP::TableNextColumn(); ImGuiMCP::Text("%s", Training::Skills[row.index].label);
								ImGuiMCP::TableNextColumn(); ImGuiMCP::Text("%.0f", row.playerLevel);
								ImGuiMCP::TableNextColumn(); ImGuiMCP::Text("%.0f", row.followerLevel);
								ImGuiMCP::TableNextColumn();
								ImGuiMCP::PushID(100 + static_cast<int>(row.index));
								ImGuiMCP::BeginDisabled(g_cache.teachLeft <= 0);
								if (ImGuiMCP::Button("Teach +1")) {
									Task([ref, i = row.index]() { Training::TeachSkill(ref, i); });
									g_cache.stamp = {};
								}
								ImGuiMCP::EndDisabled();
								ImGuiMCP::PopID();
							}
							ImGuiMCP::EndTable();
						}
						ImGuiMCP::TreePop();
					}
				});
			}

			if (cfg.teachSpells && ImGuiMCP::CollapsingHeader("Spells")) {
				cached([&]() {
						if (g_cache.spells.empty()) {
							ImGuiMCP::TextDisabled("They already know every spell you know.");
						}
						for (std::size_t i = 0; i < g_cache.spells.size(); ++i) {
							auto& s = g_cache.spells[i];
							ImGuiMCP::PushID(1000 + static_cast<int>(i));
							ImGuiMCP::BeginDisabled(!s.allowed);
							if (ImGuiMCP::Button("Teach")) {
								Task([ref, id = s.spell]() { Training::TeachSpell(ref, id); });
								g_cache.stamp = {};
							}
							ImGuiMCP::EndDisabled();
							ImGuiMCP::SameLine();
							ImGuiMCP::Text("%s", s.name.c_str());
							ImGuiMCP::SameLine();
							if (s.allowed) {
								ImGuiMCP::TextDisabled("%s %d", s.school.c_str(), s.minSkill);
							} else {
								ImGuiMCP::TextColored(kYellow, "%s", s.reason.c_str());
							}
							ImGuiMCP::PopID();
						}
				});
			}

			if (cfg.teachShouts && ImGuiMCP::CollapsingHeader("Shouts (experimental)")) {
				cached([&]() {
						ImGuiMCP::TextColored(kYellow, "Adds the shout to their NPC record. Use Forget to undo.");
						if (g_cache.shouts.empty()) {
							ImGuiMCP::TextDisabled("You don't know any shouts they could learn.");
						}
						for (std::size_t i = 0; i < g_cache.shouts.size(); ++i) {
							auto& s = g_cache.shouts[i];
							ImGuiMCP::PushID(5000 + static_cast<int>(i));
							if (s.taughtByUs) {
								if (ImGuiMCP::Button("Forget")) {
									Task([ref, id = s.shout]() { Training::ForgetShout(ref, id); });
									g_cache.stamp = {};
								}
							} else if (s.known) {
								ImGuiMCP::TextDisabled("Knows it");
							} else {
								ImGuiMCP::BeginDisabled(!s.allowed);
								if (ImGuiMCP::Button("Teach")) {
									Task([ref, id = s.shout]() { Training::TeachShout(ref, id); });
									g_cache.stamp = {};
								}
								ImGuiMCP::EndDisabled();
							}
							ImGuiMCP::SameLine();
							ImGuiMCP::Text("%s", s.name.c_str());
							if (!s.warning.empty()) {
								ImGuiMCP::SameLine();
								ImGuiMCP::TextColored(kYellow, "[%s]", s.warning.c_str());
							}
							if (!s.allowed && !s.taughtByUs && !s.known) {
								ImGuiMCP::SameLine();
								ImGuiMCP::TextColored(kRed, "%s", s.reason.c_str());
							}
							ImGuiMCP::PopID();
						}
				});
			}

			if (ImGuiMCP::CollapsingHeader("Home")) {
				ImGuiMCP::Text("Home: %s", f.homeName.empty() ? "Their own home" : f.homeName.c_str());
				HelpMarker("Where they go when you part ways or send them home. With a home set here they stay around that spot.");
				if (ImGuiMCP::Button("Set home where I stand")) Task([ref]() { Roster::Get().SetHomeHere(ref); });
				ImGuiMCP::SameLine();
				ImGuiMCP::BeginDisabled(f.home == 0);
				if (ImGuiMCP::Button("Use their own home")) Task([ref]() { Roster::Get().ClearHome(ref); });
				ImGuiMCP::EndDisabled();

				if (ImGuiMCP::Button("Apply to all followers")) {
					Task([ref]() {
						std::vector<RE::FormID> ids;
						{
							auto& r = Roster::Get();
							std::scoped_lock l(r.Mutex());
							for (auto& x : r.List()) ids.push_back(x.refID);
						}
						Roster::Get().CopyHome(ref, ids);
					});
				}
				ImGuiMCP::SameLine();
				static RE::FormID s_pickFor = 0;
				static std::unordered_set<RE::FormID> s_pick;
				if (ImGuiMCP::Button("Apply to other followers...")) {
					s_pickFor = (s_pickFor == ref) ? 0 : ref;
					s_pick.clear();
				}
				if (s_pickFor == ref) {
					std::vector<Follower> others;
					{
						auto& r = Roster::Get();
						std::scoped_lock l(r.Mutex());
						for (auto& x : r.List()) {
							if (x.refID != ref) others.push_back(x);
						}
					}
					if (others.empty()) ImGuiMCP::TextDisabled("You have no other followers.");
					for (auto& o : others) {
						bool on = s_pick.contains(o.refID);
						ImGuiMCP::PushID(static_cast<int>(o.refID));
						if (ImGuiMCP::Checkbox(o.name.c_str(), &on)) {
							if (on) s_pick.insert(o.refID);
							else s_pick.erase(o.refID);
						}
						ImGuiMCP::PopID();
					}
					ImGuiMCP::BeginDisabled(s_pick.empty());
					if (ImGuiMCP::Button(fmt::format("Apply to {} selected", s_pick.size()).c_str())) {
						Task([ref, ids = std::vector<RE::FormID>(s_pick.begin(), s_pick.end())]() { Roster::Get().CopyHome(ref, ids); });
						s_pickFor = 0;
					}
					ImGuiMCP::EndDisabled();
					ImGuiMCP::SameLine();
					if (ImGuiMCP::Button("Cancel##homepick")) s_pickFor = 0;
				}
			}

			if (cfg.followerHorses && ImGuiMCP::CollapsingHeader("Horse")) {
				if (f.horse) {
					ImGuiMCP::Text("Rides: %s", Horses::HorseName(f.horse).c_str());
				} else {
					ImGuiMCP::TextDisabled("No horse yet.");
				}
				if (ImGuiMCP::Button("Assign one of your horses")) {
					Task([ref]() { Horses::StartAssign(ref); });
					if (g_window) g_window->IsOpen = false;
				}
				HelpMarker("Closes this window. The next horse of yours you activate goes to them instead of being mounted.");
				static int s_breed = 0;
				const char* breeds[std::size(Horses::kBreeds)];
				for (std::size_t i = 0; i < std::size(Horses::kBreeds); ++i) breeds[i] = Horses::kBreeds[i].name;
				ImGuiMCP::SetNextItemWidth(160.0f);
				ImGuiMCP::Combo("##breed", &s_breed, breeds, static_cast<int>(std::size(breeds)), -1);
				ImGuiMCP::SameLine();
				if (ImGuiMCP::Button(fmt::format("Buy horse ({} gold)", Horses::kPrice).c_str())) {
					Task([ref, b = static_cast<std::size_t>(s_breed)]() { Horses::Buy(ref, b); });
				}
				HelpMarker("A plain, nameless horse in that coat appears next to them and becomes theirs.");
				if (f.horse) {
					if (ImGuiMCP::Button("Take the horse back")) {
						Task([ref]() {
							auto& r = Roster::Get();
							std::scoped_lock l(r.Mutex());
							if (auto* x = r.Find(ref)) Horses::Release(*x);
						});
					}
				}
			}

			if (cfg.editStats && ImGuiMCP::CollapsingHeader("Stats")) {
				RequestStats(ref);
				StatsCache st;
				{
					std::scoped_lock l(g_statsLock);
					st = g_stats;
				}
				if (st.ref != ref) {
					ImGuiMCP::TextDisabled("Loading...");
				} else {
					ImGuiMCP::TextColored(kYellow, "These are permanent values (set like the console's modav, so they're kept in your save); gear, enchantments and effects still add on top. They stay after you part ways.");
					auto row = [&](std::size_t a_i, const char* a_label, float a_min, float a_max, float a_step, const char* a_fmt) {
						const bool bad = !std::isfinite(st.base[a_i]);
						float v = bad ? a_min : st.base[a_i];
						ImGuiMCP::PushID(7000 + static_cast<int>(a_i));
						ImGuiMCP::SetNextItemWidth(200.0f);
						if (ImGuiMCP::InputFloat(a_label, &v, a_step, a_step * 10.0f, a_fmt, ImGuiInputTextFlags_EnterReturnsTrue) || ImGuiMCP::IsItemDeactivatedAfterEdit()) {
							if (!std::isfinite(v)) v = a_min;
							v = std::clamp(v, a_min, a_max);
							if (bad || v != st.base[a_i]) SetStat(ref, StatAV(a_i), v);
						}
						if (bad) {
							ImGuiMCP::SameLine();
							ImGuiMCP::TextColored(kRed, "(invalid - press Enter to reset)");
						} else if (std::isfinite(st.current[a_i]) && std::abs(st.current[a_i] - st.base[a_i]) > 0.05f) {
							ImGuiMCP::SameLine();
							char num[32];
							std::snprintf(num, sizeof(num), a_fmt, st.current[a_i]);
							ImGuiMCP::TextDisabled("(now %s with gear and effects)", num);
						}
						ImGuiMCP::PopID();
					};
					for (auto& g : kStatGroups) {
						if (ImGuiMCP::TreeNodeEx(g.name, ImGuiTreeNodeFlags_DefaultOpen)) {
							for (std::size_t i = g.first; i < g.first + g.count; ++i) {
								const auto& d = kStatDefs[i];
								row(i, d.label, d.minValue, d.maxValue, d.step, d.format);
							}
							ImGuiMCP::TreePop();
						}
					}
					if (ImGuiMCP::TreeNodeEx("Skills", ImGuiTreeNodeFlags_DefaultOpen)) {
						for (std::size_t i = 0; i < std::size(Training::Skills); ++i) {
							row(std::size(kStatDefs) + i, Training::Skills[i].label, 0.0f, 100.0f, 1.0f, "%.0f");
						}
						ImGuiMCP::TreePop();
					}
				}
			}

			if (cfg.salary && ImGuiMCP::CollapsingHeader("Salary")) {
				const bool applies = cfg.salaryScope == SalaryScope::kAll ||
				                     (cfg.salaryScope == SalaryScope::kHirelingsOnly && f.wasHireling) ||
				                     (cfg.salaryScope == SalaryScope::kNonHirelings && !f.wasHireling);
				if (!applies) {
					ImGuiMCP::TextDisabled("Salary settings don't apply to this follower.");
				} else {
					int wage = f.wage;
					ImGuiMCP::SetNextItemWidth(160.0f);
					if (ImGuiMCP::InputInt("Wage (gold, -1 = auto)", &wage, 10, 100, 0)) {
						wage = std::max(-1, wage);
						Edit(ref, [wage](Follower& x) { x.wage = wage; });
					}
					ImGuiMCP::Text("Pays %d gold every %d days.", f.EffectiveWage(), cfg.salaryPeriodDays);
					const float due = f.lastPaidDay + cfg.salaryPeriodDays - GameDaysPassed();
					ImGuiMCP::TextDisabled("Next payment in %.1f days", std::max(0.0f, due));
					if (f.unpaidPeriods > 0) {
						ImGuiMCP::TextColored(kRed, "Missed payments: %d", f.unpaidPeriods);
					}
					if (ImGuiMCP::Button("Pay now")) Task([ref]() { Roster::Get().PayNow(ref); });
				}
			}
		}

		void DrawFollowers()
		{
			std::vector<Follower> list;
			std::vector<FormerFollower> former;
			{
				auto& r = Roster::Get();
				std::scoped_lock l(r.Mutex());
				list = r.List();
				former = r.Former();
			}

			ImGuiMCP::Text("Followers: %d / %d", static_cast<int>(list.size()), Config().maxFollowers);
			ImGuiMCP::SameLine();
			if (ImGuiMCP::Button("Uniform...")) OpenUniform();
			ImGuiMCP::SameLine();
			if (ImGuiMCP::Button("Summon...")) OpenPicker();
			ImGuiMCP::SameLine();
			if (ImGuiMCP::Button("Summon all")) Task([]() { Roster::Get().SummonAll(); });
			ImGuiMCP::SameLine();
			if (ImGuiMCP::Button("All wait")) Task([]() { Roster::Get().SetAllWaiting(true); });
			ImGuiMCP::SameLine();
			if (ImGuiMCP::Button("All follow")) Task([]() { Roster::Get().SetAllWaiting(false); });

			if (const auto issues = Conflicts::CountAtLeast(Conflicts::Severity::kConflict); issues > 0) {
				ImGuiMCP::TextColored(kRed, "%d conflict(s) or missing requirement(s): see the Conflicts tab.", issues);
			}
			ImGuiMCP::Separator();

			const bool showFormer = Config().formerFollowers && !former.empty();
			if (list.empty() && !showFormer) {
				ImGuiMCP::TextWrapped("No followers yet. Recruit someone with the vanilla \"Follow me\" line.");
				return;
			}

			auto sel = g_selected.load();
			if (!list.empty() && !std::ranges::any_of(list, [sel](const Follower& f) { return f.refID == sel; })) {
				sel = list.front().refID;
				g_selected = sel;
			}

			ImGuiMCP::BeginChild("##list", ImVec2{ 220.0f, 0.0f }, ImGuiChildFlags_Border, 0);
			if (list.empty()) {
				ImGuiMCP::TextDisabled("No active followers.");
			} else {
				for (auto& f : list) {
					ImVec4 col{};
					const char* status = StatusText(f, col);
					ImGuiMCP::PushID(static_cast<int>(f.refID));
					if (ImGuiMCP::Selectable(f.name.c_str(), f.refID == sel, 0, ImVec2{ 0, 0 })) {
						g_selected = f.refID;
					}
					ImGuiMCP::SameLine(160.0f, -1.0f);
					ImGuiMCP::TextColored(col, "%s", status[0] == 'F' ? "" : status);
					ImGuiMCP::PopID();
				}
			}
			if (showFormer) {
				ImGuiMCP::SeparatorText("Former followers");
				for (auto& ff : former) {
					ImGuiMCP::PushID(static_cast<int>(ff.refID) ^ 0x5F5F);
					ImGuiMCP::TextWrapped("%s", ff.name.c_str());
					if (ImGuiMCP::Button("Recruit")) {
						const auto id = ff.refID;
						Task([id]() { Roster::Get().Rehire(id); });
					}
					ImGuiMCP::SameLine();
					if (ImGuiMCP::Button("Forget")) {
						const auto id = ff.refID;
						Task([id]() { Roster::Get().ForgetFormer(id); });
					}
					ImGuiMCP::Separator();
					ImGuiMCP::PopID();
				}
			}
			ImGuiMCP::EndChild();
			ImGuiMCP::SameLine(0.0f, -1.0f);

			ImGuiMCP::BeginChild("##detail", ImVec2{ 0.0f, 0.0f }, ImGuiChildFlags_Border, 0);
			if (list.empty()) {
				ImGuiMCP::TextDisabled("No active followers. Recruit someone from the former followers list on the left, or talk to an NPC.");
			} else {
				for (auto& f : list) {
					if (f.refID == g_selected.load()) {
						DrawDetail(f);
						break;
					}
				}
			}
			ImGuiMCP::EndChild();
		}

		// ---- Settings tab -------------------------------------------------
		void DrawOptional()
		{
			auto& c = Config();
			ImGuiMCP::SeparatorText("Follower pages");
			Check("Edit follower stats", &c.editStats,
				"Adds a Stats section to each follower's page: attributes, regeneration, resistances, combat values, carry weight and skills.");

			ImGuiMCP::SeparatorText("Horses");
			Check("Followers ride horses", &c.followerHorses,
				"Adds a Horse section to each follower's page: give them one of your horses or buy them one. "
				"They mount it when you ride and get off when you do; the horse stays where it was left and is brought to them when you mount up outdoors.");

			ImGuiMCP::SeparatorText("Compatibility");
			if (Check("Step aside for Walk With Me and similar mods", &c.compatOtherMods,
				"While another mod steers a follower with its own AI (Walk With Me, Followers as Companions and the like), "
				"SFF removes its follow behaviour from them and doesn't speed them up, teleport them or put its behaviour back. "
				"It takes over again when that mod lets go.")) {
				Task([]() { Roster::Get().ReapplyAll(); });
			}
			Check("Support for flying and paragliding mods", &c.flyingModSupport,
				"While you are airborne (gliding or flying), followers won't auto-teleport into midair and fall from the sky. "
				"They keep following normally on the ground and catch up once you land.");

			ImGuiMCP::SeparatorText("Friendly fire");
			Check("Friendly fire protection", &c.friendlyFire,
				"Your weapons and spells, and your followers', don't hurt followers who are immune. "
				"Who is immune is set on the Settings tab, and per follower in their Protection section.");

			ImGuiMCP::SeparatorText("Interiors (experimental)");
			if (Check("Limit how many followers come inside", &c.interiorLimit,
				"When you enter an interior, only the first followers come in; the rest wait outside the door and rejoin you when you come back out. "
				"Mark followers with \"Goes inside first\" on their page to choose who comes in.")) {
				if (!c.interiorLimit) Task([]() { Roster::Get().OnPlayerCellChange(false); });
			}
			ImGuiMCP::BeginDisabled(!c.interiorLimit);
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::SliderInt("Followers who come inside", &c.interiorFollowers, 0, 20, "%d", 0)) SettingsChanged();
			ImGuiMCP::EndDisabled();

			ImGuiMCP::SeparatorText("Recruiting");
			Check("Recruit anyone", &c.recruitAnyone,
				"Ask any adult who isn't hostile to follow you: look at them and press the Recruit hotkey (Settings tab), or cast the Recruit power on them. "
				"Children and horses can't be recruited.");
			ImGuiMCP::BeginDisabled(!c.recruitAnyone);
			Check("Give me the Recruit power (lesser power)", &c.grantRecruitPower);
			ImGuiMCP::EndDisabled();
			Check("Former followers list", &c.formerFollowers,
				"Shows dismissed followers beneath your active followers on the Followers tab so you can recruit them back and summon them immediately.");

			ImGuiMCP::SeparatorText("Selling trips");
			Check("Send followers to sell loot", &c.sellTrips,
				"Adds \"Sale chest\" and \"Send to sell...\" to each follower's page and to the activation menu. Put loot in the shared sale chest "
				"(a normal container window), then send a follower to a city with it; they come back after the trip with the gold. "
				"Prices follow their Speech skill like a normal sale.");

			ImGuiMCP::SeparatorText("Cheats");
			Check("No training limits", &c.noTrainingLimits,
				"Removes every limit on training with and teaching followers; gold costs stay the same. Followers can train you in any skill and you can "
				"teach them any skill, up to 100, as often as you like, and spells can be taught whatever the follower's skill. Other trainers are not affected.");
			Check("Hearthfire supply runs", &c.hfSupplyRuns,
				"Adds \"Buy supplies...\" to each follower's page and to the activation menu. Pick building materials (quarried stone, clay, sawn logs, "
				"nails, hinges, iron fittings, locks, glass, straw and the rest) or fill in what a homestead needs, pay up front at merchant prices set "
				"by that follower's Speech, and they come back after the trip with everything. Needs HearthFires.esm.");

			ImGuiMCP::SeparatorText("Call followers menu");
			Check("\"Stop combat\" button", &c.stopCombatButton,
				"Works like a strong calm spell: ends combat for your followers and for everyone fighting you or them, "
				"for when followers turn on each other or on bystanders. Real enemies will just attack again.");

			ImGuiMCP::SeparatorText("HUD");
			Check("Show follower health, magicka and stamina", &c.hudWidget,
				"Bars for every follower nearby, made from your HUD's own health, magicka and stamina bars, so they match your HUD.");
			ImGuiMCP::BeginDisabled(!c.hudWidget);
			const char* corners[] = { "Top left", "Top right", "Bottom left", "Bottom right" };
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::Combo("Position", &c.hudCorner, corners, 4, -1)) SettingsChanged();
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::SliderFloat("Bar width", &c.hudBarWidth, 60.0f, 400.0f, "%.0f", 0)) SettingsChanged();
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::SliderFloat("Distance from side", &c.hudOffsetX, 0.0f, 1000.0f, "%.0f", 0)) SettingsChanged();
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::SliderFloat("Distance from top/bottom", &c.hudOffsetY, 0.0f, 1000.0f, "%.0f", 0)) SettingsChanged();
			ImGuiMCP::SetNextItemWidth(200.0f);
			float bgPct = c.hudBgOpacity * 100.0f;
			if (ImGuiMCP::SliderFloat("Background opacity", &bgPct, 0.0f, 100.0f, "%.0f%%", 0)) {
				c.hudBgOpacity = bgPct / 100.0f;
				SettingsChanged();
			}
			HelpMarker("Position, bar width and distances apply to followers you haven't placed yourself.");
			Check("Hide after a while", &c.hudAutoHide, "Each widget fades out after the delay and comes back when that follower's health, magicka or stamina changes.");
			if (c.hudAutoHide) {
				ImGuiMCP::SetNextItemWidth(200.0f);
				if (ImGuiMCP::SliderFloat("Hide after", &c.hudHideDelay, 1.0f, 60.0f, "%.0f s", 0)) SettingsChanged();
			}
			Check("Show wage", &c.hudShowSalary, "Needs the salary option on the Settings tab.");
			ImGuiMCP::SameLine();
			Check("Show resistances", &c.hudShowResists);
			ImGuiMCP::SameLine();
			Check("Show home", &c.hudShowHome);
			if (ImGuiMCP::Button("Edit HUD layout")) {
				if (g_hudEdit) {
					g_hudEditReset = true;
					g_hudEdit->IsOpen = true;
				}
				if (g_window) g_window->IsOpen = false;
			}
			HelpMarker("Each follower's widget becomes a box you can drag to move and drag by its corner to resize.");
			ImGuiMCP::SameLine();
			if (ImGuiMCP::Button("Reset layout")) {
				Task([]() {
					auto& r = Roster::Get();
					std::scoped_lock l(r.Mutex());
					for (auto& f : r.List()) f.hudX = f.hudY = f.hudW = -1.0f;
				});
			}
			ImGuiMCP::EndDisabled();
		}

		void DrawSettings()
		{
			auto& c = Config();

			ImGuiMCP::SeparatorText("Roster");
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::SliderInt("Max followers", &c.maxFollowers, 1, 100, "%d", 0)) SettingsChanged();
			Check("Adopt followers recruited with vanilla dialogue", &c.adoptVanillaRecruits,
				"Anyone you recruit with their normal \"Follow me\" line (including paid hirelings) joins the SFF roster.");
			Check("Activating a follower opens their menu", &c.activationMenu,
				"Press E on a follower to get Talk / Wait / Inventory / Manage. Sneak + E keeps vanilla behaviour.");
			ImGuiMCP::BeginDisabled(!c.activationMenu);
			{
				const char* styles[] = { "Menu framework window", "SkyUI look" };
				ImGuiMCP::SetNextItemWidth(220.0f);
				if (ImGuiMCP::Combo("Activation menu style", &c.activationMenuStyle, styles, 2, -1)) SettingsChanged();
				HelpMarker("SkyUI look: borderless black panel with list entries and keyboard navigation (Up/Down, E/Enter, Tab/Esc).");
			}
			ImGuiMCP::EndDisabled();
			Check("Notifications", &c.notifications, "Master switch. Turn individual kinds on or off below.");
			ImGuiMCP::BeginDisabled(!c.notifications);
			if (ImGuiMCP::TreeNodeEx("Which notifications", 0)) {
				for (std::size_t i = 0; i < c.notes.size(); ++i) {
					Check(NoteLabels[i], &c.notes[i]);
				}
				ImGuiMCP::TreePop();
			}
			ImGuiMCP::EndDisabled();

			ImGuiMCP::SeparatorText("Movement");
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::SliderFloat("Follower spacing", &c.followerSpacing, 32.0f, 512.0f, "%.0f", 0)) SettingsChanged();
			HelpMarker("Space each follower keeps from the one in front (vanilla 192). Lower = tighter group.");
			Check("Catch up when left behind", &c.catchUp);
			ImGuiMCP::BeginDisabled(!c.catchUp);
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::SliderFloat("Catch-up distance", &c.catchUpDistance, 256.0f, 4096.0f, "%.0f", 0)) SettingsChanged();
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::SliderFloat("Catch-up speed", &c.catchUpSpeedMult, 1.1f, 3.0f, "x%.1f", 0)) SettingsChanged();
			ImGuiMCP::EndDisabled();
			if (Check("Wander when you stand still", &c.idleSandbox,
				"Off: followers stay put next to you instead of wandering off to sit or look around while you're idle. "
				"Waiting followers still relax where you left them.")) {
				Task([]() { Roster::Get().ReapplyAll(); });
			}
			Check("Teleport stragglers", &c.autoTeleport, "Followers who are very far away, or stuck in another cell, are moved to you (never during combat).");
			ImGuiMCP::BeginDisabled(!c.autoTeleport);
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::SliderFloat("Teleport distance", &c.teleportDistance, 1024.0f, 16384.0f, "%.0f", 0)) SettingsChanged();
			ImGuiMCP::EndDisabled();

			ImGuiMCP::SeparatorText("Protection");
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::Combo("Essential status", &c.essentialStatus, EssentialNames, static_cast<int>(std::size(EssentialNames)), -1)) SettingsChanged();
			HelpMarker("For all followers, unless set on their own page.\nEssential: can't die. Protected: only you can kill them. "
			           "Mortal: can die. NPC default: leaves it as the game set it.");
			Check("Essential means essential (block scripted kills)", &c.blockScriptedKills,
				"Mods such as death chance mods kill followers with a script, which the essential flag doesn't stop. "
				"With this on, followers who are essential (by SFF's setting, or by the game when set to NPC default) can't be killed at all, "
				"whoever or whatever tries. Set a follower to Mortal if you want them to be able to die.");
			ImGuiMCP::BeginDisabled(!c.friendlyFire);
			Check("Followers are immune to friendly fire", &c.friendlyFireImmune,
				"Needs Friendly fire protection on the Optional tab. Can be changed per follower on their page.");
			ImGuiMCP::EndDisabled();

			ImGuiMCP::SeparatorText("Summoning");
			Check("Give me the Call Followers power (lesser power)", &c.grantSummonPower);
			Check("Give me the Call Followers spell (Conjuration, 60 magicka)", &c.grantSummonSpell,
				"A regular spell you can put in either hand. Both can be on at once.");
			Check("Summoning also calls followers who are waiting", &c.summonIncludesWaiting);
			Check("Power and hotkey open a picker", &c.summonOpensPicker, "Choose who to call, or call everyone. Off: always calls everyone.");

			ImGuiMCP::SeparatorText("Training");
			Check("Train skills with followers (you learn)", &c.trainWithFollowers);
			ImGuiMCP::BeginDisabled(!c.trainWithFollowers);
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::SliderInt("Gold per skill level", &c.trainingCostPerLevel, 0, 50, "%d", 0)) SettingsChanged();
			Check("Vanilla limit: 5 trainings per level", &c.vanillaTrainingLimit);
			ImGuiMCP::EndDisabled();
			Check("Teach skills to followers", &c.teachSkills);
			ImGuiMCP::BeginDisabled(!c.teachSkills);
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::SliderInt("Lessons per follower per level", &c.teachPerLevel, 1, 20, "%d", 0)) SettingsChanged();
			ImGuiMCP::EndDisabled();
			Check("Teach spells to followers", &c.teachSpells);
			ImGuiMCP::BeginDisabled(!c.teachSpells);
			Check("Require the spell's skill level", &c.teachSpellsRequireSkill);
			ImGuiMCP::EndDisabled();
			Check("Teach shouts to followers (experimental)", &c.teachShouts,
				"Only shouts you know. Quest shouts (Call Dragon, Dragonrend, Call of Valor) and DLC summon/scripted shouts are blocked.");
			ImGuiMCP::BeginDisabled(!c.teachShouts);
			Check("Allow Unrelenting Force (can knock you and allies over)", &c.teachShoutsAllowAllyKnockdown);
			Check("Allow quest and scripted shouts (risky)", &c.teachShoutsAllowQuest,
				"Call Dragon, Dragonrend, Call of Valor, Summon Durnehviir, Soul Tear, Bend Will. Their scripts expect the player "
				"or a quest stage; on a follower they may do nothing, misfire or interfere with quests. Forget removes them again.");
			ImGuiMCP::EndDisabled();

			ImGuiMCP::SeparatorText("Party uniform");
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::SliderFloat("Copy cost (x item value)", &c.uniformCostMult, 0.0f, 3.0f, "%.2f", 0)) SettingsChanged();
			HelpMarker("0 makes uniform copies free.");
			Check("Uniform switches on \"wear only gear I give them\"", &c.uniformLocksOutfit,
				"Otherwise followers change back into their default outfit.");
			if (ImGuiMCP::Button("Open uniform window")) OpenUniform();

			ImGuiMCP::SeparatorText("Payments");
			Check("Paid gold goes to the follower", &c.goldToFollower,
				"Off: training and wages are spent. On: the follower keeps the gold (you could take it back from their inventory).");

			ImGuiMCP::SeparatorText("Equipment");
			Check("Followers recharge enchanted weapons with soul gems", &c.rechargeEnchantments);
			ImGuiMCP::BeginDisabled(!c.rechargeEnchantments);
			ImGuiMCP::SetNextItemWidth(200.0f);
			float pct = c.rechargeThreshold * 100.0f;
			if (ImGuiMCP::SliderFloat("Recharge below", &pct, 5.0f, 95.0f, "%.0f%%", 0)) {
				c.rechargeThreshold = pct / 100.0f;
				SettingsChanged();
			}
			ImGuiMCP::EndDisabled();

			ImGuiMCP::SeparatorText("Potions");
			Check("Followers drink potions when hurt", &c.usePotions,
				"In combat they drink restore health, magicka or stamina potions from their own inventory.");
			ImGuiMCP::BeginDisabled(!c.usePotions);
			ImGuiMCP::SetNextItemWidth(200.0f);
			float potPct = c.potionThreshold * 100.0f;
			if (ImGuiMCP::SliderFloat("Drink below", &potPct, 5.0f, 95.0f, "%.0f%%", 0)) {
				c.potionThreshold = potPct / 100.0f;
				SettingsChanged();
			}
			ImGuiMCP::EndDisabled();
			Check("Followers drink fortify potions in combat", &c.useFortifyPotions,
				"One at a time, only effects that suit their weapons, spells and armour, and never while the same effect is still running.");

			ImGuiMCP::SeparatorText("Salary");
			Check("Followers expect a salary", &c.salary, "Recruiting fees (vanilla or Dynamic Mercenary Fees) are separate; this is an ongoing wage.");
			ImGuiMCP::BeginDisabled(!c.salary);
			int scope = static_cast<int>(c.salaryScope);
			const char* scopes[] = { "All followers", "Hirelings only", "Everyone except hirelings" };
			ImGuiMCP::SetNextItemWidth(240.0f);
			if (ImGuiMCP::Combo("Applies to", &scope, scopes, 3, -1)) {
				c.salaryScope = static_cast<SalaryScope>(scope);
				SettingsChanged();
			}
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::SliderInt("Pay every (days)", &c.salaryPeriodDays, 1, 30, "%d", 0)) SettingsChanged();
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::SliderInt("Base wage", &c.salaryBase, 0, 1000, "%d", 0)) SettingsChanged();
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::SliderInt("Extra per follower level", &c.salaryPerLevel, 0, 100, "%d", 0)) SettingsChanged();
			Check("They leave if unpaid", &c.leaveWhenUnpaid);
			ImGuiMCP::BeginDisabled(!c.leaveWhenUnpaid);
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::SliderInt("Missed payments allowed", &c.salaryGracePeriods, 0, 10, "%d", 0)) SettingsChanged();
			ImGuiMCP::EndDisabled();
			ImGuiMCP::EndDisabled();

			ImGuiMCP::SeparatorText("Interface");
			ImGuiMCP::SetNextItemWidth(200.0f);
			if (ImGuiMCP::SliderFloat("Window opacity", &c.windowOpacity, 0.2f, 1.0f, "%.2f", 0)) SettingsChanged();
			Check("High-contrast controls", &c.highContrast, "Solid backgrounds for checkboxes, sliders and buttons so they stand out.");
			ImGuiMCP::BeginDisabled(!c.highContrast);
			{
				struct Preset { const char* name; std::uint32_t rgb; };
				static constexpr Preset presets[] = {
					{ "Steel blue", 0x8CBFFF }, { "Amber", 0xFFB347 }, { "Moss green", 0x8FD18F },
					{ "Crimson", 0xFF6B6B }, { "Silver", 0xC8C8C8 }, { "Violet", 0xB59CFF }, { "Teal", 0x5ED6C8 },
				};
				auto toVec = [](std::uint32_t rgb) {
					return ImVec4{ ((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, 1.0f };
				};
				ImGuiMCP::Text("Contrast colour");
				ImGuiMCP::SameLine();
				ImGuiMCP::ColorButton("##current", toVec(c.accentColor), ImGuiColorEditFlags_NoTooltip, ImVec2{ 40.0f, 18.0f });
				ImGuiMCP::SameLine();
				ImGuiMCP::TextDisabled("click anywhere in the colour field or on a swatch");

				// quick swatches
				for (int i = 0; i < static_cast<int>(std::size(presets)); ++i) {
					ImGuiMCP::PushID(i);
					if (i) ImGuiMCP::SameLine();
					if (ImGuiMCP::ColorButton(presets[i].name, toVec(presets[i].rgb), 0, ImVec2{ 28.0f, 28.0f })) {
						c.accentColor = presets[i].rgb;
						SettingsChanged();
					}
					ImGuiMCP::PopID();
				}

				// full spectrum: hue bar + saturation/value square, pick by clicking
				float col[3] = { ((c.accentColor >> 16) & 0xFF) / 255.0f, ((c.accentColor >> 8) & 0xFF) / 255.0f, (c.accentColor & 0xFF) / 255.0f };
				ImGuiMCP::SetNextItemWidth(260.0f);
				if (ImGuiMCP::ColorPicker3("##accentpicker", col,
						ImGuiColorEditFlags_PickerHueBar | ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoInputs |
						ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_NoSmallPreview)) {
					auto to8 = [](float v) { return static_cast<std::uint32_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
					c.accentColor = (to8(col[0]) << 16) | (to8(col[1]) << 8) | to8(col[2]);
					SettingsChanged();
				}
			}
			ImGuiMCP::EndDisabled();

			Check("SkyUI look for all windows", &c.skyuiTheme, "Black panels, thin light borders and square corners on every SFF window.");

			ImGuiMCP::SeparatorText("Hotkeys");
			ImGuiMCP::TextDisabled("For a combination, hold the first key, press the second, then release both.");
			KeyBind("Open this window", &c.menuHotkey);
			KeyBind("Summon followers", &c.summonHotkey);
			KeyBind("Show/hide follower HUD bars", &c.hudHotkey);
			if (c.recruitAnyone) KeyBind("Recruit the person you're looking at", &c.recruitHotkey);
		}

		// ---- Conflicts tab ------------------------------------------------
		void DrawConflicts()
		{
			if (ImGuiMCP::Button("Rescan")) Task([]() { Conflicts::Scan(); });
			ImGuiMCP::SameLine();
			ImGuiMCP::TextDisabled("Checks requirements, known follower mods, and plugins that edit vanilla follower records.");
			ImGuiMCP::Separator();

			if (ImGuiMCP::BeginTable("conflicts", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders, ImVec2{ 0, 0 }, 0.0f)) {
				ImGuiMCP::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 90.0f, 0);
				ImGuiMCP::TableSetupColumn("Mod / record", ImGuiTableColumnFlags_WidthFixed, 260.0f, 0);
				ImGuiMCP::TableSetupColumn("Details", 0, 0.0f, 0);
				ImGuiMCP::TableHeadersRow();
				for (auto& e : Conflicts::Results()) {
					ImGuiMCP::TableNextRow(0, 0.0f);
					ImGuiMCP::TableNextColumn();
					using S = Conflicts::Severity;
					switch (e.severity) {
					case S::kOK:       ImGuiMCP::TextColored(kGreen, "OK"); break;
					case S::kInfo:     ImGuiMCP::TextColored(kBlue, "Info"); break;
					case S::kOverlap:  ImGuiMCP::TextColored(kYellow, "Overlap"); break;
					case S::kConflict: ImGuiMCP::TextColored(kRed, "Conflict"); break;
					case S::kMissing:  ImGuiMCP::TextColored(kRed, "Missing"); break;
					}
					ImGuiMCP::TableNextColumn(); ImGuiMCP::TextWrapped("%s", e.title.c_str());
					ImGuiMCP::TableNextColumn(); ImGuiMCP::TextWrapped("%s", e.detail.c_str());
				}
				ImGuiMCP::EndTable();
			}
		}

		// Optional SkyUI look for every SFF window: black panels, thin light borders,
		// square corners. Pushed before the window begins, popped when the scope ends.
		struct ThemeScope
		{
			int colors{ 0 };
			int vars{ 0 };

			ThemeScope()
			{
				if (!Config().skyuiTheme) return;
				auto col = [this](ImGuiCol a_idx, ImVec4 a_c) { ImGuiMCP::PushStyleColor(a_idx, a_c); ++colors; };
				auto var = [this](ImGuiStyleVar a_idx, float a_v) { ImGuiMCP::PushStyleVar(a_idx, a_v); ++vars; };
				const ImVec4 line{ 1.0f, 1.0f, 1.0f, 0.35f };
				col(ImGuiCol_WindowBg, ImVec4{ 0.0f, 0.0f, 0.0f, 1.0f });
				col(ImGuiCol_ChildBg, ImVec4{ 0.0f, 0.0f, 0.0f, 0.0f });
				col(ImGuiCol_PopupBg, ImVec4{ 0.04f, 0.04f, 0.04f, 0.96f });
				col(ImGuiCol_Border, line);
				col(ImGuiCol_Separator, line);
				col(ImGuiCol_Text, ImVec4{ 0.92f, 0.92f, 0.90f, 1.0f });
				col(ImGuiCol_TextDisabled, ImVec4{ 0.58f, 0.58f, 0.55f, 1.0f });
				col(ImGuiCol_TitleBg, ImVec4{ 0.0f, 0.0f, 0.0f, 1.0f });
				col(ImGuiCol_TitleBgActive, ImVec4{ 0.0f, 0.0f, 0.0f, 1.0f });
				col(ImGuiCol_TitleBgCollapsed, ImVec4{ 0.0f, 0.0f, 0.0f, 1.0f });
				col(ImGuiCol_FrameBg, ImVec4{ 1.0f, 1.0f, 1.0f, 0.06f });
				col(ImGuiCol_FrameBgHovered, ImVec4{ 1.0f, 1.0f, 1.0f, 0.12f });
				col(ImGuiCol_FrameBgActive, ImVec4{ 1.0f, 1.0f, 1.0f, 0.18f });
				col(ImGuiCol_Button, ImVec4{ 1.0f, 1.0f, 1.0f, 0.06f });
				col(ImGuiCol_ButtonHovered, ImVec4{ 1.0f, 1.0f, 1.0f, 0.14f });
				col(ImGuiCol_ButtonActive, ImVec4{ 1.0f, 1.0f, 1.0f, 0.22f });
				col(ImGuiCol_Header, ImVec4{ 1.0f, 1.0f, 1.0f, 0.12f });
				col(ImGuiCol_HeaderHovered, ImVec4{ 1.0f, 1.0f, 1.0f, 0.10f });
				col(ImGuiCol_HeaderActive, ImVec4{ 1.0f, 1.0f, 1.0f, 0.18f });
				col(ImGuiCol_Tab, ImVec4{ 0.0f, 0.0f, 0.0f, 1.0f });
				col(ImGuiCol_TabHovered, ImVec4{ 1.0f, 1.0f, 1.0f, 0.14f });
				col(ImGuiCol_TabActive, ImVec4{ 1.0f, 1.0f, 1.0f, 0.20f });
				col(ImGuiCol_CheckMark, ImVec4{ 0.92f, 0.92f, 0.90f, 1.0f });
				col(ImGuiCol_SliderGrab, ImVec4{ 0.85f, 0.85f, 0.82f, 1.0f });
				col(ImGuiCol_ScrollbarBg, ImVec4{ 0.0f, 0.0f, 0.0f, 0.0f });
				col(ImGuiCol_TableHeaderBg, ImVec4{ 1.0f, 1.0f, 1.0f, 0.08f });
				col(ImGuiCol_TableBorderStrong, line);
				col(ImGuiCol_TableRowBgAlt, ImVec4{ 1.0f, 1.0f, 1.0f, 0.03f });
				col(ImGuiCol_ResizeGrip, ImVec4{ 1.0f, 1.0f, 1.0f, 0.15f });
				var(ImGuiStyleVar_WindowRounding, 0.0f);
				var(ImGuiStyleVar_ChildRounding, 0.0f);
				var(ImGuiStyleVar_FrameRounding, 0.0f);
				var(ImGuiStyleVar_PopupRounding, 0.0f);
				var(ImGuiStyleVar_TabRounding, 0.0f);
				var(ImGuiStyleVar_GrabRounding, 0.0f);
				var(ImGuiStyleVar_ScrollbarRounding, 0.0f);
				var(ImGuiStyleVar_WindowBorderSize, 1.0f);
				auto var2 = [this](ImGuiStyleVar a_idx, ImVec2 a_v) { ImGuiMCP::PushStyleVar(a_idx, a_v); ++vars; };
				var2(ImGuiStyleVar_WindowPadding, ImVec2{ 22.0f, 16.0f });
				var2(ImGuiStyleVar_FramePadding, ImVec2{ 8.0f, 4.0f });
				var2(ImGuiStyleVar_ItemSpacing, ImVec2{ 8.0f, 6.0f });
			}
			~ThemeScope()
			{
				if (colors) ImGuiMCP::PopStyleColor(colors);
				if (vars) ImGuiMCP::PopStyleVar(vars);
			}
			ThemeScope(const ThemeScope&) = delete;
			ThemeScope& operator=(const ThemeScope&) = delete;
		};

		// Window frame shared by all SFF windows. In SkyUI look the title bar is replaced
		// by the same header the activation menu uses (capitalised name, grey subtitle,
		// divider) and a key-hint footer.
		bool BeginSFFWindow(const char* a_id, std::string a_title, const std::string& a_subtitle, bool* a_open, ImGuiWindowFlags a_flags)
		{
			const bool sky = Config().skyuiTheme;
			if (sky) a_flags |= ImGuiWindowFlags_NoTitleBar;
			const bool visible = ImGuiMCP::Begin(a_id, a_open, a_flags);
			if (visible && sky) {
				std::ranges::transform(a_title, a_title.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
				ImGuiMCP::SetWindowFontScale(1.35f);
				ImGuiMCP::Text("%s", a_title.c_str());
				ImGuiMCP::SetWindowFontScale(1.0f);
				if (!a_subtitle.empty()) {
					ImGuiMCP::TextColored(ImVec4{ 0.65f, 0.65f, 0.62f, 1.0f }, "%s", a_subtitle.c_str());
				}
				ImGuiMCP::Separator();
				ImGuiMCP::Dummy(ImVec2{ 0.0f, 4.0f });
			}
			return visible;
		}

		void SFFWindowFooter()
		{
			if (!Config().skyuiTheme) return;
			ImGuiMCP::Dummy(ImVec2{ 0.0f, 6.0f });
			ImGuiMCP::Separator();
			ImGuiMCP::TextColored(ImVec4{ 0.55f, 0.55f, 0.52f, 1.0f }, "Esc / Tab  Close");
		}

		ImVec4 Accent(float a_mul, float a_alpha = 1.0f)
		{
			const auto c = Config().accentColor;
			const float r = ((c >> 16) & 0xFF) / 255.0f, g = ((c >> 8) & 0xFF) / 255.0f, b = (c & 0xFF) / 255.0f;
			return ImVec4{ std::min(1.0f, r * a_mul), std::min(1.0f, g * a_mul), std::min(1.0f, b * a_mul), a_alpha };
		}

		int PushContrast()
		{
			if (!Config().highContrast) return 0;
			ImGuiMCP::PushStyleColor(ImGuiCol_FrameBg, Accent(0.28f));
			ImGuiMCP::PushStyleColor(ImGuiCol_FrameBgHovered, Accent(0.40f));
			ImGuiMCP::PushStyleColor(ImGuiCol_FrameBgActive, Accent(0.52f));
			ImGuiMCP::PushStyleColor(ImGuiCol_CheckMark, Accent(1.0f));
			ImGuiMCP::PushStyleColor(ImGuiCol_SliderGrab, Accent(0.95f));
			ImGuiMCP::PushStyleColor(ImGuiCol_Button, Accent(0.38f));
			ImGuiMCP::PushStyleColor(ImGuiCol_ButtonHovered, Accent(0.52f));
			ImGuiMCP::PushStyleColor(ImGuiCol_Header, Accent(0.38f));
			ImGuiMCP::PushStyleColor(ImGuiCol_Border, Accent(0.70f));
			return 9;
		}

		// Remember a window's size once the user lets go of the mouse after resizing.
		void TrackSize(Settings::WinSize& a_sz)
		{
			const auto cur = ImGuiMCP::GetWindowSize();
			if (ImGuiMCP::IsMouseDown(0)) return;
			if (std::fabs(cur.x - a_sz.w) > 1.0f || std::fabs(cur.y - a_sz.h) > 1.0f) {
				a_sz.w = cur.x;
				a_sz.h = cur.y;
				Config().Save();
			}
		}

		void NextSize(const Settings::WinSize& a_sz, ImVec2 a_default)
		{
			const ImVec2 size = (a_sz.w > 50.0f && a_sz.h > 50.0f) ? ImVec2{ a_sz.w, a_sz.h } : a_default;
			ImGuiMCP::SetNextWindowSize(size, ImGuiCond_FirstUseEver);
		}

		// Applied right after Begin() of each SFF window.
		void WindowCommon(Settings::WinSize& a_sz)
		{
			TrackSize(a_sz);
		}

		void DrawContent()
		{
			PollBinder();
			const int pushed = PushContrast();
			if (ImGuiMCP::BeginTabBar("##sfftabs", 0)) {
				const ImGuiTabItemFlags followersFlags = g_showFollowersTab.exchange(false) ? ImGuiTabItemFlags_SetSelected : 0;
				if (ImGuiMCP::BeginTabItem("Followers", nullptr, followersFlags)) { DrawFollowers(); ImGuiMCP::EndTabItem(); }
				if (ImGuiMCP::BeginTabItem("Settings", nullptr, 0)) { DrawSettings(); ImGuiMCP::EndTabItem(); }
				if (ImGuiMCP::BeginTabItem("Optional", nullptr, 0)) { DrawOptional(); ImGuiMCP::EndTabItem(); }
				const auto n = Conflicts::CountAtLeast(Conflicts::Severity::kOverlap);
				const auto label = n ? fmt::format("Conflicts ({})###conf", n) : std::string("Conflicts###conf");
				if (ImGuiMCP::BeginTabItem(label.c_str(), nullptr, 0)) { DrawConflicts(); ImGuiMCP::EndTabItem(); }
				ImGuiMCP::EndTabBar();
			}
			if (pushed) ImGuiMCP::PopStyleColor(pushed);
		}

		void RefreshUniform(bool a_force = false)
		{
			if (!a_force && std::chrono::steady_clock::now() - g_uniStamp < 750ms) return;
			if (g_uniPending.exchange(true)) return;
			Task([]() {
				auto snap = Uniform::BuildSnapshot();
				{
					std::scoped_lock l(g_uniLock);
					g_uni = std::move(snap);
					g_uniStamp = std::chrono::steady_clock::now();
				}
				g_uniPending = false;
			});
		}

		void UniformTask(std::function<void()> a_fn)
		{
			Task([fn = std::move(a_fn)]() {
				fn();
				auto snap = Uniform::BuildSnapshot();
				std::scoped_lock l(g_uniLock);
				g_uni = std::move(snap);
				g_uniStamp = std::chrono::steady_clock::now();
			});
		}

		bool ContainsNoCase(const std::string& a_hay, const char* a_needle)
		{
			if (!a_needle || !*a_needle) return true;
			std::string h = a_hay, n = a_needle;
			std::ranges::transform(h, h.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			std::ranges::transform(n, n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return h.find(n) != std::string::npos;
		}

		void __stdcall RenderUniform()
		{
			ThemeScope theme;
			if (g_uniReset.exchange(false)) {
				g_uniSel.clear();
				RefreshUniform(true);
			} else {
				RefreshUniform();
			}
			Uniform::Snapshot s;
			{
				std::scoped_lock l(g_uniLock);
				s = g_uni;
			}
			const float mult = Config().uniformCostMult;

			auto* vp = ImGuiMCP::GetMainViewport();
			ImGuiMCP::SetNextWindowPos(ImVec2{ vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f }, ImGuiCond_Appearing, ImVec2{ 0.5f, 0.5f });
			NextSize(Config().uniformSize, ImVec2{ vp->Size.x * 0.6f, vp->Size.y * 0.7f });
			ImGuiMCP::SetNextWindowBgAlpha(Config().windowOpacity);
			bool open = true;
			const int pushed = PushContrast();
			if (BeginSFFWindow("Party Uniform##SFFUniform", "Party Uniform", "", &open, ImGuiWindowFlags_NoCollapse)) {
				WindowCommon(Config().uniformSize);
				ImGuiMCP::TextWrapped("The uniform is whatever you put in the uniform chest. Followers you choose get exact copies (enchantments and "
				                      "tempering included) and wear them; your own pieces stay in the chest. Each copy costs its value x %.2f in gold.", mult);
				ImGuiMCP::Separator();

				// ---- left: the uniform chest
				ImGuiMCP::BeginChild("##uniLeft", ImVec2{ vp->Size.x * 0.32f, 0.0f }, ImGuiChildFlags_Border, 0);
				if (ImGuiMCP::Button("Open uniform chest")) {
					if (g_uniformWin) g_uniformWin->IsOpen = false;
					if (g_window) g_window->IsOpen = false;
					Task([]() { Storage::Open(Storage::Chest::kUniform); });
				}
				HelpMarker("Put the uniform pieces in this chest; they stay stored there until you take them out. "
				           "Whatever is in it is the uniform.");
				ImGuiMCP::SeparatorText(fmt::format("Uniform ({} pieces, {} gold per follower)", s.pieces.size(),
					static_cast<int>(std::lround(s.setValue * mult))).c_str());
				if (s.pieces.empty()) ImGuiMCP::TextDisabled("The uniform chest is empty.");
				for (std::size_t pi = 0; pi < s.pieces.size(); ++pi) {
					auto& p = s.pieces[pi];
					ImGuiMCP::Text("%s", p.name.c_str());
					ImGuiMCP::SameLine();
					ImGuiMCP::TextDisabled("%s, %d gold%s", p.kind.c_str(), p.value, p.kind == "Ammo" ? " per 50" : "");
				}
				for (auto& c : s.slotClashes) ImGuiMCP::TextColored(kYellow, "Same slot: %s", c.c_str());
				ImGuiMCP::EndChild();
				ImGuiMCP::SameLine(0.0f, -1.0f);

				// ---- right: who wears it
				ImGuiMCP::BeginChild("##uniRight", ImVec2{ 0.0f, 0.0f }, ImGuiChildFlags_Border, 0);
				ImGuiMCP::SeparatorText("Followers");
				ImGuiMCP::TextDisabled("Your gold: %d", s.gold);
				if (s.followers.empty()) ImGuiMCP::TextDisabled("You have no followers.");
				std::int32_t selCost = 0;
				for (auto& f : s.followers) {
					ImGuiMCP::PushID(static_cast<int>(f.ref));
					bool sel = g_uniSel.contains(f.ref);
					if (ImGuiMCP::Checkbox("##sel", &sel)) {
						if (sel) g_uniSel.insert(f.ref); else g_uniSel.erase(f.ref);
					}
					if (sel) selCost += f.cost;
					ImGuiMCP::SameLine();
					ImGuiMCP::Text("%s", f.name.c_str());
					ImGuiMCP::SameLine(220.0f, -1.0f);
					if (s.pieces.empty()) {
						ImGuiMCP::TextDisabled("-");
					} else if (f.missing == 0) {
						ImGuiMCP::TextColored(kGreen, "Has the full uniform");
					} else {
						ImGuiMCP::Text("Needs %d piece%s: %d gold", f.missing, f.missing == 1 ? "" : "s", f.cost);
					}
					if (f.wearing) {
						ImGuiMCP::SameLine();
						ImGuiMCP::TextDisabled("(issued)");
					}
					ImGuiMCP::PopID();
				}
				ImGuiMCP::Separator();
				if (ImGuiMCP::Button("Select all")) {
					for (auto& f : s.followers) g_uniSel.insert(f.ref);
				}
				ImGuiMCP::SameLine();
				if (ImGuiMCP::Button("Select none")) g_uniSel.clear();

				const std::vector<RE::FormID> chosen(g_uniSel.begin(), g_uniSel.end());
				ImGuiMCP::BeginDisabled(chosen.empty() || s.pieces.empty() || selCost > s.gold);
				if (ImGuiMCP::Button(fmt::format("Outfit selected ({} gold)", selCost).c_str())) {
					UniformTask([chosen]() { Uniform::ApplyTo(chosen); });
				}
				ImGuiMCP::EndDisabled();
				if (selCost > s.gold) {
					ImGuiMCP::SameLine();
					ImGuiMCP::TextColored(kRed, "Not enough gold");
				}
				ImGuiMCP::BeginDisabled(chosen.empty());
				if (ImGuiMCP::Button("Take uniform off selected")) {
					UniformTask([chosen]() { Uniform::RemoveFrom(chosen); });
				}
				ImGuiMCP::EndDisabled();
				HelpMarker("Removes only the pieces SFF gave them. No refund.");
				ImGuiMCP::EndChild();
				SFFWindowFooter();
			}
			ImGuiMCP::End();
			if (pushed) ImGuiMCP::PopStyleColor(pushed);
			if (TakeEsc(true)) open = false;
			if (!open && g_uniformWin) g_uniformWin->IsOpen = false;
		}

		// ---- Sell loot window ------------------------------------------------
		void RefreshSell(bool a_force = false)
		{
			if (!a_force && std::chrono::steady_clock::now() - g_sellStamp < 750ms) return;
			if (g_sellPending.exchange(true)) return;
			Task([ref = g_sellRef.load()]() {
				auto snap = Selling::Build(ref);
				{
					std::scoped_lock l(g_sellLock);
					g_sell = std::move(snap);
					g_sellStamp = std::chrono::steady_clock::now();
				}
				g_sellPending = false;
			});
		}

		void __stdcall RenderSell()
		{
			ThemeScope theme;
			if (g_sellReset.exchange(false)) {
				RefreshSell(true);
			} else {
				RefreshSell();
			}
			Selling::Snapshot s;
			{
				std::scoped_lock l(g_sellLock);
				s = g_sell;
			}
			auto* vp = ImGuiMCP::GetMainViewport();
			ImGuiMCP::SetNextWindowPos(ImVec2{ vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f }, ImGuiCond_Appearing, ImVec2{ 0.5f, 0.5f });
			NextSize(Config().pickerSize, ImVec2{ 520.0f, 480.0f });
			ImGuiMCP::SetNextWindowBgAlpha(Config().windowOpacity);
			bool open = true;
			const int pushed = PushContrast();
			const auto title = s.name.empty() ? std::string("Send to sell") : "Send " + s.name + " to sell";
			if (BeginSFFWindow("Send to sell##SFFSell", title.c_str(), "", &open, ImGuiWindowFlags_NoCollapse)) {
				WindowCommon(Config().pickerSize);
				if (s.follower != g_sellRef.load() || s.name.empty()) {
					ImGuiMCP::TextDisabled("Loading...");
				} else if (s.away && s.awayKind == 1) {
					ImGuiMCP::TextWrapped("%s is away in %s buying Hearthfire supplies. Back in about %.0f hours.",
						s.name.c_str(), s.awayCity.c_str(), s.hoursLeft);
				} else if (s.away) {
					ImGuiMCP::TextWrapped("%s is away in %s selling loot (%d gold). Back in about %.0f hours.",
						s.name.c_str(), s.awayCity.c_str(), s.awayGold, s.hoursLeft);
				} else {
					ImGuiMCP::TextWrapped("%s takes everything in the sale chest and sells it at %.0f%% of its value (their Speech is %d).",
						s.name.c_str(), 100.0f / s.priceDivisor, s.speech);
					if (ImGuiMCP::Button("Open sale chest")) {
						if (g_sellWin) g_sellWin->IsOpen = false;
						if (g_window) g_window->IsOpen = false;
						Task([]() { Storage::Open(Storage::Chest::kSale); });
					}
					HelpMarker("A normal container window. Whatever you put in stays there until someone is sent off with it.");
					ImGuiMCP::SeparatorText("In the sale chest");
					std::int32_t total = 0, pieces = 0;
					ImGuiMCP::BeginChild("##sellList", ImVec2{ 0.0f, -110.0f }, ImGuiChildFlags_Border, 0);
					if (s.rows.empty()) ImGuiMCP::TextDisabled("Empty.");
					for (auto& r : s.rows) {
						const auto price = Selling::Price(r.value, r.count, s.priceDivisor);
						total += price;
						pieces += r.count;
						ImGuiMCP::Text("%s x%d", r.name.c_str(), r.count);
						ImGuiMCP::SameLine();
						ImGuiMCP::TextDisabled("%d gold", price);
					}
					ImGuiMCP::EndChild();
					ImGuiMCP::Text("%d item%s, about %d gold", pieces, pieces == 1 ? "" : "s", total);

					std::vector<std::string> labels;
					for (int c = 0; c < Selling::kCityCount; ++c) {
						labels.push_back(s.hours[c] > 0.0f ? fmt::format("{} (about {:.0f} h there and back)", Selling::kCities[c].name, s.hours[c])
						                                   : fmt::format("{} (not found)", Selling::kCities[c].name));
					}
					std::vector<const char*> ptrs;
					for (auto& l : labels) ptrs.push_back(l.c_str());
					ImGuiMCP::SetNextItemWidth(320.0f);
					ImGuiMCP::Combo("City", &g_sellCity, ptrs.data(), static_cast<int>(ptrs.size()), -1);
					g_sellCity = std::clamp(g_sellCity, 0, Selling::kCityCount - 1);
					ImGuiMCP::BeginDisabled(s.rows.empty() || s.hours[g_sellCity] <= 0.0f);
					if (ImGuiMCP::Button(fmt::format("Send {} to {}", s.name, Selling::kCities[g_sellCity].name).c_str())) {
						Task([ref = s.follower, city = g_sellCity]() { Selling::Send(ref, city); });
						open = false;
					}
					ImGuiMCP::EndDisabled();
					HelpMarker("They leave right away and are really in that city while away. The trip length depends on how far the city is from you.");
				}
				SFFWindowFooter();
			}
			ImGuiMCP::End();
			if (pushed) ImGuiMCP::PopStyleColor(pushed);
			if (TakeEsc(true)) open = false;
			if (!open && g_sellWin) g_sellWin->IsOpen = false;
		}

		// ---- Hearthfire supplies window -------------------------------------
		void RefreshSupplies(bool a_force = false)
		{
			if (!a_force && std::chrono::steady_clock::now() - g_supStamp < 750ms) return;
			if (g_supPending.exchange(true)) return;
			Task([ref = g_supRef.load()]() {
				auto snap = Supplies::Build(ref);
				{
					std::scoped_lock l(g_supLock);
					g_sup = std::move(snap);
					g_supStamp = std::chrono::steady_clock::now();
				}
				g_supPending = false;
			});
		}

		void FillSupplies(const Supplies::Snapshot& a_s)
		{
			const auto secs = Supplies::Sections();
			std::vector<std::int32_t> need(Supplies::MaterialCount(), 0);
			for (std::size_t i = 0; i < secs.size(); ++i) {
				if (secs[i].wing < 0 && i < g_supBase.size() && g_supBase[i]) Supplies::AddSection(i, secs[i].wing == -2 ? 1 : g_supHouses, need);
			}
			for (int w = 0; w < 3; ++w) {
				int option = 0;
				for (std::size_t i = 0; i < secs.size(); ++i) {
					if (secs[i].wing != w) continue;
					if (++option == g_supWing[w]) Supplies::AddSection(i, g_supHouses, need);
				}
			}
			g_supCounts.assign(need.size(), 0);
			for (std::size_t i = 0; i < need.size(); ++i) {
				const auto have = (g_supSubtract && i < a_s.rows.size()) ? a_s.rows[i].have : 0;
				g_supCounts[i] = std::max(0, need[i] - have);
			}
		}

		void __stdcall RenderSupplies()
		{
			ThemeScope theme;
			if (g_supReset.exchange(false)) {
				RefreshSupplies(true);
			} else {
				RefreshSupplies();
			}
			Supplies::Snapshot s;
			{
				std::scoped_lock l(g_supLock);
				s = g_sup;
			}
			const auto secs = Supplies::Sections();
			if (g_supBase.size() != secs.size()) g_supBase.assign(secs.size(), 1);
			g_supCounts.resize(Supplies::MaterialCount(), 0);

			auto* vp = ImGuiMCP::GetMainViewport();
			ImGuiMCP::SetNextWindowPos(ImVec2{ vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f }, ImGuiCond_Appearing, ImVec2{ 0.5f, 0.5f });
			NextSize(Config().pickerSize, ImVec2{ 620.0f, 640.0f });
			ImGuiMCP::SetNextWindowBgAlpha(Config().windowOpacity);
			bool open = true;
			const int pushed = PushContrast();
			const auto title = s.name.empty() ? std::string("Hearthfire supplies") : "Send " + s.name + " for Hearthfire supplies";
			if (BeginSFFWindow("Hearthfire supplies##SFFSupplies", title.c_str(), "", &open, ImGuiWindowFlags_NoCollapse)) {
				WindowCommon(Config().pickerSize);
				if (s.follower != g_supRef.load() || s.name.empty()) {
					ImGuiMCP::TextDisabled("Loading...");
				} else if (!s.hearthfire) {
					ImGuiMCP::TextWrapped("HearthFires.esm isn't loaded.");
				} else if (s.away) {
					ImGuiMCP::TextWrapped("%s is away in %s (%s). Back in about %.0f hours.", s.name.c_str(), s.awayCity.c_str(),
						s.awayKind == 1 ? "buying supplies" : "selling loot", s.hoursLeft);
				} else {
					ImGuiMCP::TextWrapped("%s pays %.0f%% of each item's value, like buying from a merchant (their Speech is %d). "
					                      "You pay before they leave.", s.name.c_str(), s.factor * 100.0f, s.speech);

					if (ImGuiMCP::CollapsingHeader("Fill in what a homestead needs", ImGuiTreeNodeFlags_DefaultOpen)) {
						for (std::size_t i = 0; i < secs.size(); ++i) {
							if (secs[i].wing >= 0) continue;
							bool on = g_supBase[i] != 0;
							if (ImGuiMCP::Checkbox(secs[i].name, &on)) g_supBase[i] = on ? 1 : 0;
						}
						for (int w = 0; w < 3; ++w) {
							std::vector<const char*> opts{ "Not this wing" };
							for (auto& sec : secs) {
								if (sec.wing == w) opts.push_back(sec.name);
							}
							ImGuiMCP::SetNextItemWidth(220.0f);
							ImGuiMCP::Combo(Supplies::kWingNames[w], &g_supWing[w], opts.data(), static_cast<int>(opts.size()), -1);
							g_supWing[w] = std::clamp(g_supWing[w], 0, static_cast<int>(opts.size()) - 1);
						}
						ImGuiMCP::SetNextItemWidth(220.0f);
						ImGuiMCP::SliderInt("Homesteads", &g_supHouses, 1, 3, "%d", 0);
						ImGuiMCP::Checkbox("Leave out what you're carrying", &g_supSubtract);
						if (ImGuiMCP::Button("Fill in amounts")) FillSupplies(s);
						ImGuiMCP::SameLine();
						if (ImGuiMCP::Button("Clear")) std::ranges::fill(g_supCounts, 0);
						HelpMarker("Every structure and furnishing in the parts you tick, times the number of homesteads. "
						           "It doesn't know what you've already built, so untick parts that are done.");
					}

					std::int64_t total = 0;
					std::int32_t pieces = 0;
					ImGuiMCP::BeginChild("##supList", ImVec2{ 0.0f, -110.0f }, ImGuiChildFlags_Border, 0);
					if (ImGuiMCP::BeginTable("sup", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders, ImVec2{ 0, 0 }, 0.0f)) {
						ImGuiMCP::TableSetupColumn("Material", 0, 0.0f, 0);
						ImGuiMCP::TableSetupColumn("You have", 0, 0.0f, 0);
						ImGuiMCP::TableSetupColumn("Buy", 0, 0.0f, 0);
						ImGuiMCP::TableSetupColumn("Each", 0, 0.0f, 0);
						ImGuiMCP::TableSetupColumn("Total", 0, 0.0f, 0);
						ImGuiMCP::TableHeadersRow();
						for (std::size_t i = 0; i < s.rows.size() && i < g_supCounts.size(); ++i) {
							const auto& r = s.rows[i];
							ImGuiMCP::TableNextRow(0, 0.0f);
							ImGuiMCP::TableNextColumn();
							if (r.found) ImGuiMCP::Text("%s", r.name.c_str());
							else ImGuiMCP::TextDisabled("%s (not found)", r.name.c_str());
							ImGuiMCP::TableNextColumn(); ImGuiMCP::Text("%d", r.have);
							ImGuiMCP::TableNextColumn();
							ImGuiMCP::PushID(static_cast<int>(i));
							ImGuiMCP::BeginDisabled(!r.found);
							ImGuiMCP::SetNextItemWidth(110.0f);
							ImGuiMCP::InputInt("##n", &g_supCounts[i], 1, 10, 0);
							g_supCounts[i] = std::clamp(g_supCounts[i], 0, 9999);
							ImGuiMCP::EndDisabled();
							ImGuiMCP::PopID();
							const auto n = r.found ? g_supCounts[i] : 0;
							ImGuiMCP::TableNextColumn(); ImGuiMCP::Text("%d", r.unitPrice);
							ImGuiMCP::TableNextColumn(); ImGuiMCP::Text("%lld", static_cast<long long>(r.unitPrice) * n);
							total += static_cast<std::int64_t>(r.unitPrice) * n;
							pieces += n;
						}
						ImGuiMCP::EndTable();
					}
					ImGuiMCP::EndChild();
					const bool affordable = total <= s.gold;
					if (affordable) ImGuiMCP::Text("%d pieces, %lld gold (you have %d)", pieces, static_cast<long long>(total), s.gold);
					else ImGuiMCP::TextColored(kRed, "%d pieces, %lld gold (you have %d)", pieces, static_cast<long long>(total), s.gold);

					std::vector<std::string> labels;
					for (int c = 0; c < Selling::kCityCount; ++c) {
						labels.push_back(s.hours[c] > 0.0f ? fmt::format("{} (about {:.0f} h there and back)", Selling::kCities[c].name, s.hours[c])
						                                   : fmt::format("{} (not found)", Selling::kCities[c].name));
					}
					std::vector<const char*> ptrs;
					for (auto& l : labels) ptrs.push_back(l.c_str());
					ImGuiMCP::SetNextItemWidth(320.0f);
					ImGuiMCP::Combo("City", &g_supCity, ptrs.data(), static_cast<int>(ptrs.size()), -1);
					g_supCity = std::clamp(g_supCity, 0, Selling::kCityCount - 1);
					ImGuiMCP::BeginDisabled(pieces == 0 || !affordable || s.hours[g_supCity] <= 0.0f);
					if (ImGuiMCP::Button(fmt::format("Pay {} gold and send {} to {}", total, s.name, Selling::kCities[g_supCity].name).c_str())) {
						std::vector<std::int32_t> order(g_supCounts.begin(), g_supCounts.end());
						Task([ref = s.follower, city = g_supCity, order = std::move(order)]() mutable { Supplies::Send(ref, city, std::move(order)); });
						std::ranges::fill(g_supCounts, 0);
						open = false;
					}
					ImGuiMCP::EndDisabled();
					HelpMarker("They leave right away and come back after the trip with everything; the materials go into your inventory.");
				}
				SFFWindowFooter();
			}
			ImGuiMCP::End();
			if (pushed) ImGuiMCP::PopStyleColor(pushed);
			if (TakeEsc(true)) open = false;
			if (!open && g_supWin) g_supWin->IsOpen = false;
		}

		// EFF-style menu shown when you activate one of your followers.
		struct QuickAction
		{
			std::string           label;
			std::function<void()> run;
			bool                  separatorBefore{ false };
		};

		std::vector<QuickAction> QuickActions(const Follower& f)
		{
			const auto ref = f.refID;
			std::vector<QuickAction> acts{
				{ "Talk", [ref]() { Hooks::TalkTo(ref); } },
				{ f.waiting ? "Follow me" : "Wait here", [ref, w = !f.waiting]() { Task([ref, w]() { Roster::Get().SetWaiting(ref, w); }); } },
				{ "Inventory", [ref]() { Task([ref]() { Roster::Get().OpenInventory(ref); }); } },
				{ "Manage...", [ref]() { OpenFor(ref); } },
				{ "Uniform...", []() { OpenUniform(); } },
			};
			if (Config().sellTrips) {
				acts.push_back({ "Sale chest", []() { Task([]() { Storage::Open(Storage::Chest::kSale); }); } });
				acts.push_back({ "Send to sell...", [ref]() { OpenSell(ref); } });
			}
			if (Config().hfSupplyRuns) acts.push_back({ "Buy Hearthfire supplies...", [ref]() { OpenSupplies(ref); } });
			acts.push_back({ "Part ways", [ref]() { Task([ref]() { Roster::Get().Dismiss(ref, false); }); }, true });
			return acts;
		}

		// Keyboard navigation for the SkyUI-style menu (the menu framework swallows
		// game input, so poll like the hotkey binder does).
		struct QuickNav
		{
			int  selected{ 0 };
			int  settle{ 0 };
			bool prev[6]{};
			bool pressedHere[6]{};  // key went down while this menu was open
		} g_qnav;

		// True on the frame the key goes back up (so the game never sees the press).
		bool KeyRelease(int a_slot, int a_vk)
		{
			const bool down = (GetAsyncKeyState(a_vk) & 0x8000) != 0;
			if (down && !g_qnav.prev[a_slot]) g_qnav.pressedHere[a_slot] = true;
			// Ignore the release of the E press that opened the menu.
			const bool released = !down && g_qnav.prev[a_slot] && g_qnav.pressedHere[a_slot];
			if (!down) g_qnav.pressedHere[a_slot] = false;
			g_qnav.prev[a_slot] = down;
			return released;
		}

		bool KeyEdge(int a_slot, int a_vk)
		{
			const bool down = (GetAsyncKeyState(a_vk) & 0x8000) != 0;
			const bool edge = down && !g_qnav.prev[a_slot];
			g_qnav.prev[a_slot] = down;
			return edge;
		}

		void RenderQuickSkyUI(const Follower& f, std::vector<QuickAction>& acts, bool& a_open, bool& a_closeMenu)
		{
			auto* vp = ImGuiMCP::GetMainViewport();
			ImGuiMCP::SetNextWindowPos(ImVec2{ vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f }, ImGuiCond_Appearing, ImVec2{ 0.5f, 0.5f });
			NextSize(Config().quickSkySize, ImVec2{ 340.0f, 400.0f });
			ImGuiMCP::SetNextWindowBgAlpha(std::min(Config().windowOpacity, 0.88f));
			ImGuiMCP::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
			ImGuiMCP::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
			ImGuiMCP::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{ 24.0f, 18.0f });
			ImGuiMCP::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{ 8.0f, 4.0f });
			ImGuiMCP::PushStyleColor(ImGuiCol_WindowBg, ImVec4{ 0.0f, 0.0f, 0.0f, 1.0f });
			ImGuiMCP::PushStyleColor(ImGuiCol_Border, ImVec4{ 1.0f, 1.0f, 1.0f, 0.35f });
			ImGuiMCP::PushStyleColor(ImGuiCol_Separator, ImVec4{ 1.0f, 1.0f, 1.0f, 0.35f });
			ImGuiMCP::PushStyleColor(ImGuiCol_Text, ImVec4{ 0.92f, 0.92f, 0.90f, 1.0f });
			ImGuiMCP::PushStyleColor(ImGuiCol_Header, ImVec4{ 1.0f, 1.0f, 1.0f, 0.14f });
			ImGuiMCP::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4{ 1.0f, 1.0f, 1.0f, 0.10f });
			ImGuiMCP::PushStyleColor(ImGuiCol_HeaderActive, ImVec4{ 1.0f, 1.0f, 1.0f, 0.20f });

			if (ImGuiMCP::Begin("##SFFQuickSkyUI", &a_open, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse)) {
				WindowCommon(Config().quickSkySize);
				std::string title = f.name;
				std::ranges::transform(title, title.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
				ImGuiMCP::SetWindowFontScale(1.35f);
				ImGuiMCP::Text("%s", title.c_str());
				ImGuiMCP::SetWindowFontScale(1.0f);
				ImVec4 col{};
				const char* status = StatusText(f, col);
				ImGuiMCP::TextColored(ImVec4{ 0.65f, 0.65f, 0.62f, 1.0f }, "LEVEL %u    %s", f.level, status);
				ImGuiMCP::Separator();
				ImGuiMCP::Dummy(ImVec2{ 0.0f, 4.0f });

				// keyboard: Up/Down or W/S move, Enter/E select, Tab/Esc close
				const int n = static_cast<int>(acts.size());
				if (g_qnav.settle > 0) {
					--g_qnav.settle;
					KeyEdge(0, VK_UP); KeyEdge(1, VK_DOWN); KeyEdge(2, VK_RETURN); KeyEdge(3, 'E'); KeyEdge(4, VK_TAB); KeyEdge(5, VK_ESCAPE);
				} else {
					const bool up = KeyEdge(0, VK_UP), down = KeyEdge(1, VK_DOWN);
					const bool enter = KeyRelease(2, VK_RETURN) | KeyRelease(3, 'E');
					KeyEdge(5, VK_ESCAPE);
					KeyEdge(4, VK_TAB);
					const bool back = TakeEsc(true);
					if (up) g_qnav.selected = (g_qnav.selected + n - 1) % n;
					if (down) g_qnav.selected = (g_qnav.selected + 1) % n;
					if (back) a_closeMenu = true;
					if (enter && n > 0) {
						a_closeMenu = true;
						acts[static_cast<std::size_t>(g_qnav.selected)].run();
					}
				}

				for (int i = 0; i < n; ++i) {
					auto& a = acts[static_cast<std::size_t>(i)];
					if (a.separatorBefore) {
						ImGuiMCP::Dummy(ImVec2{ 0.0f, 2.0f });
						ImGuiMCP::Separator();
						ImGuiMCP::Dummy(ImVec2{ 0.0f, 2.0f });
					}
					ImGuiMCP::PushID(i);
					if (ImGuiMCP::Selectable(a.label.c_str(), g_qnav.selected == i, 0, ImVec2{ 0.0f, 26.0f })) {
						a_closeMenu = true;
						a.run();
					}
					if (ImGuiMCP::IsItemHovered(0)) g_qnav.selected = i;
					ImGuiMCP::PopID();
				}
				ImGuiMCP::Dummy(ImVec2{ 0.0f, 6.0f });
				ImGuiMCP::Separator();
				ImGuiMCP::TextColored(ImVec4{ 0.55f, 0.55f, 0.52f, 1.0f }, "E  Select      Tab  Back");
			}
			ImGuiMCP::End();
			ImGuiMCP::PopStyleColor(7);
			ImGuiMCP::PopStyleVar(4);
		}

		void RenderQuickDefault(const Follower& f, std::vector<QuickAction>& acts, bool& a_open, bool& a_closeMenu)
		{
			ThemeScope theme;
			auto* vp = ImGuiMCP::GetMainViewport();
			ImGuiMCP::SetNextWindowPos(ImVec2{ vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.55f }, ImGuiCond_Appearing, ImVec2{ 0.5f, 0.5f });
			NextSize(Config().quickSize, ImVec2{ 300.0f, 330.0f });
			ImGuiMCP::SetNextWindowBgAlpha(Config().windowOpacity);
			const int pushed = PushContrast();
			if (ImGuiMCP::Begin(fmt::format("{}###SFFQuick", f.name).c_str(), &a_open, ImGuiWindowFlags_NoCollapse)) {
				WindowCommon(Config().quickSize);
				ImVec4 col{};
				const char* status = StatusText(f, col);
				ImGuiMCP::TextDisabled("Level %u", f.level);
				ImGuiMCP::SameLine();
				ImGuiMCP::TextColored(col, "%s", status);
				ImGuiMCP::Separator();
				const ImVec2 wide{ -1.0f, 0.0f };  // fill the window width
				for (auto& a : acts) {
					if (a.separatorBefore) ImGuiMCP::Separator();
					if (ImGuiMCP::Button(a.label.c_str(), wide)) {
						a_closeMenu = true;
						a.run();
					}
				}
				if (ImGuiMCP::Button("Close", wide)) a_closeMenu = true;
				if (TakeEsc(true)) a_closeMenu = true;
			}
			ImGuiMCP::End();
			if (pushed) ImGuiMCP::PopStyleColor(pushed);
		}

		void __stdcall RenderQuick()
		{
			const auto ref = g_quickRef.load();
			Follower f;
			bool found = false;
			{
				auto& r = Roster::Get();
				std::scoped_lock l(r.Mutex());
				if (auto* p = r.Find(ref)) {
					f = *p;
					found = true;
				}
			}
			if (!found) {
				if (g_quick) g_quick->IsOpen = false;
				return;
			}
			auto acts = QuickActions(f);
			bool open = true, closeMenu = false;
			if (Config().activationMenuStyle == 1 || Config().skyuiTheme) {
				RenderQuickSkyUI(f, acts, open, closeMenu);
			} else {
				RenderQuickDefault(f, acts, open, closeMenu);
			}
			if ((!open || closeMenu) && g_quick) g_quick->IsOpen = false;
		}

		void __stdcall RenderPicker()
		{
			ThemeScope theme;
			if (g_pickReset.exchange(false)) g_pickSel.clear();
			std::vector<Follower> list;
			{
				auto& r = Roster::Get();
				std::scoped_lock l(r.Mutex());
				list = r.List();
			}
			auto* vp = ImGuiMCP::GetMainViewport();
			ImGuiMCP::SetNextWindowPos(ImVec2{ vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f }, ImGuiCond_Appearing, ImVec2{ 0.5f, 0.5f });
			NextSize(Config().pickerSize, ImVec2{ 460.0f, 360.0f });
			ImGuiMCP::SetNextWindowBgAlpha(Config().windowOpacity);
			bool open = true;
			const int pushed = PushContrast();
			if (BeginSFFWindow("Call Followers##SFFPicker", "Call Followers", "", &open, ImGuiWindowFlags_NoCollapse)) {
				WindowCommon(Config().pickerSize);
				if (list.empty()) {
					ImGuiMCP::TextDisabled("You have no followers.");
				}
				for (auto& f : list) {
					ImGuiMCP::PushID(static_cast<int>(f.refID));
					bool sel = g_pickSel.contains(f.refID);
					if (ImGuiMCP::Checkbox("##sel", &sel)) {
						if (sel) g_pickSel.insert(f.refID); else g_pickSel.erase(f.refID);
					}
					ImGuiMCP::SameLine();
					ImGuiMCP::Text("%s", f.name.c_str());
					ImGuiMCP::SameLine(200.0f, -1.0f);
					ImVec4 col{};
					const char* status = StatusText(f, col);
					ImGuiMCP::TextColored(col, "%s", status);
					ImGuiMCP::SameLine(320.0f, -1.0f);
					if (ImGuiMCP::Button("Call")) {
						Task([id = f.refID]() { Roster::Get().Summon(id); });
						if (g_picker) g_picker->IsOpen = false;
					}
					ImGuiMCP::PopID();
				}
				ImGuiMCP::Separator();
				ImGuiMCP::BeginDisabled(g_pickSel.empty());
				if (ImGuiMCP::Button(fmt::format("Call selected ({})", g_pickSel.size()).c_str())) {
					std::vector<RE::FormID> ids(g_pickSel.begin(), g_pickSel.end());
					Task([ids]() { for (auto id : ids) Roster::Get().Summon(id); });
					if (g_picker) g_picker->IsOpen = false;
				}
				ImGuiMCP::EndDisabled();
				ImGuiMCP::SameLine();
				if (ImGuiMCP::Button("Call everyone")) {
					Task([]() { Roster::Get().SummonAll(); });
					if (g_picker) g_picker->IsOpen = false;
				}
				if (Config().stopCombatButton) {
					ImGuiMCP::SameLine();
					if (ImGuiMCP::Button("Stop combat")) {
						Task([]() { Roster::Get().StopAllCombat(); });
						if (g_picker) g_picker->IsOpen = false;
					}
				}
				ImGuiMCP::SameLine();
				if (ImGuiMCP::Button("Cancel") || TakeEsc(true)) {
					if (g_picker) g_picker->IsOpen = false;
				}
				SFFWindowFooter();
			}
			ImGuiMCP::End();
			if (pushed) ImGuiMCP::PopStyleColor(pushed);
			if (!open && g_picker) g_picker->IsOpen = false;
		}

		// HUD layout editor: one box per follower widget, laid over the real bars.
		void __stdcall RenderHudEdit()
		{
			std::vector<HudEditEntry> list;
			{
				std::scoped_lock l(g_hudListLock);
				list = g_hudList;
			}
			const auto display = ImGuiMCP::GetIO()->DisplaySize;
			const bool reset = g_hudEditReset.exchange(false);
			ThemeScope theme;

			bool open = true;
			// The boxes are drawn and dragged by SFF itself on one transparent full-screen
			// layer. A drag is measured from where the mouse went down (not frame by frame),
			// and snapping/collision use the editor's own rectangles rather than the HUD's
			// (which trails behind, more so with frame generation), so they stay exact.
			using R = HudBars::Rect;
			struct Box
			{
				R   r{};
				int lines{ 0 };
			};
			static std::unordered_map<RE::FormID, Box> s_box;
			static std::unordered_map<RE::FormID, std::array<float, 3>> s_posted;
			static std::chrono::steady_clock::time_point s_settleUntil{};
			static RE::FormID s_drag{ 0 };
			static bool       s_resize{ false };
			static ImVec2     s_mouseStart{};
			static R          s_startRect{};
			const auto now = std::chrono::steady_clock::now();
			if (reset) {
				s_box.clear();
				s_posted.clear();
				s_drag = 0;
				s_settleUntil = now + 800ms;  // follow the HUD while it re-lays out; don't write anything back
			}
			const bool settling = now < s_settleUntil;
			if (display.x <= 0.0f || display.y <= 0.0f) {
				if (!open && g_hudEdit) g_hudEdit->IsOpen = false;
				return;
			}

			// Sync boxes with the widgets on the HUD.
			std::vector<RE::FormID> order;
			for (auto& e : list) {
				HudBars::Rect rc;
				const bool have = HudBars::LastRect(e.id, rc);
				auto it = s_box.find(e.id);
				if (it == s_box.end() || settling) {
					if (!have) continue;
					s_box[e.id] = Box{ rc, e.lines };
				} else {
					it->second.lines = e.lines;
					if (s_drag != e.id) it->second.r.h = HudBars::HeightFor(it->second.r.w, e.lines);
				}
				order.push_back(e.id);
			}
			std::erase_if(s_box, [&](auto& kv) { return std::find(order.begin(), order.end(), kv.first) == order.end(); });
			if (s_drag && !s_box.contains(s_drag)) s_drag = 0;

			constexpr float kSnapPx = 16.0f;
			constexpr float kHandlePx = 16.0f;
			const float tx = kSnapPx / display.x, ty = kSnapPx / display.y;
			constexpr float kEps = 0.0005f;
			auto overlaps = [&](const R& a_a, const R& a_b) {
				return a_a.x < a_b.x + a_b.w - kEps && a_a.x + a_a.w > a_b.x + kEps && a_a.y < a_b.y + a_b.h - kEps && a_a.y + a_a.h > a_b.y + kEps;
			};
			auto onScreen = [&](const R& a_r) { return a_r.x >= -kEps && a_r.y >= -kEps && a_r.x + a_r.w <= 1.0f + kEps && a_r.y + a_r.h <= 1.0f + kEps; };
			auto collides = [&](RE::FormID a_id, const R& a_r) {
				for (auto& [oid, ob] : s_box) {
					if (oid != a_id && overlaps(a_r, ob.r)) return true;
				}
				return false;
			};
			// Nearest snap target within tolerance for an edge pair (start, end); returns the shift.
			auto bestShift = [](float a_lo, float a_hi, const std::vector<float>& a_targets, float a_tol) {
				float best = 0.0f, bestD = a_tol;
				for (float t : a_targets) {
					for (float e : { a_lo, a_hi }) {
						const float d = std::abs(t - e);
						if (d < bestD) { bestD = d; best = t - e; }
					}
				}
				return best;
			};

			// Full-screen layer that owns the mouse for the boxes (kept behind the help window).
			ImGuiMCP::SetNextWindowPos(ImVec2{ 0.0f, 0.0f }, ImGuiCond_Always, ImVec2{ 0.0f, 0.0f });
			ImGuiMCP::SetNextWindowSize(display, ImGuiCond_Always);
			if (ImGuiMCP::Begin("##sffhudcanvas", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
					ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoFocusOnAppearing)) {
				const auto mouse = ImGuiMCP::GetMousePos();
				const float mx = mouse.x / display.x, my = mouse.y / display.y;
				const bool hovered = ImGuiMCP::IsWindowHovered(0);

				// Which box is under the mouse (last drawn = on top).
				RE::FormID hot = 0;
				bool hotHandle = false;
				for (auto it = order.rbegin(); it != order.rend(); ++it) {
					auto& r = s_box[*it].r;
					if (mx >= r.x && mx <= r.x + r.w && my >= r.y && my <= r.y + r.h) {
						hot = *it;
						hotHandle = mouse.x >= (r.x + r.w) * display.x - kHandlePx && mouse.y >= (r.y + r.h) * display.y - kHandlePx;
						break;
					}
				}
				if (hovered && !s_drag && hot && ImGuiMCP::IsMouseClicked(0, false)) {
					s_drag = hot;
					s_resize = hotHandle;
					s_mouseStart = mouse;
					s_startRect = s_box[hot].r;
				}
				if (s_drag && !ImGuiMCP::IsMouseDown(0)) s_drag = 0;

				if (s_drag && !settling) {
					auto& box = s_box[s_drag];
					const float dx = (mouse.x - s_mouseStart.x) / display.x, dy = (mouse.y - s_mouseStart.y) / display.y;
					std::vector<float> xs{ 0.0f, 1.0f }, ys{ 0.0f, 1.0f };
					for (auto& [oid, ob] : s_box) {
						if (oid == s_drag) continue;
						xs.push_back(ob.r.x);
						xs.push_back(ob.r.x + ob.r.w);
						ys.push_back(ob.r.y);
						ys.push_back(ob.r.y + ob.r.h);
					}
					R want = s_startRect;
					if (s_resize) {
						want.w = s_startRect.w + dx;
						float right = want.x + want.w;
						right += bestShift(right, right, xs, tx);  // right edge to screen edge / other edges
						want.w = std::clamp(right - want.x, 0.05f, std::min(0.6f, 1.0f - want.x));
						want.h = HudBars::HeightFor(want.w, box.lines);
						if (want.y + want.h > 1.0f || collides(s_drag, want)) {
							// Grow only as far as it fits: largest width that stays clear.
							float lo = 0.05f, hi = want.w;
							R t = want;
							t.w = lo;
							t.h = HudBars::HeightFor(lo, box.lines);
							if (collides(s_drag, t) || t.y + t.h > 1.0f) {
								want = box.r;
							} else {
								for (int i = 0; i < 20; ++i) {
									const float mid = (lo + hi) * 0.5f;
									t.w = mid;
									t.h = HudBars::HeightFor(mid, box.lines);
									if (collides(s_drag, t) || t.y + t.h > 1.0f) hi = mid; else lo = mid;
								}
								want.w = lo;
								want.h = HudBars::HeightFor(lo, box.lines);
							}
						}
					} else {
						want.x = s_startRect.x + dx;
						want.y = s_startRect.y + dy;
						want.x += bestShift(want.x, want.x + want.w, xs, tx);
						want.y += bestShift(want.y, want.y + want.h, ys, ty);
						want.x = std::clamp(want.x, 0.0f, std::max(0.0f, 1.0f - want.w));
						want.y = std::clamp(want.y, 0.0f, std::max(0.0f, 1.0f - want.h));
						if (collides(s_drag, want)) {
							// Slide it out of whatever it hits: try each "touching" position next
							// to the boxes it overlaps, nearest first; else stay where it was.
							std::vector<R> cands;
							for (auto& [oid, ob] : s_box) {
								if (oid == s_drag || !overlaps(want, ob.r)) continue;
								const auto& o = ob.r;
								R c = want;
								c.x = o.x - want.w; cands.push_back(c);
								c = want; c.x = o.x + o.w; cands.push_back(c);
								c = want; c.y = o.y - want.h; cands.push_back(c);
								c = want; c.y = o.y + o.h; cands.push_back(c);
							}
							std::sort(cands.begin(), cands.end(), [&](const R& a_a, const R& a_b) {
								return std::hypot(a_a.x - want.x, a_a.y - want.y) < std::hypot(a_b.x - want.x, a_b.y - want.y);
							});
							R chosen = box.r;
							for (auto& c : cands) {
								if (onScreen(c) && !collides(s_drag, c)) { chosen = c; break; }
							}
							want = chosen;
						}
					}
					box.r = want;
				}

				// Draw the boxes.
				auto* dl = ImGuiMCP::GetWindowDrawList();
				for (auto& id : order) {
					auto& r = s_box[id].r;
					const ImVec2 p0{ r.x * display.x, r.y * display.y }, p1{ (r.x + r.w) * display.x, (r.y + r.h) * display.y };
					const bool active = s_drag == id, isHot = hot == id;
					ImGuiMCP::ImDrawListManager::AddRectFilled(dl, p0, p1, IM_COL32(0, 0, 0, active ? 110 : 70), 2.0f, 0);
					ImGuiMCP::ImDrawListManager::AddRect(dl, p0, p1, active ? IM_COL32(255, 210, 120, 255) : (isHot ? IM_COL32(255, 255, 255, 220) : IM_COL32(200, 200, 200, 150)), 2.0f, 0, active ? 2.0f : 1.0f);
					ImGuiMCP::ImDrawListManager::AddRectFilled(dl, ImVec2{ p1.x - kHandlePx * 0.6f, p1.y - kHandlePx * 0.6f }, p1, IM_COL32(255, 255, 255, isHot || active ? 200 : 110), 0.0f, 0);
					std::string name;
					for (auto& e : list) {
						if (e.id == id) name = e.name;
					}
					ImGuiMCP::ImDrawListManager::AddText(dl, ImVec2{ p0.x + 4.0f, p0.y + 2.0f }, IM_COL32(255, 255, 255, 230), name.c_str());
				}
				if (s_drag) ImGuiMCP::SetMouseCursor(s_resize ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeAll);
				else if (hovered && hot) ImGuiMCP::SetMouseCursor(hotHandle ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeAll);
			}
			ImGuiMCP::End();

			// Help / controls (after the layer, so it stays on top of it)
			auto* vp = ImGuiMCP::GetMainViewport();
			ImGuiMCP::SetNextWindowPos(ImVec2{ vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + 40.0f }, ImGuiCond_Appearing, ImVec2{ 0.5f, 0.0f });
			ImGuiMCP::SetNextWindowBgAlpha(0.9f);
			if (ImGuiMCP::Begin("HUD layout###sffhudedit", &open, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse)) {
				if (list.empty()) {
					ImGuiMCP::TextWrapped("No follower widgets are on the HUD right now. Turn the HUD bars on and stand near your followers.");
				} else {
					ImGuiMCP::Text("Drag a box to move a follower's bars, drag its lower right corner to resize.");
				}
				if (ImGuiMCP::Button("Done") || TakeEsc(true)) open = false;
				ImGuiMCP::SameLine();
				if (ImGuiMCP::Button("Reset all")) {
					Task([]() {
						auto& r = Roster::Get();
						std::scoped_lock l(r.Mutex());
						for (auto& f : r.List()) f.hudX = f.hudY = f.hudW = -1.0f;
					});
					g_hudEditReset = true;
				}
			}
			ImGuiMCP::End();


			// Send changes to the HUD.
			if (!settling) {
				for (auto& id : order) {
					HudBars::Rect rc;
					if (!HudBars::LastRect(id, rc)) continue;
					const auto& r = s_box[id].r;
					auto& last = s_posted[id];
					const bool changed = std::abs(r.x - rc.x) > 0.001f || std::abs(r.y - rc.y) > 0.001f || std::abs(r.w - rc.w) > 0.001f;
					const bool notSent = std::abs(r.x - last[0]) > 0.0005f || std::abs(r.y - last[1]) > 0.0005f || std::abs(r.w - last[2]) > 0.0005f;
					if (changed && notSent) {
						last = { r.x, r.y, r.w };
						Task([id, nx = r.x, ny = r.y, nw = r.w]() {
							auto& ro = Roster::Get();
							std::scoped_lock l(ro.Mutex());
							if (auto* f = ro.Find(id)) {
								f->hudX = nx;
								f->hudY = ny;
								f->hudW = nw;
							}
						});
					}
				}
			}
			if (!open && g_hudEdit) g_hudEdit->IsOpen = false;
		}

		void __stdcall RenderSection()
		{
			ThemeScope theme;
			DrawContent();
		}

		void __stdcall RenderWindow()
		{
			ThemeScope theme;
			auto* vp = ImGuiMCP::GetMainViewport();
			ImGuiMCP::SetNextWindowPos(ImVec2{ vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f }, ImGuiCond_FirstUseEver, ImVec2{ 0.5f, 0.5f });
			NextSize(Config().mainSize, ImVec2{ vp->Size.x * 0.55f, vp->Size.y * 0.65f });
			ImGuiMCP::SetNextWindowBgAlpha(Config().windowOpacity);
			bool open = true;
			if (BeginSFFWindow("Slop Follower Framework##SFF", "Slop Follower Framework", "", &open, ImGuiWindowFlags_NoCollapse)) {
				WindowCommon(Config().mainSize);
				DrawContent();
				SFFWindowFooter();
			}
			ImGuiMCP::End();
			const bool childOpen = (g_picker && g_picker->IsOpen) || (g_uniformWin && g_uniformWin->IsOpen) || (g_quick && g_quick->IsOpen) ||
			                       (g_sellWin && g_sellWin->IsOpen) || (g_supWin && g_supWin->IsOpen);
			if (TakeEsc(!childOpen && g_bind.target == nullptr)) open = false;
			if (!open && g_window) {
				g_window->IsOpen = false;
				g_bind = {};
			}
		}
	}

	void Register()
	{
		if (!SKSEMenuFramework::IsInstalled()) {
			logger::warn("SKSE Menu Framework not installed; UI disabled");
			return;
		}
		SKSEMenuFramework::SetSection("Slop Follower Framework");
		SKSEMenuFramework::AddSectionItem("Followers & Settings", RenderSection);
		g_window = SKSEMenuFramework::AddWindow(RenderWindow);
		g_picker = SKSEMenuFramework::AddWindow(RenderPicker);
		g_uniformWin = SKSEMenuFramework::AddWindow(RenderUniform);
		g_sellWin = SKSEMenuFramework::AddWindow(RenderSell);
		g_supWin = SKSEMenuFramework::AddWindow(RenderSupplies);
		g_quick = SKSEMenuFramework::AddWindow(RenderQuick);
		g_hudEdit = SKSEMenuFramework::AddWindow(RenderHudEdit);  // a menu window, so the cursor works
		logger::info("UI registered");
	}

	void ToggleHud()
	{
		g_hudHidden = !g_hudHidden;
		if (Config().NoteOn(Note::kHud)) RE::DebugNotification(g_hudHidden ? "Follower HUD hidden." : "Follower HUD shown.");
	}

	void UpdateHud()
	{
		static bool s_hadRows = false;
		struct Seen
		{
			float h{ -1 }, m{ -1 }, s{ -1 };
			std::chrono::steady_clock::time_point changed{};
		};
		static std::unordered_map<RE::FormID, Seen> s_seen;
		const auto now = std::chrono::steady_clock::now();
		const auto& cfg = Config();
		const bool editing = g_hudEdit && g_hudEdit->IsOpen;

		std::vector<HudBars::Row> rows;
		if (cfg.hudWidget) {
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto& r = Roster::Get();
			std::scoped_lock l(r.Mutex());
			for (auto& f : r.List()) {
				auto* a = f.Actor();
				if (!a || !a->Is3DLoaded() || a->IsDead() || !player) continue;
				const bool sameSpace = a->GetWorldspace() == player->GetWorldspace() &&
				                       (player->GetWorldspace() || a->GetParentCell() == player->GetParentCell());
				if (!sameSpace) continue;
				auto* av = a->AsActorValueOwner();
				auto frac = [av](RE::ActorValue v) {
					const float m = av->GetPermanentActorValue(v);
					return m > 0.0f ? av->GetActorValue(v) / m : 0.0f;
				};
				HudBars::Row row{ f.refID, f.name, frac(RE::ActorValue::kHealth), frac(RE::ActorValue::kMagicka), frac(RE::ActorValue::kStamina), f.hudX, f.hudY, f.hudW };

				// Auto-hide: show again whenever health, magicka or stamina moves.
				auto& seen = s_seen[f.refID];
				if (std::abs(seen.h - row.health) > 0.005f || std::abs(seen.m - row.magicka) > 0.005f || std::abs(seen.s - row.stamina) > 0.005f) {
					seen = { row.health, row.magicka, row.stamina, now };
				}
				const bool timedOut = cfg.hudAutoHide && now - seen.changed > std::chrono::milliseconds(static_cast<int>(cfg.hudHideDelay * 1000.0f));
				row.visible = editing || (!g_hudHidden && !timedOut);

				// Extra lines
				std::vector<std::string> lines;
				if (cfg.hudShowSalary && cfg.salary) {
					const bool applies = cfg.salaryScope == SalaryScope::kAll ||
					                     (cfg.salaryScope == SalaryScope::kHirelingsOnly && f.wasHireling) ||
					                     (cfg.salaryScope == SalaryScope::kNonHirelings && !f.wasHireling);
					if (applies) {
						const float due = std::max(0.0f, f.lastPaidDay + cfg.salaryPeriodDays - GameDaysPassed());
						lines.push_back(fmt::format("Wage {} gold, due in {:.1f} days", f.EffectiveWage(), due));
					} else {
						lines.push_back("No wage");
					}
				}
				if (cfg.hudShowResists) {
					auto pct = [av](RE::ActorValue v) { return static_cast<int>(std::lround(av->GetActorValue(v))); };
					lines.push_back(fmt::format("Fire {}%  Frost {}%  Shock {}%", pct(RE::ActorValue::kResistFire), pct(RE::ActorValue::kResistFrost), pct(RE::ActorValue::kResistShock)));
					lines.push_back(fmt::format("Magic {}%  Poison {}%", pct(RE::ActorValue::kResistMagic), pct(RE::ActorValue::kPoisonResist)));
				}
				if (cfg.hudShowHome) {
					// Just the place: "Their own home (Whiterun)" shows as "Home: Whiterun".
					std::string place = f.homeName.empty() ? std::string("Their own home") : f.homeName;
					constexpr std::string_view kOwn = "Their own home (";
					if (place.starts_with(kOwn) && place.ends_with(')')) place = place.substr(kOwn.size(), place.size() - kOwn.size() - 1);
					lines.push_back("Home: " + place);
				}
				for (auto& ln : lines) row.extra += (row.extra.empty() ? "" : "\n") + ln;
				row.extraLines = static_cast<int>(lines.size());
				rows.push_back(std::move(row));
			}
		}
		{
			std::vector<HudEditEntry> list;
			for (auto& r : rows) list.push_back({ r.id, r.name, r.extraLines });
			std::scoped_lock l(g_hudListLock);
			g_hudList = std::move(list);
		}
		if (rows.empty() && !s_hadRows) return;  // nothing shown, nothing to remove
		s_hadRows = !rows.empty();
		HudBars::Update(std::move(rows));
	}

	bool IsOpen() { return g_window && g_window->IsOpen; }

	bool IsBinding() { return g_bind.target != nullptr; }

	void Toggle()
	{
		if (g_window) {
			g_window->IsOpen = !g_window->IsOpen;
			if (!g_window->IsOpen) g_bind = {};
		}
	}

	void OpenPicker()
	{
		if (!g_picker) {  // no menu framework: fall back to calling everyone
			SKSE::GetTaskInterface()->AddTask([]() { Roster::Get().SummonAll(); });
			return;
		}
		g_pickReset = true;
		g_picker->IsOpen = true;
	}

	bool HasQuickMenu() { return g_quick != nullptr; }

	void OpenQuickMenu(RE::FormID a_ref)
	{
		if (!g_quick) return;
		g_quickRef = a_ref;
		g_qnav = {};
		g_qnav.settle = 3;  // ignore the E press that opened the menu
		g_quick->IsOpen = true;
	}

	void OpenSell(RE::FormID a_ref)
	{
		if (!g_sellWin) return;
		g_sellRef = a_ref;
		g_sellReset = true;
		g_sellWin->IsOpen = true;
	}

	void OpenSupplies(RE::FormID a_ref)
	{
		if (!g_supWin) return;
		g_supRef = a_ref;
		g_supReset = true;
		g_supWin->IsOpen = true;
	}

	void OpenUniform()
	{
		if (!g_uniformWin) return;
		g_uniReset = true;
		g_uniformWin->IsOpen = true;
	}

	void OpenFor(RE::FormID a_ref)
	{
		g_selected = a_ref;
		g_showFollowersTab = true;  // open on this follower's page, not whatever tab was last used
		if (g_window) g_window->IsOpen = true;
	}
}
