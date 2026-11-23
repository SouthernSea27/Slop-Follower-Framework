#include "Uniform.h"
#include "Config.h"
#include "Forms.h"
#include "Roster.h"

namespace SFF::Uniform
{
	namespace
	{
		std::mutex            g_lock;
		std::vector<Template> g_pieces;

		const char* Kind(const RE::TESBoundObject* a_obj)
		{
			if (a_obj->IsArmor()) return "Armor";
			if (a_obj->IsWeapon()) return "Weapon";
			if (a_obj->IsAmmo()) return "Ammo";
			return nullptr;
		}

		bool Eligible(RE::TESBoundObject* a_obj)
		{
			if (!a_obj || !Kind(a_obj) || !a_obj->GetPlayable()) return false;
			const char* n = a_obj->GetName();
			return n && *n;
		}

		std::int32_t CopyCount(const RE::TESBoundObject* a_obj) { return a_obj->IsAmmo() ? kAmmoBundle : 1; }

		RE::EnchantmentItem* Ench(const Template& t)
		{
			return t.enchantment ? RE::TESForm::LookupByID<RE::EnchantmentItem>(t.enchantment) : nullptr;
		}

		std::int32_t CopyValue(const RE::TESBoundObject* a_obj, const Template& t)
		{
			float v = static_cast<float>(std::max(0, a_obj->GetGoldValue()));
			if (auto* e = Ench(t)) v += e->CalculateTotalGoldValue(nullptr);
			if (t.health > 1.0f) v *= t.health;  // rough temper premium
			return static_cast<std::int32_t>(std::lround(v)) * CopyCount(a_obj);
		}

		// Read what makes one inventory instance special.
		Template FromExtra(RE::TESBoundObject* a_obj, RE::ExtraDataList* a_xl)
		{
			Template t;
			t.base = a_obj->GetFormID();
			if (!a_xl) return t;
			if (auto* xe = a_xl->GetByType<RE::ExtraEnchantment>(); xe && xe->enchantment) {
				t.enchantment = xe->enchantment->GetFormID();
				t.charge = xe->charge;
			}
			if (auto* xh = a_xl->GetByType<RE::ExtraHealth>()) t.health = xh->health;
			if (auto* xt = a_xl->GetByType<RE::ExtraTextDisplayData>(); xt && !xt->displayName.empty()) {
				t.name = xt->displayName.c_str();
			}
			return t;
		}

		std::string Describe(const Template& t)
		{
			std::string d;
			if (t.enchantment) d = "enchanted";
			if (t.health > 1.0001f) d += (d.empty() ? "" : ", ") + std::string("tempered");
			return d;
		}

		// How many instances of this template the reference holds.
		std::int32_t CountMatching(RE::TESObjectREFR* a_ref, RE::TESBoundObject* a_obj, const Template& t)
		{
			auto inv = a_ref->GetInventory([a_obj](RE::TESBoundObject& o) { return &o == a_obj; });
			auto it = inv.find(a_obj);
			if (it == inv.end() || it->second.first <= 0) return 0;
			const auto total = it->second.first;
			std::int32_t custom = 0, matching = 0;
			if (auto& entry = it->second.second; entry && entry->extraLists) {
				for (auto* xl : *entry->extraLists) {
					if (!xl) continue;
					const auto ft = FromExtra(a_obj, xl);
					if (ft.Plain()) continue;
					const auto n = std::max<std::int32_t>(1, xl->GetCount());
					custom += n;
					if (ft.Same(t)) matching += n;
				}
			}
			return t.Plain() ? std::max(0, total - custom) : matching;
		}

		RE::ExtraDataList* FindInstance(RE::TESObjectREFR* a_ref, RE::TESBoundObject* a_obj, const Template& t)
		{
			if (t.Plain()) return nullptr;
			auto inv = a_ref->GetInventory([a_obj](RE::TESBoundObject& o) { return &o == a_obj; });
			auto it = inv.find(a_obj);
			if (it == inv.end() || !it->second.second || !it->second.second->extraLists) return nullptr;
			for (auto* xl : *it->second.second->extraLists) {
				if (xl && FromExtra(a_obj, xl).Same(t)) return xl;
			}
			return nullptr;
		}

