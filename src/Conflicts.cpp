#include "Conflicts.h"
#include "Forms.h"
#include "Papyrus.h"

#include <Windows.h>  // GetModuleHandleW; after CommonLib (see PCH.h)

namespace SFF::Conflicts
{
	namespace
	{
		std::vector<Entry> g_results;

		struct Known
		{
			const char*                     name;
			std::vector<std::string_view>   plugins;
			std::vector<const wchar_t*>     dlls;
			Severity                        severity;
			const char*                     note;
		};

		// Curated list. Plugin names come from the mods' file lists; record-level
		// detection below catches anything not listed here.
		const std::vector<Known>& KnownMods()
		{
			static const std::vector<Known> k = {
				{ "Extensible Follower Framework (EFF)", { "EFFCore.esm", "EFFDialogue.esp" }, {}, Severity::kConflict,
				  "Full follower framework; both would fight over DialogueFollower recruits." },
				{ "Nether's Follower Framework (NFF)", { "nwsFollowerFramework.esp" }, {}, Severity::kConflict,
				  "Full follower framework with its own recruitment and AI." },
				{ "Amazing Follower Tweaks / iAFT", { "AmazingFollowerTweaks.esp" }, {}, Severity::kConflict,
				  "Replaces the vanilla follower system and dialogue." },
				{ "Ultimate Follower Overhaul (UFO)", { "UFO - Ultimate Follower Overhaul.esp", "UFO.esp" }, {}, Severity::kConflict,
				  "Replaces DialogueFollower scripts and dialogue." },
				{ "Follower Live Package", { "FollowerLivePackage.esp" }, {}, Severity::kConflict,
				  "Full follower framework with its own AI packages." },
				{ "kuertee Simple Multiple Followers", { "kuerteeSimpleMultipleFollowers.ESP", "kuerteeSimpleMultipleFollowers MCM.ESP" }, {}, Severity::kConflict,
				  "Also intercepts DialogueFollower to allow multiple followers." },
				{ "NPC Party (doticu)", { "doticu_npc_party.esp" }, {}, Severity::kConflict,
				  "Full follower/party framework." },
				{ "AFT Managed Follower Boost", { "AFT_ManagedFollowerBoost.esp" }, {}, Severity::kOverlap,
				  "AFT add-on; only useful with AFT." },
				{ "Get Over Here", { "GetOverHere.esp" }, {}, Severity::kOverlap,
				  "Follower teleport/catch-up; SFF already does this (Movement settings)." },
				{ "Followers As Companions", { "FollowerAsCompanion.esp" }, {}, Severity::kOverlap,
				  "Adds its own follow packages; may override SFF's follow behaviour." },
				{ "Follower and Hero Enrichment Project", { "FollowerEnrichmentProject.esp", "FollowerEnrichmentProject_DISTR.esp" }, {}, Severity::kInfo,
				  "Adds perks/abilities to followers; should work alongside SFF." },
				{ "Dynamic Mercenary Fees (JaySerpa)", { "Dynamic Mercenary Fees.esp", "DynamicMercenaryFees.esp" }, {}, Severity::kOK,
				  "Compatible: hire through the vanilla dialogue, SFF adopts the hireling after you pay." },
			};
			return k;
		}

		std::string Lower(std::string_view s)
		{
			std::string o(s);
			std::ranges::transform(o, o.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return o;
		}

		bool IsBenignMaster(std::string_view a_file)
		{
			static const std::unordered_set<std::string> ok = {
				"skyrim.esm", "update.esm", "dawnguard.esm", "hearthfires.esm", "dragonborn.esm",
				"unofficial skyrim special edition patch.esp", "sff.esp"
			};
			return ok.contains(Lower(a_file));
		}

		void CheckRecord(RE::FormID a_id, const char* a_label)
		{
			auto* form = RE::TESForm::LookupByID(a_id);
			if (!form) {
				g_results.push_back({ Severity::kConflict, a_label, fmt::format("Record {:08X} is missing.", a_id) });
				return;
			}
			auto& files = form->sourceFiles;
			if (!files.array) return;
			std::vector<std::string> editors;
			for (std::uint32_t i = 1; i < files.array->size(); ++i) {
				auto* file = (*files.array)[i];
				if (file && !IsBenignMaster(file->GetFilename())) {
					editors.emplace_back(file->GetFilename());
				}
			}
			if (editors.empty()) return;
			std::string list;
			for (auto& e : editors) list += (list.empty() ? "" : ", ") + e;
			g_results.push_back({ Severity::kOverlap, fmt::format("{} is edited", a_label),
				fmt::format("Overridden by: {}. Last one wins ({}).", list, editors.back()) });
		}
	}

