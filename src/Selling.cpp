#include "Selling.h"
#include "Config.h"
#include "Forms.h"
#include "Native.h"

namespace SFF::Selling
{
	namespace
	{
		using AV = RE::ActorValue;

		RE::BGSLocation* CityLocation(int a_city)
		{
			if (a_city < 0 || a_city >= kCityCount) return nullptr;
			auto* loc = RE::TESForm::LookupByID<RE::BGSLocation>(kCities[a_city].location);
			// Make sure the ID really is that city (a mod could have changed it).
			const char* n = loc ? loc->GetName() : nullptr;
			if (!n || !std::string_view(n).contains(kCities[a_city].name)) return nullptr;
			return loc;
		}

		RE::TESObjectREFR* CityMarker(int a_city)
		{
			auto* loc = CityLocation(a_city);
			return loc ? loc->worldLocMarker.get().get() : nullptr;
		}

		float Setting(const char* a_name, float a_default)
		{
			auto* gs = RE::GameSettingCollection::GetSingleton();
			auto* s = gs ? gs->GetSetting(a_name) : nullptr;
			return s ? s->GetFloat() : a_default;
		}

		// Vanilla barter: buying costs value x (fBarterMax .. fBarterMin by Speech 0..100),
		// selling pays value / that same factor.
		float Divisor(std::int32_t a_speech)
		{
			const float hi = Setting("fBarterMax", 3.3f), lo = Setting("fBarterMin", 2.0f);
			const float t = std::clamp(static_cast<float>(a_speech), 0.0f, 100.0f) / 100.0f;
			return std::max(1.0f, hi - (hi - lo) * t);
		}

		// Round trip in game hours from where you are: walking there and back plus a few
		// hours at the market. 0 if the city can't be found.
		float TripHours(int a_city, RE::PlayerCharacter* a_player)
		{
			auto* marker = CityMarker(a_city);
			if (!marker) return 0.0f;
			float oneWay = 10.0f;  // you're indoors or in another worldspace
			if (a_player && a_player->GetWorldspace() && a_player->GetWorldspace() == marker->GetWorldspace()) {
				oneWay = std::clamp(a_player->GetPosition().GetDistance(marker->GetPosition()) / 15000.0f, 1.0f, 24.0f);
			}
			return oneWay * 2.0f + 3.0f;
		}

		std::string KindOf(RE::TESBoundObject* a_obj)
		{
			switch (a_obj->GetFormType()) {
			case RE::FormType::Weapon:      return "Weapon";
			case RE::FormType::Armor:       return "Armor";
			case RE::FormType::AlchemyItem: return "Potion";
			case RE::FormType::Ingredient:  return "Ingredient";
			case RE::FormType::Book:        return "Book";
			case RE::FormType::Ammo:        return "Ammo";
			case RE::FormType::Scroll:      return "Scroll";
			default:                        return "Misc";
			}
		}

		bool Sellable(RE::TESBoundObject& a_obj)
		{
			auto* gold = Forms::Get().gold;
			if (&a_obj == gold || a_obj.GetGoldValue() <= 0) return false;
			switch (a_obj.GetFormType()) {
			case RE::FormType::Weapon:
			case RE::FormType::Armor:
			case RE::FormType::AlchemyItem:
			case RE::FormType::Ingredient:
			case RE::FormType::Book:
			case RE::FormType::Ammo:
			case RE::FormType::Scroll:
			case RE::FormType::Misc:
			case RE::FormType::SoulGem:
				return true;
			default:
				return false;  // keys, lights, ...
			}
		}

		RE::Actor* Source(RE::FormID a_follower, bool a_fromFollower)
		{
			if (a_fromFollower) return RE::TESForm::LookupByID<RE::Actor>(a_follower);
			return RE::PlayerCharacter::GetSingleton();
		}

		std::vector<Row> Rows(RE::Actor* a_from)
		{
			std::vector<Row> rows;
			if (!a_from) return rows;
			auto inv = a_from->GetInventory([](RE::TESBoundObject& o) { return Sellable(o); });
			for (auto& [obj, data] : inv) {
				auto& entry = data.second;
				if (data.first <= 0 || !entry) continue;
				if (entry->IsQuestObject() || entry->IsWorn()) continue;  // never quest items or what they're wearing
				Row r;
				r.item = obj->GetFormID();
				const char* n = obj->GetName();
				r.name = n && *n ? n : "(unnamed)";
				r.kind = KindOf(obj);
				r.count = data.first;
				r.value = std::max(1, entry->GetValue());
				rows.push_back(std::move(r));
			}
			std::ranges::sort(rows, [](const Row& a, const Row& b) { return a.name < b.name; });
			return rows;
		}

