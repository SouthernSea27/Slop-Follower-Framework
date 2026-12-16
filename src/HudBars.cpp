#include "HudBars.h"
#include "Config.h"

// Follower bars made from the HUD's own meters.
//
// Instance names come from the vanilla hudmenu.swf (as reconstructed by the SkyUI
// team, github.com/Mardoxx/skyrimui): _root.HUDMovieBaseInstance holds Health
// (HealthMeter_mc.HealthLeft), Magica (MagickaMeter_mc) and Stamina (StaminaMeter_mc).
// Each meter clip has "Empty" and "Full" frame labels and its fill is chosen with
// gotoAndStop, exactly like Components.Meter does. The outer clips fade in and out
// on their timeline; frame "Pause" is the fully shown frame.

namespace SFF::HudBars
{
	namespace
	{
		struct Kind
		{
			const char* source;   // clip on HUDMovieBaseInstance to duplicate
			const char* meter[2]; // path from that clip to its meter clip
			char        tag;
		};
		constexpr Kind kKinds[] = {
			{ "Health", { "HealthMeter_mc", "HealthLeft" }, 'H' },
			{ "Magica", { "MagickaMeter_mc", nullptr }, 'M' },
			{ "Stamina", { "StaminaMeter_mc", nullptr }, 'S' },
		};

		struct ClipInfo
		{
			double empty{ 0 }, full{ 0 };
			double ox{ 0 }, oy{ 0 }, w{ 1 }, h{ 1 };  // bounds at 100% scale, relative to the clip's position
		};
		std::unordered_map<std::string, ClipInfo> g_info;  // UI thread only
		std::unordered_set<RE::FormID>             g_shown;
		std::unordered_map<RE::FormID, int>        g_slot;  // fixed depth slot per follower (UI thread)
		int                                        g_nextSlot{ 0 };

		constexpr double kNameH = 20.0, kGap = 2.0, kPad = 6.0, kBlockGap = 8.0, kLineH = 16.0;
		constexpr int    kDepthBase = 31000, kDepthStride = 8;

		// Shared with the layout editor (render thread).
		std::mutex                                 g_geoLock;
		std::unordered_map<RE::FormID, Rect>       g_rects;
		double                                     g_barsK{ 0.0 };     // sum of bar height/width ratios
		double                                     g_rectW{ 1280.0 }, g_rectH{ 720.0 };

		int Depth(RE::FormID a_id, int a_k)
		{
			auto it = g_slot.find(a_id);
			if (it == g_slot.end()) it = g_slot.emplace(a_id, g_nextSlot++).first;
			return kDepthBase + it->second * kDepthStride + a_k;
		}

		std::string ClipName(char a_tag, RE::FormID a_id) { return fmt::format("sff{}{:08X}", a_tag, a_id); }

		double Num(const RE::GFxValue& a_obj, const char* a_member, double a_default = 0.0)
		{
			RE::GFxValue v;
			return a_obj.GetMember(a_member, &v) && v.IsNumber() ? v.GetNumber() : a_default;
		}

		bool Meter(RE::GFxValue& a_clip, const Kind& a_kind, RE::GFxValue& a_out)
		{
			RE::GFxValue cur = a_clip;
			for (auto* part : a_kind.meter) {
				if (!part) break;
				RE::GFxValue next;
				if (!cur.GetMember(part, &next) || !next.IsDisplayObject()) return false;
				cur = next;
			}
			a_out = cur;
			return true;
		}

