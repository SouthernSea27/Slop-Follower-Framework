#pragma once

namespace SFF::Conflicts
{
	enum class Severity
	{
		kOK,        // dependency present / compatible
		kInfo,      // works alongside, worth knowing
		kOverlap,   // touches the same features, pick one
		kConflict,  // breaks recruitment or AI
		kMissing    // required dependency missing
	};

	struct Entry
	{
		Severity    severity;
		std::string title;
		std::string detail;
	};

	void Scan();  // kDataLoaded (game thread)
	const std::vector<Entry>& Results();
	std::int32_t CountAtLeast(Severity a_sev);
}