	void Scan()
	{
		g_results.clear();
		auto* dh = RE::TESDataHandler::GetSingleton();

		// Dependencies
		const bool smf = GetModuleHandleW(L"SKSEMenuFramework") != nullptr;
		g_results.push_back({ smf ? Severity::kOK : Severity::kMissing, "SKSE Menu Framework",
			smf ? "Loaded." : "Not loaded: the in-game menu is unavailable. Dialogue and hotkeys still work." });

		const bool pu = GetModuleHandleW(L"PapyrusUtil") != nullptr || Papyrus::HasPapyrusUtil();
		g_results.push_back({ pu ? Severity::kOK : Severity::kMissing, "PapyrusUtil",
			pu ? "Loaded (used for follow/wait AI packages)." : "Not found: followers will not follow you. Install PapyrusUtil SE/AE." });

		const bool esp = Forms::Get().pluginLoaded;
		g_results.push_back({ esp ? Severity::kOK : Severity::kMissing, "SFF.esp",
			esp ? "Loaded." : "Not enabled: no SFF dialogue, summon power or follower faction." });

		// Known mods
		std::unordered_set<std::string> knownLower;
		for (auto& k : KnownMods()) {
			std::string found;
			for (auto p : k.plugins) {
				knownLower.insert(Lower(p));
				if (dh && dh->LookupModByName(p)) found = p;
			}
			for (auto* d : k.dlls) {
				if (GetModuleHandleW(d)) found = "SKSE plugin";
			}
			if (!found.empty()) {
				g_results.push_back({ k.severity, k.name, fmt::format("{} ({})", k.note, found) });
			}
		}

		// Vanilla follower records other plugins edit
		using namespace Forms::Vanilla;
		CheckRecord(DialogueFollower, "DialogueFollower quest");
		CheckRecord(DialogueFollowerFollowTopic, "Follower 'Follow me' topic");
		CheckRecord(DialogueFollowerWaitTopic, "Follower 'Wait' topic");
		CheckRecord(DialogueFollowerDismissTopic, "Follower 'Part ways' topic");
		CheckRecord(DialogueFollowerTradeTopic, "Follower 'Trade' topic");
		CheckRecord(CurrentFollowerFaction, "CurrentFollowerFaction");
		CheckRecord(PotentialFollowerFaction, "PotentialFollowerFaction");
		CheckRecord(PlayerFollowerCount, "PlayerFollowerCount global");
		CheckRecord(PlayerFollowerPackage, "PlayerFollowerPackage (follow AI)");
		CheckRecord(FollowerPackageTemplate, "FollowerPackageTemplate");
		CheckRecord(SandboxCurrentLocation1024, "Wait sandbox package");

		// Unknown plugins that look follower-related
		if (dh) {
			for (auto* file : dh->files) {
				if (!file) continue;
				const auto lower = Lower(file->GetFilename());
				if (knownLower.contains(lower) || lower == "sff.esp") continue;
				if (lower.find("follower") != std::string::npos && (lower.find("framework") != std::string::npos ||
					lower.find("tweak") != std::string::npos || lower.find("multiple") != std::string::npos)) {
					g_results.push_back({ Severity::kInfo, std::string(file->GetFilename()),
						"Looks like a follower system mod; check it doesn't also manage recruitment." });
				}
			}
		}

		std::ranges::stable_sort(g_results, [](const Entry& a, const Entry& b) {
			auto rank = [](Severity s) {
				switch (s) {
				case Severity::kMissing:  return 0;
				case Severity::kConflict: return 1;
				case Severity::kOverlap:  return 2;
				case Severity::kInfo:     return 3;
				default:                  return 4;
				}
			};
			return rank(a.severity) < rank(b.severity);
		});
		logger::info("Conflict scan: {} entries", g_results.size());
		for (auto& e : g_results) {
			logger::info("  [{}] {}: {}", static_cast<int>(e.severity), e.title, e.detail);
		}
	}

	const std::vector<Entry>& Results() { return g_results; }

	std::int32_t CountAtLeast(Severity a_sev)
	{
		std::int32_t n = 0;
		for (auto& e : g_results) {
			if (e.severity >= a_sev) ++n;
		}
		return n;
	}
}