		// CommonLib declares ExtraDataList() but doesn't define it; build one the way SKSE
		// does: zeroed game-heap block plus a zeroed presence bitfield. 0x20 covers the
		// larger AE 1.6.629+ layout.
		RE::ExtraDataList* NewExtraDataList()
		{
			constexpr std::size_t kSize = 0x20;
			auto* mem = RE::malloc(kSize);
			auto* pres = RE::malloc(sizeof(RE::BaseExtraList::PresenceBitfield));
			if (!mem || !pres) return nullptr;
			std::memset(mem, 0, kSize);
			std::memset(pres, 0, sizeof(RE::BaseExtraList::PresenceBitfield));
			reinterpret_cast<RE::BaseExtraList*>(mem)->GetPresence() = static_cast<RE::BaseExtraList::PresenceBitfield*>(pres);
			return static_cast<RE::ExtraDataList*>(mem);
		}

		void GiveCopy(RE::Actor* a_actor, RE::TESBoundObject* a_obj, const Template& t)
		{
			const auto n = CopyCount(a_obj);
			if (t.Plain()) {
				a_actor->AddObjectToContainer(a_obj, nullptr, n, nullptr);
				return;
			}
			auto* xl = NewExtraDataList();
			if (!xl) {
				a_actor->AddObjectToContainer(a_obj, nullptr, n, nullptr);
				return;
			}
			if (auto* e = Ench(t)) xl->Add(new RE::ExtraEnchantment(e, t.charge, false));
			if (t.health > 1.0001f) xl->Add(new RE::ExtraHealth(t.health));
			if (!t.name.empty()) xl->Add(new RE::ExtraTextDisplayData(t.name.c_str()));
			a_actor->AddObjectToContainer(a_obj, xl, n, nullptr);
		}

		std::vector<std::pair<RE::TESBoundObject*, Template>> PieceForms()
		{
			std::vector<std::pair<RE::TESBoundObject*, Template>> out;
			std::scoped_lock l(g_lock);
			for (auto& t : g_pieces) {
				if (auto* o = RE::TESForm::LookupByID<RE::TESBoundObject>(t.base)) out.emplace_back(o, t);
			}
			return out;
		}

		std::pair<std::int32_t, std::int32_t> Missing(RE::Actor* a_actor, const std::vector<std::pair<RE::TESBoundObject*, Template>>& a_forms)
		{
			std::int32_t n = 0, cost = 0;
			for (auto& [o, t] : a_forms) {
				if (CountMatching(a_actor, o, t) < 1) {
					++n;
					cost += CopyValue(o, t);
				}
			}
			return { n, static_cast<std::int32_t>(std::lround(cost * Config().uniformCostMult)) };
		}

		std::int32_t Gold(RE::TESObjectREFR* a_ref)
		{
			auto* gold = Forms::Get().gold;
			if (!gold) return 0;
			auto counts = a_ref->GetInventoryCounts([gold](RE::TESBoundObject& o) { return &o == gold; });
			auto it = counts.find(gold);
			return it != counts.end() ? it->second : 0;
		}

		std::string DisplayName(RE::TESBoundObject* a_obj, const Template& t)
		{
			return t.name.empty() ? std::string(a_obj->GetName()) : t.name;
		}
	}

	Snapshot BuildSnapshot()
	{
		Snapshot s;
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player) return s;
		const auto forms = PieceForms();

		std::unordered_map<std::uint32_t, std::vector<std::string>> slotUse;
		for (auto& [o, t] : forms) {
			Piece p;
			p.tmpl = t;
			p.item = o->GetFormID();
			p.name = DisplayName(o, t);
			if (const auto d = Describe(t); !d.empty()) p.name += " (" + d + ")";
			p.kind = Kind(o);
			p.value = CopyValue(o, t);
			if (auto* armo = o->As<RE::TESObjectARMO>()) {
#ifdef SFF_RUNTIME17
				p.slots = static_cast<std::uint32_t>(armo->GetSlotMask().get());
#else
				p.slots = static_cast<std::uint32_t>(armo->GetSlotMask());
#endif
				for (std::uint32_t bit = 0; bit < 32; ++bit) {
					if (p.slots & (1u << bit)) slotUse[bit].push_back(p.name);
				}
			}
			s.setValue += p.value;
			s.pieces.push_back(std::move(p));
		}
		for (auto& [bit, names] : slotUse) {
			if (names.size() > 1) {
				std::string list;
				for (auto& n : names) list += (list.empty() ? "" : ", ") + n;
				s.slotClashes.push_back(fmt::format("slot {}: {}", bit + 30, list));
			}
		}