		void ReturnHome(Follower& a_f, RE::Actor* a_actor, RE::PlayerCharacter* a_player)
		{
			const auto city = (a_f.tripCity >= 0 && a_f.tripCity < kCityCount) ? kCities[a_f.tripCity].name : "the city";
			const auto gold = a_f.tripGold;
			a_f.tripCity = -1;
			a_f.tripGold = 0;
			a_f.tripReturnDay = 0.0f;
			if (a_actor->IsDisabled()) a_actor->Enable(false);
			// Back next to you.
			a_actor->MoveTo(a_player);
			const float z = a_player->GetAngleZ();
			auto pos = a_player->GetPosition();
			pos.x -= std::sin(z) * 160.0f;
			pos.y -= std::cos(z) * 160.0f;
			a_actor->SetPosition(pos, true);
			Roster::Get().RefreshPackages(a_f.refID);
			if (auto* g = Forms::Get().gold; g && gold > 0) {
				a_player->AddObjectToContainer(g, nullptr, gold, nullptr);
				Native::PlayFormSound(Native::kGoldUpSound);
			}
			Notify(Note::kGold, fmt::format("{} is back from {} with {} gold.", a_f.name, city, gold));
			logger::info("{} returned from {} with {} gold", a_f.name, city, gold);
		}
	}

	std::int32_t Price(std::int32_t a_value, std::int32_t a_count, float a_divisor)
	{
		return static_cast<std::int32_t>(std::floor(static_cast<float>(a_value) / a_divisor)) * a_count;
	}

	Snapshot Build(RE::FormID a_follower, bool a_fromFollower)
	{
		Snapshot s;
		s.follower = a_follower;
		s.fromFollower = a_fromFollower;
		auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_follower);
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!actor || !player) return s;
		s.name = actor->GetDisplayFullName();
		s.speech = static_cast<std::int32_t>(actor->AsActorValueOwner()->GetActorValue(AV::kSpeech));
		s.priceDivisor = Divisor(s.speech);
		for (int c = 0; c < kCityCount; ++c) s.hours[c] = TripHours(c, player);
		{
			auto& r = Roster::Get();
			std::scoped_lock l(r.Mutex());
			if (auto* f = r.Find(a_follower); f && f->tripCity >= 0) {
				s.away = true;
				s.awayCity = f->tripCity < kCityCount ? kCities[f->tripCity].name : "a city";
				s.hoursLeft = std::max(0.0f, (f->tripReturnDay - GameDaysPassed()) * 24.0f);
				s.awayGold = f->tripGold;
			}
		}
		if (!s.away) s.rows = Rows(Source(a_follower, a_fromFollower));
		return s;
	}

	void Send(RE::FormID a_follower, bool a_fromFollower, const std::vector<std::pair<RE::FormID, std::int32_t>>& a_items, int a_city)
	{
		auto& r = Roster::Get();
		std::scoped_lock l(r.Mutex());
		auto* f = r.Find(a_follower);
		auto* actor = f ? f->Actor() : nullptr;
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!f || !actor || !player || f->tripCity >= 0 || a_items.empty()) return;
		if (actor->IsInCombat() || player->IsInCombat()) {
			Notify(Note::kAlways, fmt::format("{} can't leave in the middle of a fight.", f->name));
			return;
		}
		const float hours = TripHours(a_city, player);
		auto* marker = CityMarker(a_city);
		if (hours <= 0.0f || !marker) {
			Notify(Note::kAlways, "That city can't be found (a mod may have changed it).");
			return;
		}
		auto* from = Source(a_follower, a_fromFollower);
		if (!from) return;
		const float divisor = Divisor(static_cast<std::int32_t>(actor->AsActorValueOwner()->GetActorValue(AV::kSpeech)));

		// Take the loot, using the current counts and values.
		const auto rows = Rows(from);
		std::int32_t gold = 0, pieces = 0;
		for (auto& [id, want] : a_items) {
			auto it = std::ranges::find_if(rows, [id](const Row& x) { return x.item == id; });
			auto* obj = RE::TESForm::LookupByID<RE::TESBoundObject>(id);
			if (it == rows.end() || !obj || want <= 0) continue;
			const auto n = std::min(want, it->count);
			from->RemoveItem(obj, n, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			gold += Price(it->value, n, divisor);
			pieces += n;
		}
		if (pieces == 0) return;

		f->tripCity = a_city;
		f->tripGold = gold;
		f->tripReturnDay = GameDaysPassed() + hours / 24.0f;
		actor->MoveTo(marker);  // they really are in the city while away
		Roster::Get().RefreshPackages(a_follower);
		Notify(Note::kGold, fmt::format("{} sets off for {} with {} item{}. Back in about {:.0f} hours.", f->name, kCities[a_city].name,
			pieces, pieces == 1 ? "" : "s", hours));
		logger::info("{} sent to {} with {} items (expected {} gold, {:.1f} h)", f->name, kCities[a_city].name, pieces, gold, hours);
	}

	void Tick(Follower& a_f, RE::Actor* a_actor, RE::PlayerCharacter* a_player)
	{
		if (a_f.tripCity < 0 || !a_actor || !a_player) return;
		if (GameDaysPassed() < a_f.tripReturnDay) return;
		if (a_player->IsInCombat()) return;  // they turn up once the fight is over
		ReturnHome(a_f, a_actor, a_player);
	}

	void PayOut(Follower& a_f)
	{
		if (a_f.tripCity < 0) return;
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (auto* g = Forms::Get().gold; g && player && a_f.tripGold > 0) {
			player->AddObjectToContainer(g, nullptr, a_f.tripGold, nullptr);
			Notify(Note::kGold, fmt::format("{} sends you the {} gold from the sale.", a_f.name, a_f.tripGold));
		}
		a_f.tripCity = -1;
		a_f.tripGold = 0;
	}
}
