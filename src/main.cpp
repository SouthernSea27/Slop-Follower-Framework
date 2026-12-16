#include "Config.h"
#include "Conflicts.h"
#include "Events.h"
#include "Forms.h"
#include "Hooks.h"
#include "Protection.h"
#include "Storage.h"
#include "Roster.h"
#include "UI.h"
#include "Uniform.h"

namespace
{
	constexpr std::uint32_t kSerializationID = 'SFFW';
	constexpr std::uint32_t kRosterRecord = 'ROST';
	constexpr std::uint32_t kRosterVersion = 10;
	constexpr std::uint32_t kStorageRecord = 'CHST';
	constexpr std::uint32_t kUniformRecord = 'UNIF';

	std::atomic<bool> g_inGame{ false };

	void InitLog()
	{
		auto dir = SKSE::log::log_directory();
		if (!dir) return;
		auto path = *dir / "SFF.log";
		auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path.string(), true);
		auto log = std::make_shared<spdlog::logger>("SFF", std::move(sink));
		log->set_level(spdlog::level::info);
		log->flush_on(spdlog::level::info);
		spdlog::set_default_logger(std::move(log));
		spdlog::set_pattern("[%H:%M:%S] [%l] %v");
	}

	void StartTicker()
	{
		static std::once_flag once;
		std::call_once(once, []() {
			std::thread([]() {
				int n = 0;
				while (true) {
					std::this_thread::sleep_for(100ms);
					if (!g_inGame) continue;
					const bool full = ++n >= 10;
					if (full) n = 0;
					SKSE::GetTaskInterface()->AddTask([full]() {
						SFF::UI::UpdateHud();
						if (full) SFF::Roster::Get().Update();
					});
				}
			}).detach();
		});
	}

	void OnGameReady()
	{
		auto& f = SFF::Forms::Get();
		if (f.dialogueQuest && !f.dialogueQuest->IsRunning()) {
			f.dialogueQuest->Start();
		}
		SFF::Config().ApplyToGame();
		SFF::Roster::Get().ReapplyAll();
		g_inGame = true;
	}

	void OnMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		switch (a_msg->type) {
		case SKSE::MessagingInterface::kDataLoaded:
			SFF::Forms::Load();
			SFF::Config().Load();
			SFF::Events::Register();
			SFF::Conflicts::Scan();
			SFF::UI::Register();
			StartTicker();
			break;
		case SKSE::MessagingInterface::kPreLoadGame:
			g_inGame = false;
			break;
		case SKSE::MessagingInterface::kPostLoadGame:
		case SKSE::MessagingInterface::kNewGame:
			OnGameReady();
			break;
		default:
			break;
		}
	}

	void OnSave(SKSE::SerializationInterface* a_intfc)
	{
		if (a_intfc->OpenRecord(kRosterRecord, kRosterVersion)) {
			SFF::Roster::Get().Save(a_intfc);
		}
		if (a_intfc->OpenRecord(kUniformRecord, 2)) {
			SFF::Uniform::Save(a_intfc);
		}
		if (a_intfc->OpenRecord(kStorageRecord, 1)) {
			SFF::Storage::Save(a_intfc);
		}
	}

	void OnLoad(SKSE::SerializationInterface* a_intfc)
	{
		std::uint32_t type, version, length;
		while (a_intfc->GetNextRecordInfo(type, version, length)) {
			if (type == kRosterRecord) {
				SFF::Roster::Get().Load(a_intfc, version, length);
			} else if (type == kUniformRecord) {
				SFF::Uniform::Load(a_intfc, version);
			} else if (type == kStorageRecord) {
				SFF::Storage::Load(a_intfc, version);
			}
		}
	}

	void OnRevert(SKSE::SerializationInterface*)
	{
		SFF::Roster::Get().Revert();
		SFF::Events::ResetCellTracking();
		SFF::Uniform::Revert();
		SFF::Storage::Revert();
	}
}

#ifdef SFF_RUNTIME17
inline constexpr auto kSFFStructCompat = SKSE::StructCompatibility::Dependent;  // uses engine structs; Address Library V5
// Built against the post-1.6.629 struct layouts; without this flag SKSE treats the plugin as
// pre-629 only and refuses to load it on 1.6.629 and later.
inline constexpr SKSE::PluginDeclaration::RuntimeCompatibility kSFFRuntimeCompat{ SKSE::VersionIndependence::AddressLibrary, true };
#else
inline constexpr auto kSFFStructCompat = SKSE::StructCompatibility::Independent;
inline constexpr auto kSFFRuntimeCompat = SKSE::VersionIndependence::AddressLibrary;
#endif

SKSEPluginInfo(
	.Version = { SFF_VERSION_MAJOR, SFF_VERSION_MINOR, SFF_VERSION_PATCH, 0 },
	.Name = "SFF"sv,
	.StructCompatibility = kSFFStructCompat,
	.RuntimeCompatibility = kSFFRuntimeCompat);

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
	InitLog();
	SKSE::Init(a_skse);
	logger::info("Slop Follower Framework {} loading", SFF_VERSION_STRING);
	SFF::Hooks::Install();
	SFF::Protection::Install();

	SKSE::GetMessagingInterface()->RegisterListener(OnMessage);

	auto* ser = SKSE::GetSerializationInterface();
	ser->SetUniqueID(kSerializationID);
	ser->SetSaveCallback(OnSave);
	ser->SetLoadCallback(OnLoad);
	ser->SetRevertCallback(OnRevert);
	return true;
}
