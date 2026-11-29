#pragma once

namespace SFF::UI
{
	void Register();                  // kDataLoaded
	void UpdateHud();                 // game thread, ~10x a second
	void ToggleHud();                 // hotkey: show/hide the follower HUD bars
	void Toggle();
	void OpenFor(RE::FormID a_ref);   // open the window with this follower selected
	bool IsOpen();
	void OpenPicker();
	void OpenUniform();
	void OpenSell(RE::FormID a_ref);  // sell loot window (optional feature)
	void OpenSupplies(RE::FormID a_ref);  // Hearthfire supply run window (optional cheat)
	void OpenQuickMenu(RE::FormID a_ref);  // EFF-style per-follower menu on activation
	bool HasQuickMenu();               // party uniform window
	bool IsBinding();                 // a hotkey capture is in progress                // summon picker (falls back to summon all)
}