		auto inUniform = [&](const Template& t) {
			return std::ranges::any_of(forms, [&](auto& p) { return p.second.Same(t); });
		};

		auto inv = player->GetInventory([](RE::TESBoundObject& o) { return Eligible(&o); });
		for (auto& [obj, data] : inv) {
			if (data.first <= 0) continue;
			// One row per distinct special instance, plus one for the plain ones.
			std::vector<std::pair<Template, std::int32_t>> variants;
			std::int32_t custom = 0;
			if (data.second && data.second->extraLists) {
				for (auto* xl : *data.second->extraLists) {
					if (!xl) continue;
					auto t = FromExtra(obj, xl);
					if (t.Plain()) continue;
					const auto n = std::max<std::int32_t>(1, xl->GetCount());
					custom += n;
					auto it = std::ranges::find_if(variants, [&](auto& v) { return v.first.Same(t); });
					if (it != variants.end()) it->second += n; else variants.emplace_back(t, n);
				}
			}
			if (data.first > custom) {
				Template plain;
				plain.base = obj->GetFormID();
				variants.emplace_back(plain, data.first - custom);
			}
			for (auto& [t, n] : variants) {
				InventoryRow row;
				row.tmpl = t;
				row.item = obj->GetFormID();
				row.name = DisplayName(obj, t);
				row.kind = Kind(obj);
				row.detail = Describe(t);
				row.value = CopyValue(obj, t);
				row.count = n;
				row.inUniform = inUniform(t);
				s.inventory.push_back(std::move(row));
			}
		}
		std::ranges::sort(s.inventory, [](const InventoryRow& a, const InventoryRow& b) {
			return a.kind == b.kind ? a.name < b.name : a.kind < b.kind;
		});

