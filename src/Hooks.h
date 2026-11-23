#pragma once

namespace SFF::Hooks
{
	void Install();  // SKSEPluginLoad

	// Start vanilla dialogue with a follower, skipping SFF's activation menu.
	void TalkTo(RE::FormID a_ref);
}
