#pragma once

namespace SFF::HudBars
{
	struct Row
	{
		RE::FormID  id{ 0 };
		std::string name;
		float       health{ 0.0f }, magicka{ 0.0f }, stamina{ 0.0f };  // 0..1
		float       x{ -1.0f }, y{ -1.0f }, w{ -1.0f };                // custom layout (screen fractions), -1 = automatic
		bool        visible{ true };                                   // false: auto-hidden or hidden by hotkey
		std::string extra;                                             // extra lines (salary, resistances, home), '\n'-separated
		int         extraLines{ 0 };
	};

	// Game thread. Queues a UI task that clones the HUD's own health, magicka and
	// stamina bars (whatever hudmenu.swf is installed) once per follower and sets
	// them to these values. An empty list removes all clones.
	void Update(std::vector<Row> a_rows);

	// Where each widget was last drawn, as fractions of the screen (for the layout editor).
	struct Rect
	{
		float x{ 0 }, y{ 0 }, w{ 0 }, h{ 0 };
	};
	bool LastRect(RE::FormID a_id, Rect& a_out);

	// Widget height for a given width, both as screen fractions (keeps the bars' proportions).
	float HeightFor(float a_width, int a_extraLines);
}
