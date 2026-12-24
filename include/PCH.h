#pragma once

// CommonLib must come before anything that pulls in <Windows.h>.
#include "RE/Skyrim.h"
#include "SKSE/SKSE.h"

#include <spdlog/sinks/basic_file_sink.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <shared_mutex>
#include <unordered_set>
#include <vector>

namespace logger = SKSE::log;
using namespace std::literals;

#if defined(SFF_RUNTIME17) || defined(SFF_VR)
namespace RE
{
	// The 16.10 library dropped DebugNotification; it was a thin wrapper over this call.
	inline void DebugNotification(const char* a_msg, const char* a_sound = nullptr, bool a_cancelIfQueued = true)
	{
		SendHUDMessage::ShowHUDMessage(a_msg, a_sound, a_cancelIfQueued);
	}
}
#endif

#if !defined(SFF_RUNTIME17) && !defined(SFF_VR)  // NG runtimes already declare this event.
namespace RE
{
	// Not declared in this CommonLibSSE-NG revision; layout matches the engine event.
	struct TESTopicInfoEvent
	{
		enum class TopicInfoEventType : std::uint32_t
		{
			kTopicBegin = 0,
			kTopicEnd = 1
		};

		NiPointer<TESObjectREFR> speakerRef;       // 00
		void*                    unk08;            // 08
		FormID                   topicInfoFormID;  // 10
		TopicInfoEventType       type;             // 14
		std::uint16_t            unk18;            // 18
	};
}
#endif
