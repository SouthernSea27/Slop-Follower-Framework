#include "Training.h"
#include "Config.h"
#include "Forms.h"
#include "Papyrus.h"
#include "Roster.h"

namespace SFF::Training
{
	namespace
	{
		constexpr float kSkillCap = 100.0f;
		constexpr std::int32_t kVanillaTrainingsPerLevel = 5;

		std::int32_t Gold(RE::PlayerCharacter* a_player)
		{
			auto* gold = Forms::Get().gold;
			if (!gold) return 0;
			auto counts = a_player->GetInventoryCounts([gold](RE::TESBoundObject& o) { return &o == gold; });
			auto it = counts.find(gold);
			return it != counts.end() ? it->second : 0;
		}

		bool NoLimits() { return Config().noTrainingLimits; }

		const char* SchoolName(RE::ActorValue a_av)
		{
			for (auto& s : Skills) {
				if (s.av == a_av) return s.label;
			}
			return "None";
		}

		void RollLevelCounters()
		{
			auto& r = Roster::Get();
			const auto lvl = RE::PlayerCharacter::GetSingleton()->GetLevel();
			if (r.trainLevel != lvl) {
				r.trainLevel = lvl;
				r.trainCount = 0;
			}
		}
	}

	std::int32_t TrainingsLeftThisLevel()
	{
		if (NoLimits() || !Config().vanillaTrainingLimit) return 999;
		RollLevelCounters();
		return std::max(0, kVanillaTrainingsPerLevel - Roster::Get().trainCount);
	}

	std::int32_t TeachesLeft(RE::FormID a_follower)
	{
		auto& r = Roster::Get();
		std::scoped_lock l(r.Mutex());
		auto* f = r.Find(a_follower);
		if (!f) return 0;
		if (NoLimits()) return 999;
		const auto lvl = RE::PlayerCharacter::GetSingleton()->GetLevel();
		if (f->teachLevel != lvl) return Config().teachPerLevel;
		return std::max(0, Config().teachPerLevel - f->teachCount);
	}