		// The HUD bars carry more than the meter: flash/blink effects and, with Survival
		// Mode, penalty overlays that animate on their own. In a copy nothing drives
		// them, so they loop. Stop every timeline and hide those overlays.
		bool IsOverlay(std::string_view a_name)
		{
			std::string n(a_name);
			std::ranges::transform(n, n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			for (auto key : { "penalty"sv, "flash"sv, "blink"sv, "survival"sv, "warning"sv }) {
				if (n.find(key) != std::string::npos) return true;
			}
			return false;
		}

		void Settle(RE::GFxValue& a_clip, int a_depth, std::vector<std::string>* a_log, const std::string& a_path)
		{
			std::vector<std::pair<std::string, RE::GFxValue>> kids;
			a_clip.VisitMembers([&](const char* a_name, const RE::GFxValue& a_val) {
				if (a_name && a_name[0] != '_' && a_val.IsDisplayObject()) kids.emplace_back(a_name, a_val);
			});
			for (auto& [name, kid] : kids) {
				const auto path = a_path + "." + name;
				const bool overlay = IsOverlay(name);
				if (a_log) a_log->push_back(overlay ? path + " (hidden)" : path);
				if (overlay) {
					kid.SetMember("_visible", RE::GFxValue(false));
					continue;
				}
				kid.Invoke("stop");
				if (a_depth < 4) Settle(kid, a_depth + 1, a_log, path);
			}
		}

		void Remove(RE::GFxValue& a_base, RE::FormID a_id)
		{
			for (auto& k : kKinds) {
				const auto name = ClipName(k.tag, a_id);
				RE::GFxValue clip;
				if (a_base.GetMember(name.c_str(), &clip) && clip.IsDisplayObject()) clip.Invoke("removeMovieClip");
				g_info.erase(name);
			}
			const auto tname = ClipName('N', a_id);
			RE::GFxValue tf;
			if (a_base.GetMember(tname.c_str(), &tf) && tf.IsDisplayObject()) tf.Invoke("removeTextField");
			const auto xname = ClipName('X', a_id);
			RE::GFxValue xf;
			if (a_base.GetMember(xname.c_str(), &xf) && xf.IsDisplayObject()) xf.Invoke("removeTextField");
			const auto bname = ClipName('B', a_id);
			RE::GFxValue bg;
			if (a_base.GetMember(bname.c_str(), &bg) && bg.IsDisplayObject()) bg.Invoke("removeMovieClip");
			std::scoped_lock l(g_geoLock);
			g_rects.erase(a_id);
		}

		bool Background(RE::GFxValue& a_base, RE::FormID a_id, RE::GFxValue& a_bg)
		{
			const auto name = ClipName('B', a_id);
			if (a_base.GetMember(name.c_str(), &a_bg) && a_bg.IsDisplayObject()) return true;
			a_base.Invoke("createEmptyMovieClip", nullptr, std::array<RE::GFxValue, 2>{ RE::GFxValue(name.c_str()), RE::GFxValue(static_cast<double>(Depth(a_id, 0))) });
			return a_base.GetMember(name.c_str(), &a_bg) && a_bg.IsDisplayObject();
		}

		void DrawBackground(RE::GFxValue& a_bg, double a_w, double a_h, double a_opacity)
		{
			a_bg.Invoke("clear");
			if (a_opacity <= 0.0) return;
			a_bg.Invoke("beginFill", nullptr, std::array<RE::GFxValue, 2>{ RE::GFxValue(0.0), RE::GFxValue(a_opacity * 100.0) });
			a_bg.Invoke("moveTo", nullptr, std::array<RE::GFxValue, 2>{ RE::GFxValue(0.0), RE::GFxValue(0.0) });
			a_bg.Invoke("lineTo", nullptr, std::array<RE::GFxValue, 2>{ RE::GFxValue(a_w), RE::GFxValue(0.0) });
			a_bg.Invoke("lineTo", nullptr, std::array<RE::GFxValue, 2>{ RE::GFxValue(a_w), RE::GFxValue(a_h) });
			a_bg.Invoke("lineTo", nullptr, std::array<RE::GFxValue, 2>{ RE::GFxValue(0.0), RE::GFxValue(a_h) });
			a_bg.Invoke("lineTo", nullptr, std::array<RE::GFxValue, 2>{ RE::GFxValue(0.0), RE::GFxValue(0.0) });
			a_bg.Invoke("endFill");
		}

		// Returns the clone, creating it (and measuring it) if it doesn't exist yet.
		bool Clone(RE::GFxValue& a_base, const Kind& a_kind, RE::FormID a_id, RE::GFxValue& a_clip, ClipInfo*& a_info)
		{
			const auto name = ClipName(a_kind.tag, a_id);
			if (a_base.GetMember(name.c_str(), &a_clip) && a_clip.IsDisplayObject() && g_info.contains(name)) {
				a_info = &g_info[name];
				return true;
			}
			RE::GFxValue src;
			if (!a_base.GetMember(a_kind.source, &src) || !src.IsDisplayObject()) return false;
			const int k = a_kind.tag == 'H' ? 1 : a_kind.tag == 'M' ? 2 : 3;
			const std::array<RE::GFxValue, 2> args{ RE::GFxValue(name.c_str()), RE::GFxValue(static_cast<double>(Depth(a_id, k))) };
			src.Invoke("duplicateMovieClip", nullptr, args);
			if (!a_base.GetMember(name.c_str(), &a_clip) || !a_clip.IsDisplayObject()) {
				logger::warn("HUD bars: could not duplicate {}", a_kind.source);
				return false;
			}
			// Show it statically at its fully faded-in frame.
			a_clip.Invoke("gotoAndStop", std::array<RE::GFxValue, 1>{ RE::GFxValue(40.0) });
			a_clip.Invoke("gotoAndStop", std::array<RE::GFxValue, 1>{ RE::GFxValue("Pause") });
			a_clip.SetMember("_xscale", RE::GFxValue(100.0));
			a_clip.SetMember("_yscale", RE::GFxValue(100.0));
			a_clip.SetMember("_alpha", RE::GFxValue(100.0));

			ClipInfo info;
			RE::GFxValue meter;
			if (Meter(a_clip, a_kind, meter)) {
				meter.Invoke("gotoAndStop", std::array<RE::GFxValue, 1>{ RE::GFxValue("Empty") });
				info.empty = Num(meter, "_currentframe", 1.0);
				meter.Invoke("gotoAndStop", std::array<RE::GFxValue, 1>{ RE::GFxValue("Full") });
				info.full = Num(meter, "_currentframe", 100.0);
			}
			RE::GFxValue bounds;
			a_clip.Invoke("getBounds", &bounds, std::array<RE::GFxValue, 1>{ a_base });
			const double x = Num(a_clip, "_x"), y = Num(a_clip, "_y");
			if (bounds.IsObject()) {
				info.ox = Num(bounds, "xMin") - x;
				info.oy = Num(bounds, "yMin") - y;
				info.w = std::max(1.0, Num(bounds, "xMax") - Num(bounds, "xMin"));
				info.h = std::max(1.0, Num(bounds, "yMax") - Num(bounds, "yMin"));
			}
			std::vector<std::string> parts;
			Settle(a_clip, 0, &parts, a_kind.source);
			std::string partList;
			for (auto& p : parts) partList += (partList.empty() ? "" : ", ") + p;
			logger::info("HUD bars: cloned {} as {} (frames {}-{}, {}x{}); parts: {}", a_kind.source, name, info.empty, info.full, info.w, info.h,
				partList.empty() ? std::string("none") : partList);
			a_info = &(g_info[name] = info);
			return true;
		}

		bool TextField(RE::GFxMovieView* a_movie, RE::GFxValue& a_base, RE::FormID a_id, char a_tag, int a_k, double a_size, RE::GFxValue& a_tf)
		{
			const auto name = ClipName(a_tag, a_id);
			if (a_base.GetMember(name.c_str(), &a_tf) && a_tf.IsDisplayObject()) return true;
			const std::array<RE::GFxValue, 6> args{ RE::GFxValue(name.c_str()), RE::GFxValue(static_cast<double>(Depth(a_id, a_k))),
				RE::GFxValue(0.0), RE::GFxValue(0.0), RE::GFxValue(400.0), RE::GFxValue(24.0) };
			a_base.Invoke("createTextField", nullptr, args);
			if (!a_base.GetMember(name.c_str(), &a_tf) || !a_tf.IsDisplayObject()) return false;
			RE::GFxValue fmtObj;
			a_movie->CreateObject(&fmtObj, "TextFormat");
			fmtObj.SetMember("font", RE::GFxValue("$EverywhereMediumFont"));
			fmtObj.SetMember("size", RE::GFxValue(a_size));
			fmtObj.SetMember("color", RE::GFxValue(static_cast<double>(0xFFFFFF)));
			a_tf.Invoke("setNewTextFormat", nullptr, std::array<RE::GFxValue, 1>{ fmtObj });
			a_tf.SetMember("embedFonts", RE::GFxValue(true));
			a_tf.SetMember("selectable", RE::GFxValue(false));
			a_tf.SetMember("multiline", RE::GFxValue(true));
			a_tf.SetMember("autoSize", RE::GFxValue("left"));
			return true;
		}

		// Global (stage) point -> HUDMovieBaseInstance coordinates.
		void ToLocal(RE::GFxMovieView* a_movie, RE::GFxValue& a_base, double& a_x, double& a_y)
		{
			RE::GFxValue pt;
			a_movie->CreateObject(&pt);
			pt.SetMember("x", RE::GFxValue(a_x));
			pt.SetMember("y", RE::GFxValue(a_y));
			a_base.Invoke("globalToLocal", nullptr, std::array<RE::GFxValue, 1>{ pt });
			a_x = Num(pt, "x", a_x);
			a_y = Num(pt, "y", a_y);
		}

		void Apply(const std::vector<Row>& a_rows)
		{
			auto* ui = RE::UI::GetSingleton();
			auto hud = ui ? ui->GetMenu<RE::HUDMenu>() : nullptr;
			if (!hud || !hud->uiMovie) return;
			auto* movie = hud->uiMovie.get();
			RE::GFxValue base;
			if (!movie->GetVariable(&base, "_root.HUDMovieBaseInstance") || !base.IsDisplayObject()) return;

			// Drop clones of followers that are gone.
			std::unordered_set<RE::FormID> now;
			for (auto& r : a_rows) now.insert(r.id);
			for (auto it = g_shown.begin(); it != g_shown.end();) {
				if (!now.contains(*it)) {
					Remove(base, *it);
					it = g_shown.erase(it);
				} else {
					++it;
				}
			}
			if (a_rows.empty()) return;

			// Follow the HUD's own visibility (hidden in dialogue, menus, etc.).
			bool visible = true;
			RE::GFxValue health, vis;
			if (base.GetMember("Health", &health) && health.GetMember("_visible", &vis) && vis.IsBool()) visible = vis.GetBool();

			const auto& cfg = Config();
			const auto rect = movie->GetVisibleFrameRect();
			const double rw = std::max(1.0f, rect.right - rect.left), rh = std::max(1.0f, rect.bottom - rect.top);

			// First pass: make sure clones exist.
			struct Built
			{
				const Row*   row;
				RE::GFxValue clip[3];
				ClipInfo*    info[3]{};
				RE::GFxValue name, bg, extra;
				bool         ok{ false };
			};
			std::vector<Built> built;
			double barsK = 0.0;
			for (auto& r : a_rows) {
				Built b;
				b.row = &r;
				b.ok = Background(base, r.id, b.bg) && TextField(movie, base, r.id, 'N', 4, 16.0, b.name) && TextField(movie, base, r.id, 'X', 5, 13.0, b.extra);
				for (int k = 0; k < 3; ++k) b.ok = Clone(base, kKinds[k], r.id, b.clip[k], b.info[k]) && b.ok;
				if (b.ok) {
					g_shown.insert(r.id);
					if (barsK == 0.0) {
						for (int k = 0; k < 3; ++k) barsK += b.info[k]->h / b.info[k]->w;
					}
				}
				built.push_back(std::move(b));
			}
			if (barsK <= 0.0) return;
			auto blockHeight = [barsK](double a_barW, int a_lines) { return kNameH + a_barW * barsK + 3.0 * kGap + (a_lines > 0 ? kGap + a_lines * kLineH : 0.0); };
			{
				std::scoped_lock l(g_geoLock);
				g_barsK = barsK;
				g_rectW = rw;
				g_rectH = rh;
			}

			// First compute all custom-placed rects so auto-placed widgets never land on top of them.
			struct Box
			{
				double x{ 0 }, y{ 0 }, w{ 0 }, h{ 0 };
			};
			auto overlaps = [](const Box& a, const Box& b) {
				constexpr double eps = 1.0;
				return a.x < b.x + b.w - eps && a.x + a.w > b.x + eps &&
				       a.y < b.y + b.h - eps && a.y + a.h > b.y + eps;
			};
			auto inBounds = [&](const Box& box) {
				return box.x >= rect.left - 1.0 && box.x + box.w <= rect.right + 1.0 &&
				       box.y >= rect.top - 1.0 && box.y + box.h <= rect.bottom + 1.0;
			};

			std::vector<Box> placed;
			std::vector<Box> custom;
			struct Layout
			{
				double gx{ 0 }, gy{ 0 }, barW{ 0 };
				bool   ready{ false };
			};
			std::vector<Layout> layouts(built.size());
			for (std::size_t i = 0; i < built.size(); ++i) {
				auto& b = built[i];
				if (!b.ok || b.row->x < 0.0f) continue;
				const double gx = rect.left + b.row->x * rw;
				const double gy = rect.top + b.row->y * rh;
				const double barW = std::max(40.0, b.row->w * rw - 2.0 * kPad);
				const double wW = barW + 2.0 * kPad;
				const double wH = blockHeight(barW, b.row->extraLines) + 2.0 * kPad;
				layouts[i] = { gx, gy, barW, true };
				placed.push_back({ gx, gy, wW, wH });
				custom.push_back({ gx, gy, wW, wH });
			}

			// Detect if the user arranged their custom widgets in a horizontal row vs vertical column.
			bool customHoriz = false;
			if (custom.size() >= 2) {
				double minX = custom[0].x, maxX = custom[0].x;
				double minY = custom[0].y, maxY = custom[0].y;
				for (auto& c : custom) {
					minX = std::min(minX, c.x); maxX = std::max(maxX, c.x);
					minY = std::min(minY, c.y); maxY = std::max(maxY, c.y);
				}
				customHoriz = (maxX - minX) > (maxY - minY);
			}

			const bool right = cfg.hudCorner == 1 || cfg.hudCorner == 3, bottom = cfg.hudCorner >= 2;
			const double defaultAutoW = cfg.hudBarWidth;
			// New widgets copy the width of the widget they continue from (rightmost for a row, lowest for a column).
			double customBarW = defaultAutoW;
			if (!custom.empty()) {
				const auto& from = customHoriz
					? *std::ranges::max_element(custom, {}, [](const Box& x) { return x.x + x.w; })
					: *std::ranges::max_element(custom, {}, [](const Box& x) { return x.y + x.h; });
				customBarW = std::max(40.0, from.w - 2.0 * kPad);
			}

			auto isFree = [&](const Box& cand) {
				if (!inBounds(cand)) return false;
				for (auto& p : placed) {
					if (overlaps(cand, p)) return false;
				}
				return true;
			};

			auto findCornerSlot = [&](double a_w, double a_h) -> Box {
				const double startX = right ? rect.right - cfg.hudOffsetX - a_w : rect.left + cfg.hudOffsetX;
				const double startY = bottom ? rect.bottom - cfg.hudOffsetY - a_h : rect.top + cfg.hudOffsetY;
				const double stepX = right ? -(a_w + kBlockGap) : (a_w + kBlockGap);
				const double stepY = bottom ? -(a_h + kBlockGap) : (a_h + kBlockGap);
				for (int col = 0; col < 12; ++col) {
					const double cx = startX + col * stepX;
					if (cx < rect.left - 1.0 || cx + a_w > rect.right + 1.0) break;
					for (int row = 0; row < 24; ++row) {
						const double cy = startY + row * stepY;
						if (cy < rect.top - 1.0 || cy + a_h > rect.bottom + 1.0) break;
						Box cand{ cx, cy, a_w, a_h };
						if (isFree(cand)) return cand;
					}
				}
				return Box{ startX, startY, a_w, a_h };
			};

			// No widget placed by hand: stack in the chosen corner exactly as before (roster order, top to bottom).
			if (custom.empty()) {
				double autoTotal = 0.0;
				for (auto& b : built) {
					if (b.ok) autoTotal += blockHeight(defaultAutoW, b.row->extraLines) + 2.0 * kPad + kBlockGap;
				}
				const double autoX = right ? rect.right - cfg.hudOffsetX - (defaultAutoW + 2.0 * kPad) : rect.left + cfg.hudOffsetX;
				double autoY = bottom ? rect.bottom - cfg.hudOffsetY - autoTotal : rect.top + cfg.hudOffsetY;
				for (std::size_t i = 0; i < built.size(); ++i) {
					auto& b = built[i];
					if (!b.ok) continue;
					layouts[i] = { autoX, autoY, defaultAutoW, true };
					autoY += blockHeight(defaultAutoW, b.row->extraLines) + 2.0 * kPad + kBlockGap;
				}
			}

			// Followers without a custom layout continue the hand-placed layout in the next free spot.
			// If no free on-screen spot is found they fall back to the corner and may overlap.
			for (std::size_t i = 0; i < built.size(); ++i) {
				auto& b = built[i];
				if (!b.ok || layouts[i].ready) continue;
				const double barW = custom.empty() ? defaultAutoW : customBarW;
				const double wW = barW + 2.0 * kPad;
				const double wH = blockHeight(barW, b.row->extraLines) + 2.0 * kPad;
				Box chosen{};
				bool found = false;

				if (!custom.empty()) {
					if (customHoriz) {
						// Continue the user's horizontal row to the right (or left if near right edge).
						auto anchor = *std::ranges::max_element(custom, {}, [](const Box& x) { return x.x + x.w; });
						const double stepX = wW + kBlockGap;
						const double rowDir = (anchor.y + anchor.h * 0.5 > rect.top + rh * 0.5) ? -1.0 : 1.0;
						for (int r = 0; r < 6 && !found; ++r) {
							const double cy = anchor.y + r * rowDir * (wH + kBlockGap);
							const double baseX = (r == 0) ? (anchor.x + anchor.w + kBlockGap) : custom.front().x;
							for (int c = 0; c < 12 && !found; ++c) {
								Box cand{ baseX + c * stepX, cy, wW, wH };
								if (isFree(cand)) { chosen = cand; found = true; }
							}
						}
					} else {
						// Continue the user's vertical stack below the lowest custom widget (or above if bottom-anchored).
						const auto lowest = *std::ranges::max_element(custom, {}, [](const Box& x) { return x.y + x.h; });
						const auto highest = *std::ranges::min_element(custom, {}, [](const Box& x) { return x.y; });
						const bool growUp = bottom && (lowest.y + lowest.h + kBlockGap + wH > rect.bottom - 10.0);
						const double colDir = (lowest.x + lowest.w * 0.5 > rect.left + rw * 0.5) ? -1.0 : 1.0;
						const double stepY = growUp ? -(wH + kBlockGap) : (wH + kBlockGap);
						for (int col = 0; col < 8 && !found; ++col) {
							const double cx = (growUp ? highest.x : lowest.x) + col * colDir * (wW + kBlockGap);
							const double baseY = (col == 0)
								? (growUp ? (highest.y - kBlockGap - wH) : (lowest.y + lowest.h + kBlockGap))
								: (growUp ? (lowest.y + lowest.h - wH) : highest.y);
							for (int row = 0; row < 20 && !found; ++row) {
								Box cand{ cx, baseY + row * stepY, wW, wH };
								if (isFree(cand)) { chosen = cand; found = true; }
							}
						}
					}
				}
				if (!found) {
					chosen = findCornerSlot(wW, wH);
				}
				layouts[i] = { chosen.x, chosen.y, barW, true };
				placed.push_back(chosen);
			}

			for (std::size_t i = 0; i < built.size(); ++i) {
				auto& b = built[i];
				if (!b.ok || !layouts[i].ready) continue;
				const double gx = layouts[i].gx, gy = layouts[i].gy, barW = layouts[i].barW;
				const double wW = barW + 2.0 * kPad, wH = blockHeight(barW, b.row->extraLines) + 2.0 * kPad;
				const bool show = visible && b.row->visible;
				{
					std::scoped_lock l(g_geoLock);
					g_rects[b.row->id] = Rect{ static_cast<float>((gx - rect.left) / rw), static_cast<float>((gy - rect.top) / rh),
						static_cast<float>(wW / rw), static_cast<float>(wH / rh) };
				}

				double x = gx, y = gy;
				ToLocal(movie, base, x, y);
				b.bg.SetMember("_x", RE::GFxValue(x));
				b.bg.SetMember("_y", RE::GFxValue(y));
				b.bg.SetMember("_visible", RE::GFxValue(show));
				DrawBackground(b.bg, wW, wH, cfg.hudBgOpacity);

				x += kPad;
				y += kPad;
				b.name.SetText(b.row->name.c_str());
				b.name.SetMember("_x", RE::GFxValue(x));
				b.name.SetMember("_y", RE::GFxValue(y));
				b.name.SetMember("_visible", RE::GFxValue(show));
				double cy = y + kNameH;
				const float values[3] = { b.row->health, b.row->magicka, b.row->stamina };
				for (int k = 0; k < 3; ++k) {
					auto& c = b.clip[k];
					const auto& in = *b.info[k];
					const double s = barW / in.w;
					c.SetMember("_xscale", RE::GFxValue(s * 100.0));
					c.SetMember("_yscale", RE::GFxValue(s * 100.0));
					c.SetMember("_x", RE::GFxValue(x - in.ox * s));
					c.SetMember("_y", RE::GFxValue(cy - in.oy * s));
					c.SetMember("_visible", RE::GFxValue(show));
					c.SetMember("_alpha", RE::GFxValue(100.0));
					RE::GFxValue meter;
					if (Meter(c, kKinds[k], meter)) {
						const double pct = std::clamp(static_cast<double>(values[k]), 0.0, 1.0);
						const double frame = std::floor(in.empty + (in.full - in.empty) * pct);
						meter.Invoke("gotoAndStop", std::array<RE::GFxValue, 1>{ RE::GFxValue(frame) });
					}
					Settle(c, 0, nullptr, {});  // a new meter frame can restart child timelines
					cy += in.h * s + kGap;
				}
				b.extra.SetText(b.row->extra.c_str());
				b.extra.SetMember("_x", RE::GFxValue(x));
				b.extra.SetMember("_y", RE::GFxValue(cy));
				b.extra.SetMember("_visible", RE::GFxValue(show && b.row->extraLines > 0));
			}
		}
	}

	bool LastRect(RE::FormID a_id, Rect& a_out)
	{
		std::scoped_lock l(g_geoLock);
		auto it = g_rects.find(a_id);
		if (it == g_rects.end()) return false;
		a_out = it->second;
		return true;
	}

	float HeightFor(float a_width, int a_extraLines)
	{
		std::scoped_lock l(g_geoLock);
		if (g_barsK <= 0.0) return a_width * 0.4f;
		const double barW = std::max(40.0, a_width * g_rectW - 2.0 * kPad);
		const double h = kNameH + barW * g_barsK + 3.0 * kGap + (a_extraLines > 0 ? kGap + a_extraLines * kLineH : 0.0) + 2.0 * kPad;
		return static_cast<float>(h / g_rectH);
	}

	void Update(std::vector<Row> a_rows)
	{
		SKSE::GetTaskInterface()->AddUITask([rows = std::move(a_rows)]() { Apply(rows); });
	}
}