		auto& r = Roster::Get();
		std::scoped_lock l(r.Mutex());
		for (auto& f : r.List()) {
			auto* actor = f.Actor();
			if (!actor) continue;
			FollowerRow row;
			row.ref = f.refID;
			row.name = f.name;
			std::tie(row.missing, row.cost) = Missing(actor, forms);
			row.wearing = !f.uniformGiven.empty();
			s.followers.push_back(std::move(row));
		}
		s.gold = Gold(player);
		return s;
	}

	void AddPiece(const Template& a_tmpl)
	{
		auto* o = RE::TESForm::LookupByID<RE::TESBoundObject>(a_tmpl.base);
		if (!Eligible(o)) return;
		std::scoped_lock l(g_lock);
		if (std::ranges::none_of(g_pieces, [&](const Template& t) { return t.Same(a_tmpl); })) g_pieces.push_back(a_tmpl);
	}

	void RemovePiece(const Template& a_tmpl)
	{
		std::scoped_lock l(g_lock);
		std::erase_if(g_pieces, [&](const Template& t) { return t.Same(a_tmpl); });
	}

	void ApplyTo(const std::vector<RE::FormID>& a_followers)
	{
		const auto forms = PieceForms();
		if (forms.empty()) {
			Notify(Note::kUniform, "The uniform is empty.");
			return;
		}
		auto& r = Roster::Get();
		std::scoped_lock l(r.Mutex());

		std::int32_t total = 0;
		for (auto id : a_followers) {
			if (auto* f = r.Find(id); f && f->Actor()) total += Missing(f->Actor(), forms).second;
		}
		if (total > 0 && !PayGold(total, nullptr, "uniform copies")) {
			Notify(Note::kGold, fmt::format("Outfitting them costs {} gold.", total));
			return;
		}

		auto* equip = RE::ActorEquipManager::GetSingleton();
		auto equipAll = [&](RE::Actor* a_actor) {
			if (!equip) return;
			for (auto& [o, t] : forms) {
				equip->EquipObject(a_actor, o, FindInstance(a_actor, o, t), 1, nullptr, true, false, false, false);
			}
		};

		std::int32_t outfitted = 0;
		for (auto id : a_followers) {
			auto* f = r.Find(id);
			auto* actor = f ? f->Actor() : nullptr;
			if (!actor) continue;
			for (auto& [o, t] : forms) {
				if (CountMatching(actor, o, t) >= 1) continue;
				GiveCopy(actor, o, t);
				const auto n = CopyCount(o);
				auto it = std::ranges::find_if(f->uniformGiven, [o](auto& p) { return p.first == o->GetFormID(); });
				if (it != f->uniformGiven.end()) it->second += n; else f->uniformGiven.emplace_back(o->GetFormID(), n);
			}
			if (Config().uniformLocksOutfit && !f->outfitLocked) {
				f->outfitLocked = true;
				f->uniformLockedOutfit = true;
				r.Apply(*f);
			}
			equipAll(actor);
			++outfitted;
		}
		Notify(Note::kUniform, fmt::format("Outfitted {} follower{} in the uniform.", outfitted, outfitted == 1 ? "" : "s"));
	}

	void RemoveFrom(const std::vector<RE::FormID>& a_followers)
	{
		auto& r = Roster::Get();
		std::scoped_lock l(r.Mutex());
		auto* equip = RE::ActorEquipManager::GetSingleton();
		const auto forms = PieceForms();
		for (auto id : a_followers) {
			auto* f = r.Find(id);
			auto* actor = f ? f->Actor() : nullptr;
			if (!actor) continue;
			for (auto& [item, count] : f->uniformGiven) {
				auto* o = RE::TESForm::LookupByID<RE::TESBoundObject>(item);
				if (!o) continue;
				// Prefer removing the uniform's own variant (e.g. the enchanted copy).
				RE::ExtraDataList* xl = nullptr;
				for (auto& [po, t] : forms) {
					if (po == o && (xl = FindInstance(actor, o, t)) != nullptr) break;
				}
				auto inv = actor->GetInventoryCounts([o](RE::TESBoundObject& b) { return &b == o; });
				const auto have = inv.contains(o) ? inv[o] : 0;
				if (have <= 0) continue;
				if (equip) equip->UnequipObject(actor, o, xl, 1, nullptr, true, false, false, false, nullptr);
				actor->RemoveItem(o, std::min(have, count), RE::ITEM_REMOVE_REASON::kRemove, xl, nullptr);
			}
			f->uniformGiven.clear();
			if (f->uniformLockedOutfit) {
				f->uniformLockedOutfit = false;
				f->outfitLocked = false;
				r.Apply(*f);
			}
			Notify(Note::kUniform, fmt::format("{} took off the uniform.", f->name));
		}
	}

	// Record 'UNIF' v2: count, then per piece: base, enchantment, charge, health, name length + bytes.
	void Save(SKSE::SerializationInterface* a)
	{
		std::scoped_lock l(g_lock);
		const auto n = static_cast<std::uint32_t>(g_pieces.size());
		a->WriteRecordData(&n, sizeof(n));
		for (auto& t : g_pieces) {
			a->WriteRecordData(&t.base, sizeof(t.base));
			a->WriteRecordData(&t.enchantment, sizeof(t.enchantment));
			a->WriteRecordData(&t.charge, sizeof(t.charge));
			a->WriteRecordData(&t.health, sizeof(t.health));
			const auto len = static_cast<std::uint32_t>(t.name.size());
			a->WriteRecordData(&len, sizeof(len));
			if (len) a->WriteRecordData(t.name.data(), len);
		}
	}

	void Load(SKSE::SerializationInterface* a, std::uint32_t a_version)
	{
		std::scoped_lock l(g_lock);
		g_pieces.clear();
		std::uint32_t n = 0;
		if (a->ReadRecordData(&n, sizeof(n)) != sizeof(n)) return;
		for (std::uint32_t i = 0; i < n; ++i) {
			Template t;
			if (a->ReadRecordData(&t.base, sizeof(t.base)) != sizeof(t.base)) break;
			if (a_version >= 2) {
				std::uint32_t len = 0;
				a->ReadRecordData(&t.enchantment, sizeof(t.enchantment));
				a->ReadRecordData(&t.charge, sizeof(t.charge));
				a->ReadRecordData(&t.health, sizeof(t.health));
				a->ReadRecordData(&len, sizeof(len));
				if (len > 0 && len < 1024) {
					t.name.resize(len);
					a->ReadRecordData(t.name.data(), len);
				}
			}
			if (!a->ResolveFormID(t.base, t.base)) continue;
			if (t.enchantment && !a->ResolveFormID(t.enchantment, t.enchantment)) t.enchantment = 0;
			g_pieces.push_back(std::move(t));
		}
	}

	void Revert()
	{
		std::scoped_lock l(g_lock);
		g_pieces.clear();
	}
}