	std::vector<SkillRow> TrainableFrom(RE::Actor* a_follower)
	{
		std::vector<SkillRow> rows;
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!a_follower || !player) return rows;
		auto* pav = player->AsActorValueOwner();
		auto* fav = a_follower->AsActorValueOwner();
		for (std::size_t i = 0; i < std::size(Skills); ++i) {
			const float p = pav->GetBaseActorValue(Skills[i].av);
			const float f = fav->GetActorValue(Skills[i].av);
			if ((f > p || NoLimits()) && p < kSkillCap) {
				rows.push_back({ i, p, f, static_cast<std::int32_t>(Config().trainingCostPerLevel * p) });
			}
		}
		return rows;
	}

	std::vector<SkillRow> TeachableTo(RE::Actor* a_follower)
	{
		std::vector<SkillRow> rows;
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!a_follower || !player) return rows;
		auto* pav = player->AsActorValueOwner();
		auto* fav = a_follower->AsActorValueOwner();
		for (std::size_t i = 0; i < std::size(Skills); ++i) {
			const float p = pav->GetBaseActorValue(Skills[i].av);
			const float f = fav->GetActorValue(Skills[i].av);
			if ((p > f || NoLimits()) && f < kSkillCap) {
				rows.push_back({ i, p, f, 0 });
			}
		}
		return rows;
	}

	std::vector<SpellRow> TeachableSpells(RE::Actor* a_follower)
	{
		std::vector<SpellRow> rows;
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!a_follower || !player) return rows;
		auto* fav = a_follower->AsActorValueOwner();

		std::unordered_set<RE::SpellItem*> seen;
		auto consider = [&](RE::SpellItem* s) {
			if (!s || !seen.insert(s).second) return;
			if (s->GetSpellType() != RE::MagicSystem::SpellType::kSpell) return;
			if (a_follower->HasSpell(s)) return;
			auto* eff = s->GetCostliestEffectItem();
			auto* mgef = eff ? eff->baseEffect : nullptr;
			SpellRow row;
			row.spell = s->GetFormID();
			row.name = s->GetName();
			row.school = mgef ? SchoolName(mgef->GetMagickSkill()) : "None";
			row.minSkill = mgef ? mgef->GetMinimumSkillLevel() : 0;
			row.allowed = true;
			if (Config().teachSpellsRequireSkill && !NoLimits() && mgef && mgef->GetMagickSkill() != RE::ActorValue::kNone) {
				const float skill = fav->GetActorValue(mgef->GetMagickSkill());
				if (skill < static_cast<float>(row.minSkill)) {
					row.allowed = false;
					row.reason = fmt::format("needs {} {}", row.school, row.minSkill);
				}
			}
			if (row.name.empty()) return;
			rows.push_back(std::move(row));
		};

		for (auto* s : player->GetActorRuntimeData().addedSpells) consider(s);
		if (auto* base = player->GetActorBase(); base && base->actorEffects) {
			for (std::uint32_t i = 0; i < base->actorEffects->numSpells; ++i) consider(base->actorEffects->spells[i]);
		}
		std::ranges::sort(rows, [](const SpellRow& a, const SpellRow& b) {
			return a.school == b.school ? a.minSkill < b.minSkill : a.school < b.school;
		});
		return rows;
	}

	void TrainWith(RE::FormID a_follower, std::size_t a_skill)
	{
		if (!Config().trainWithFollowers || a_skill >= std::size(Skills)) return;
		auto& r = Roster::Get();
		std::scoped_lock l(r.Mutex());
		auto* f = r.Find(a_follower);
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!f || !player) return;
		auto* actor = f->Actor();
		if (!actor) return;

		if (TrainingsLeftThisLevel() <= 0) {
			Notify(Note::kTraining, "You can't train any more until you level up.");
			return;
		}
		const auto& sk = Skills[a_skill];
		const float p = player->AsActorValueOwner()->GetBaseActorValue(sk.av);
		const float fl = actor->AsActorValueOwner()->GetActorValue(sk.av);
		if (p >= kSkillCap || (fl <= p && !NoLimits())) {
			Notify(Note::kTraining, fmt::format("{} has nothing left to teach you in {}.", f->name, sk.label));
			return;
		}
		const auto cost = static_cast<std::int32_t>(Config().trainingCostPerLevel * p);
		if (Gold(player) < cost || !PayGold(cost, actor, "training")) {
			Notify(Note::kTraining, fmt::format("Training costs {} gold.", cost));
			return;
		}
		Papyrus::CallStatic("Game", "IncrementSkill", RE::BSFixedString(sk.papyrusName));
		RollLevelCounters();
		++r.trainCount;
		Notify(Note::kTraining, fmt::format("{} trained you in {}.", f->name, sk.label));
	}

	void TeachSkill(RE::FormID a_follower, std::size_t a_skill)
	{
		if (!Config().teachSkills || a_skill >= std::size(Skills)) return;
		auto& r = Roster::Get();
		std::scoped_lock l(r.Mutex());
		auto* f = r.Find(a_follower);
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!f || !player) return;
		auto* actor = f->Actor();
		if (!actor) return;

		const auto lvl = player->GetLevel();
		if (f->teachLevel != lvl) {
			f->teachLevel = lvl;
			f->teachCount = 0;
		}
		if (!NoLimits() && f->teachCount >= Config().teachPerLevel) {
			Notify(Note::kTraining, fmt::format("{} needs time to practise before learning more.", f->name));
			return;
		}
		const auto& sk = Skills[a_skill];
		const float p = player->AsActorValueOwner()->GetBaseActorValue(sk.av);
		auto* fav = actor->AsActorValueOwner();
		const float cur = fav->GetActorValue(sk.av);
		if (cur >= kSkillCap || (cur >= p && !NoLimits())) {
			Notify(Note::kTraining, fmt::format("You have nothing left to teach {} in {}.", f->name, sk.label));
			return;
		}
		// Permanent modifier: survives the NPC's level-based skill recalculation.
#ifdef SFF_RUNTIME17
		fav->ModBaseActorValue(sk.av, 1.0f);  // 16.10 name of the same function
#else
		fav->ModActorValue(sk.av, 1.0f);
#endif
		++f->teachCount;
		Notify(Note::kTraining, fmt::format("You taught {} some {}.", f->name, sk.label));
	}

	// ---------------------------------------------------------------- vanilla trainers

	void ApplyVanillaLimits(bool a_noLimits)
	{
		static std::unordered_map<RE::TESClass*, std::uint8_t> s_classMax;  // originals
		static std::optional<std::int32_t>                     s_perLevel;
		static bool                                            s_applied = false;
		if (a_noLimits == s_applied) return;

		auto* gs = RE::GameSettingCollection::GetSingleton();
		auto* perLevel = gs ? gs->GetSetting("iTrainingNumAllowedPerLevel") : nullptr;
		auto* dh = RE::TESDataHandler::GetSingleton();
		if (a_noLimits) {
			if (perLevel) {
				s_perLevel = perLevel->data.i;
				perLevel->data.i = 9999;
			}
			if (dh) {
				for (auto* c : dh->GetFormArray<RE::TESClass>()) {
					if (!c || c->data.maximumTrainingLevel == 0) continue;  // not a trainer class
					s_classMax[c] = c->data.maximumTrainingLevel;
					c->data.maximumTrainingLevel = 100;
				}
			}
			logger::info("No training limits: on ({} trainer classes raised to 100)", s_classMax.size());
		} else {
			if (perLevel && s_perLevel) perLevel->data.i = *s_perLevel;
			for (auto& [c, v] : s_classMax) c->data.maximumTrainingLevel = v;
			s_classMax.clear();
			s_perLevel.reset();
			logger::info("No training limits: off (vanilla trainer limits restored)");
		}
		s_applied = a_noLimits;
	}

	// ---------------------------------------------------------------- shouts (experimental)

	namespace
	{
		enum class ShoutRisk
		{
			kNone,
			kQuest,      // quest-scripted (Call Dragon, Dragonrend, Call of Valor)
			kScripted,   // DLC summon/scripted (Durnehviir, Soul Tear, Bend Will)
			kKnockdown   // Unrelenting Force
		};

		ShoutRisk RiskOf(const RE::TESShout* a_shout)
		{
			switch (a_shout->GetFormID()) {
			case 0x00046B8C:  // Call Dragon
			case 0x00044250:  // Dragonrend
			case 0x0005196A:  // Call of Valor
				return ShoutRisk::kQuest;
			case 0x00013E07:  // Unrelenting Force
				return ShoutRisk::kKnockdown;
			default:
				break;
			}
			const std::string_view n = a_shout->GetName();
			if (n == "Call Dragon"sv || n == "Dragonrend"sv || n == "Call of Valor"sv) return ShoutRisk::kQuest;
			if (n == "Summon Durnehviir"sv || n == "Soul Tear"sv || n == "Bend Will"sv) return ShoutRisk::kScripted;
			return ShoutRisk::kNone;
		}

		const char* RiskLabel(ShoutRisk a_risk)
		{
			switch (a_risk) {
			case ShoutRisk::kQuest:     return "quest shout - experimental";
			case ShoutRisk::kScripted:  return "scripted shout - experimental";
			case ShoutRisk::kKnockdown: return "knocks you and allies down";
			default:                    return "";
			}
		}

		std::pair<int, int> WordCounts(const RE::TESShout* a_shout)  // known, unlocked
		{
			int known = 0, unlocked = 0;
			for (auto& v : a_shout->variations) {
				if (!v.word) continue;
				const auto flags = v.word->GetFormFlags();
				if (flags & RE::TESForm::RecordFlags::kKnown) ++known;
				if (flags & RE::TESForm::RecordFlags::kUnlocked) ++unlocked;
			}
			return { known, unlocked };
		}

		// Why a shout can't be taught right now (empty = allowed).
		std::string BlockReason(const RE::TESShout* a_shout)
		{
			const auto& cfg = Config();
			switch (RiskOf(a_shout)) {
			case ShoutRisk::kQuest:
			case ShoutRisk::kScripted:
				if (!cfg.teachShoutsAllowQuest) return "quest/scripted shout (enable in Settings)";
				break;
			case ShoutRisk::kKnockdown:
				if (!cfg.teachShoutsAllowAllyKnockdown) return "knocks you down (enable in Settings)";
				break;
			default:
				break;
			}
			return {};
		}

		bool HasShout(RE::Actor* a_actor, RE::TESShout* a_shout)
		{
			auto* base = a_actor->GetActorBase();
			if (!base || !base->actorEffects) return false;
			return base->actorEffects->GetIndex(a_shout).has_value();
		}

		// Every shout the player knows at least one word of. The player's own shout
		// list only gains a shout once a word is unlocked, so known-but-locked shouts
		// are found through their words. Dragon/NPC copies share names and words with
		// the player versions, so keep one per name: the player's own, else the lowest
		// FormID (the player versions come first in each master).
		std::vector<RE::TESShout*> PlayerShouts()
		{
			std::vector<RE::TESShout*> out;
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* pbase = player ? player->GetActorBase() : nullptr;
			std::unordered_map<std::string, RE::TESShout*> byName;
			std::unordered_set<RE::TESShout*> own;
			if (pbase && pbase->actorEffects) {
				auto* fx = pbase->actorEffects;
				for (std::uint32_t i = 0; i < fx->numShouts; ++i) {
					if (auto* s = fx->shouts[i]; s && s->GetName() && *s->GetName()) {
						own.insert(s);
						byName[s->GetName()] = s;
					}
				}
			}
			if (auto* dh = RE::TESDataHandler::GetSingleton()) {
				for (auto* s : dh->GetFormArray<RE::TESShout>()) {
					if (!s || !s->GetName() || !*s->GetName() || WordCounts(s).first == 0) continue;
					auto& slot = byName[s->GetName()];
					if (!slot || (!own.contains(slot) && s->GetFormID() < slot->GetFormID())) slot = s;
				}
			}
			for (auto& [name, s] : byName) out.push_back(s);
			std::ranges::sort(out, [](auto* a, auto* b) { return std::string_view(a->GetName()) < std::string_view(b->GetName()); });
			return out;
		}
	}

	namespace
	{
		// Logs what the shout list was built from, once per change, so a missing
		// shout can be traced from SFF.log.
		void LogShoutDiagnostics(RE::Actor* a_follower, const std::vector<ShoutRow>& a_rows)
		{
			std::string text = fmt::format("Shout list for {} ({:08X}):\n", a_follower->GetDisplayFullName(), a_follower->GetFormID());
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* pbase = player ? player->GetActorBase() : nullptr;
			if (pbase && pbase->actorEffects) {
				auto* fx = pbase->actorEffects;
				text += fmt::format("  player record {:08X} has {} shouts:", pbase->GetFormID(), fx->numShouts);
				for (std::uint32_t i = 0; i < fx->numShouts; ++i) {
					if (auto* sh = fx->shouts[i]) text += fmt::format(" [{} {:08X}]", sh->GetName() ? sh->GetName() : "?", sh->GetFormID());
				}
				text += "\n";
			} else {
				text += "  player record has no spell list\n";
			}
			if (auto* dh = RE::TESDataHandler::GetSingleton()) {
				for (auto* sh : dh->GetFormArray<RE::TESShout>()) {
					if (!sh) continue;
					std::string words;
					bool any = false;
					for (auto& v : sh->variations) {
						if (!v.word) { words += " -"; continue; }
						const auto fl = v.word->GetFormFlags();
						if (fl & (RE::TESForm::RecordFlags::kKnown | RE::TESForm::RecordFlags::kUnlocked)) any = true;
						words += fmt::format(" {:08X}:{:X}", v.word->GetFormID(), fl);
					}
					const std::string_view n = sh->GetName() ? sh->GetName() : "";
					if (any || n == "Call of Valor"sv) text += fmt::format("  shout {:08X} '{}' words{}\n", sh->GetFormID(), n, words);
				}
			}
			for (auto& r : a_rows) {
				text += fmt::format("  row {:08X} '{}' known={} taught={} allowed={} {}\n", r.shout, r.name, r.known, r.taughtByUs, r.allowed, r.reason);
			}
			static std::string s_last;
			static std::mutex  s_lock;
			std::scoped_lock l(s_lock);
			if (text == s_last) return;
			s_last = text;
			logger::info("{}", text);
		}
	}

	std::vector<ShoutRow> TeachableShouts(RE::Actor* a_follower)
	{
		std::vector<ShoutRow> rows;
		if (!a_follower) return rows;
		auto& r = Roster::Get();
		std::vector<RE::FormID> taught;
		{
			std::scoped_lock l(r.Mutex());
			if (auto* f = r.Find(a_follower->GetFormID())) taught = f->taughtShouts;
		}
		for (auto* s : PlayerShouts()) {
			ShoutRow row;
			row.shout = s->GetFormID();
			row.name = s->GetName();
			row.known = HasShout(a_follower, s);
			row.taughtByUs = std::ranges::find(taught, row.shout) != taught.end();
			row.warning = RiskLabel(RiskOf(s));
			row.reason = BlockReason(s);
			row.allowed = row.reason.empty();
			rows.push_back(std::move(row));
		}
		LogShoutDiagnostics(a_follower, rows);
		return rows;
	}

	void TeachShout(RE::FormID a_follower, RE::FormID a_shout)
	{
		if (!Config().teachShouts) return;
		auto& r = Roster::Get();
		std::scoped_lock l(r.Mutex());
		auto* f = r.Find(a_follower);
		auto* shout = RE::TESForm::LookupByID<RE::TESShout>(a_shout);
		if (!f || !shout) return;
		auto* actor = f->Actor();
		if (!actor || HasShout(actor, shout)) return;
		if (const auto reason = BlockReason(shout); !reason.empty()) {
			Notify(Note::kTraining, fmt::format("{} can't be taught ({}).", shout->GetName(), reason));
			return;
		}
		if (actor->AddShout(shout) || HasShout(actor, shout)) {
			f->taughtShouts.push_back(a_shout);
			Notify(Note::kTraining, fmt::format("You taught {} the {} shout.", f->name, shout->GetName()));
		}
	}

	void ForgetShout(RE::FormID a_follower, RE::FormID a_shout)
	{
		auto& r = Roster::Get();
		std::scoped_lock l(r.Mutex());
		auto* f = r.Find(a_follower);
		auto* shout = RE::TESForm::LookupByID<RE::TESShout>(a_shout);
		if (!f || !shout) return;
		auto it = std::ranges::find(f->taughtShouts, a_shout);
		if (it == f->taughtShouts.end()) return;  // only undo what SFF added
		auto* actor = f->Actor();
		auto* base = actor ? actor->GetActorBase() : nullptr;
		if (base && base->actorEffects) {
			if (actor->GetActorRuntimeData().selectedPower == shout) actor->GetActorRuntimeData().selectedPower = nullptr;
			base->actorEffects->RemoveShout(shout);
		}
		f->taughtShouts.erase(it);
		Notify(Note::kTraining, fmt::format("{} forgot the {} shout.", f->name, shout->GetName()));
	}

	void TeachSpell(RE::FormID a_follower, RE::FormID a_spell)
	{
		if (!Config().teachSpells) return;
		auto& r = Roster::Get();
		std::scoped_lock l(r.Mutex());
		auto* f = r.Find(a_follower);
		auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(a_spell);
		if (!f || !spell) return;
		auto* actor = f->Actor();
		if (!actor) return;
		for (auto& row : TeachableSpells(actor)) {
			if (row.spell != a_spell) continue;
			if (!row.allowed) {
				Notify(Note::kTraining, fmt::format("{} can't learn {} yet ({}).", f->name, row.name, row.reason));
				return;
			}
			actor->AddSpell(spell);
			Notify(Note::kTraining, fmt::format("You taught {} {}.", f->name, row.name));
			return;
		}
	}
}
