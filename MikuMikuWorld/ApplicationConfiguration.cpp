#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>

#include "ApplicationConfiguration.h"
#include "IO.h"
#include "JsonIO.h"

using namespace nlohmann;

namespace MikuMikuWorld
{
	ApplicationConfiguration config{};
	constexpr const char *const CONFIG_VERSION{"2.0.0"};

	static std::string toHex(const Color& color)
	{
		auto channel = [](float value) { return static_cast<int>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f)); };
		char buf[8];
		std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", channel(color.r), channel(color.g), channel(color.b));
		return buf;
	}

	static std::string particleKey(const char* group, const char* name)
	{
		return std::string(group) + "." + name;
	}

	/// Reads js[group][name] as "#rrggbb". Files can be edited by hand, so anything else counts as not set.
	static std::optional<Color> readHexColor(const json& js, const char* group, const char* name)
	{
		if (!js.is_object() || !js.contains(group) || !js[group].is_object() || !js[group].contains(name) ||
		    !js[group][name].is_string())
			return std::nullopt;

		const std::string hex = js[group][name].get<std::string>();
		if (hex.size() != 7 || hex[0] != '#' || hex.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos)
			return std::nullopt;

		const unsigned long rgb = std::stoul(hex.substr(1), nullptr, 16);
		return Color(((rgb >> 16) & 0xff) / 255.0f, ((rgb >> 8) & 0xff) / 255.0f, (rgb & 0xff) / 255.0f);
	}

	ApplicationConfiguration::ApplicationConfiguration() : mmwCfgVersion{CONFIG_VERSION}
	{
		recentFiles.reserve(maxRecentFilesEntries);
		restoreDefault();
	}

	void ApplicationConfiguration::read(const std::string &filename)
	{
		std::wstring wFilename = IO::mbToWideStr(filename);
		if (!std::filesystem::exists(wFilename))
		{
			firstRun = true;
			return;
		}
		firstRun = false;

		std::ifstream configFile(wFilename);
		json config;
		configFile >> config;
		configFile.close();

		mmwCfgVersion = jsonIO::tryGetValue<std::string>(config, "mmwCfgVersion", "1.0");
		language = jsonIO::tryGetValue<std::string>(config, "language", "auto");
		debugEnabled = jsonIO::tryGetValue<bool>(config, "debug", false);

		if (config.contains("window"))
		{
			const json &window = config["window"];
			maximized = jsonIO::tryGetValue<bool>(window, "maximized", false);
			vsync = jsonIO::tryGetValue<bool>(window, "vsync", true);
			showFPS = jsonIO::tryGetValue<bool>(window, "show_fps", false);

			windowPos = jsonIO::tryGetValue(window, "position", Vector2{});
			if (windowPos.x <= 0)
			{
				windowPos.x = 150;
			}
			if (windowPos.y <= 0)
			{
				windowPos.y = 100;
			}

			windowSize = jsonIO::tryGetValue(window, "size", Vector2{});
			if (windowSize.x <= 0 ||
				windowSize.y <= 0)
			{
				windowSize.x = 1000;
				windowSize.y = 800;
			}
		}

		if (config.contains("timeline"))
		{
			timelineWidth = jsonIO::tryGetValue<int>(config["timeline"], "lane_width", DEFAULT_LANE_WIDTH);
			notesHeight = jsonIO::tryGetValue<int>(config["timeline"], "notes_height", 26);
			noteskinIndex = jsonIO::tryGetValue<int>(config["timeline"], "noteskin", 0);
			matchNoteHeightToLaneWidth = jsonIO::tryGetValue<bool>(config["timeline"], "match_notes_size_to_timeline", true);
			division = jsonIO::tryGetValue<int>(config["timeline"], "division", 8);
			zoom = jsonIO::tryGetValue<float>(config["timeline"], "zoom", 2.f);
			snapMode = jsonIO::tryGetValue<SnapMode>(config["timeline"], "snapMode", SnapMode::Absolute);
			laneOpacity = jsonIO::tryGetValue<float>(config["timeline"], "lane_opacity", 1.f);
			laneExtension = std::clamp(jsonIO::tryGetValue<int>(config["timeline"], "lane_extension", MIN_LANE_EXTENSION),
									   MIN_LANE_EXTENSION, MAX_LANE_EXTENSION);
			laneColor = jsonIO::tryGetValue(config["timeline"], "lane_color", Color{0x32 / 255.f, 0x32 / 255.f, 0x32 / 255.f});
			subLaneColor = jsonIO::tryGetValue(config["timeline"], "sub_lane_color", Color{0x2a / 255.f, 0x2a / 255.f, 0x2a / 255.f});
			mainLaneColor = jsonIO::tryGetValue(config["timeline"], "main_lane_color", Color{0x3a / 255.f, 0x3a / 255.f, 0x3a / 255.f});
			speedChangeLaneColor1 = jsonIO::tryGetValue(config["timeline"], "speed_change_lane_color1", Color{0x46 / 255.f, 0x2A / 255.f, 0x2A / 255.f});
			speedChangeLaneColor2 = jsonIO::tryGetValue(config["timeline"], "speed_change_lane_color2", Color{0x50 / 255.f, 0x32 / 255.f, 0x32 / 255.f});
			measureAndBeatColor = jsonIO::tryGetValue(config["timeline"], "measure_and_beat_color", Color{0xCC / 255.f, 0xCC / 255.f, 0xCC / 255.f});
			dividerColor = jsonIO::tryGetValue(config["timeline"], "divider_color", Color{0x77 / 255.f, 0x77 / 255.f, 0x77 / 255.f});
			backgroundBrightness = jsonIO::tryGetValue<float>(config["timeline"], "background_brightness", .5f);
			drawBackground = jsonIO::tryGetValue<bool>(config["timeline"], "draw_background", true);
			backgroundImage = jsonIO::tryGetValue<std::string>(config["timeline"], "background_image", "");
			useSmoothScrolling = jsonIO::tryGetValue<bool>(config["timeline"], "smooth_scrolling_enable", true);
			smoothScrollingTime = jsonIO::tryGetValue<float>(config["timeline"], "smooth_scrolling_time", 48.f);
			scrollSpeedNormal = jsonIO::tryGetValue<float>(config["timeline"], "scroll_speed_normal", 2.f);
			scrollSpeedShift = jsonIO::tryGetValue<float>(config["timeline"], "scroll_speed_fast", 5.f);
			drawWaveform = jsonIO::tryGetValue<bool>(config["timeline"], "draw_waveform", true);
			waveformColor = jsonIO::tryGetValue(config["timeline"], "waveform_color", Color{0x64 / 255.f, 0x64 / 255.f, 0x64 / 255.f});
			waveformOpacity = jsonIO::tryGetValue<float>(config["timeline"], "waveform_opacity", 0x80 / 255.f);
			returnToLastSelectedTickOnPause = jsonIO::tryGetValue<bool>(config["timeline"], "return_to_last_tick_on_pause", false);
			cursorPositionThreshold = jsonIO::tryGetValue<float>(config["timeline"], "cursor_position_threshold", .5f);
			showTickInProperties = jsonIO::tryGetValue<bool>(config["timeline"], "show_tick_in_properties", true);
			hold_extension_max_measure_count = jsonIO::tryGetValue<float>(config["timeline"], "hold_extension_max_measure_count", 4.f);
			hold_extension_beat_weight = jsonIO::tryGetValue<float>(config["timeline"], "hold_extension_beat_weight", 1.f);
			hold_extension_lane_weight = jsonIO::tryGetValue<float>(config["timeline"], "hold_extension_lane_weight", 1.f);
			hold_mid_npm_weight = jsonIO::tryGetValue<float>(config["timeline"], "hold_mid_npm_weight", 1.f);
			statsShowTaps = jsonIO::tryGetValue<bool>(config["timeline"], "stats_show_taps", true);
			statsShowFlicks = jsonIO::tryGetValue<bool>(config["timeline"], "stats_show_flicks", true);
			statsShowHolds = jsonIO::tryGetValue<bool>(config["timeline"], "stats_show_holds", true);
			statsShowHoldTicks = jsonIO::tryGetValue<bool>(config["timeline"], "stats_show_hold_ticks", true);
			statsShowModifiers = jsonIO::tryGetValue<bool>(config["timeline"], "stats_show_modifiers", true);
			statsShowSpeedChanges = jsonIO::tryGetValue<bool>(config["timeline"], "stats_show_speed_changes", false);
			statsShowTimeSkips = jsonIO::tryGetValue<bool>(config["timeline"], "stats_show_time_skips", false);
			statsShowNoteHiders = jsonIO::tryGetValue<bool>(config["timeline"], "stats_show_note_hiders", false);
			statsShowConnectorHiders = jsonIO::tryGetValue<bool>(config["timeline"], "stats_show_connector_hiders", false);
			statsShowSublayers = jsonIO::tryGetValue<bool>(config["timeline"], "stats_show_sublayers", false);
			statsShowHiddenNotes = jsonIO::tryGetValue<bool>(config["timeline"], "stats_show_hidden_notes", false);
			statsShowTotal = jsonIO::tryGetValue<bool>(config["timeline"], "stats_show_total", true);
			statsShowCombo = jsonIO::tryGetValue<bool>(config["timeline"], "stats_show_combo", true);
			statsShowNpm = jsonIO::tryGetValue<bool>(config["timeline"], "stats_show_npm", true);
			statsShowNps = jsonIO::tryGetValue<bool>(config["timeline"], "stats_show_nps", false);
			statsShowAvgDiff = jsonIO::tryGetValue<bool>(config["timeline"], "stats_show_avg_diff", true);
			statsShowHardestSegment = jsonIO::tryGetValue<bool>(config["timeline"], "stats_show_hardest_segment", true);
			statsShowEasiestSegment = jsonIO::tryGetValue<bool>(config["timeline"], "stats_show_easiest_segment", true);
			base_health_per_minute = jsonIO::tryGetValue<float>(config["timeline"], "base_health_per_minute", 8.f);
			health_npm_threshold = jsonIO::tryGetValue<float>(config["timeline"], "health_npm_threshold", 60.f);
			drawNoteOverlapWarnGlow = jsonIO::tryGetValue<bool>(config["timeline"], "drawNoteOverlapWarnGlow", true);
			metronome = jsonIO::tryGetValue<bool>(config["timeline"], "metronome", false);
			doubleInterpolationDensity = jsonIO::tryGetValue<int>(config["timeline"], "double_interpolation_density", 30);
		}

		if (config.contains("live"))
		{
			const auto& live = config["live"];
			liveName = jsonIO::tryGetValue<std::string>(live, "name", "");
			livePolling = std::clamp(jsonIO::tryGetValue<float>(live, "polling", 1.0f), 0.2f, 2.0f);
			liveServer = jsonIO::tryGetValue<std::string>(live, "server", DEFAULT_LIVE_SERVER);
			liveLastLink = jsonIO::tryGetValue<std::string>(live, "last_link", "");
			liveKeys.clear();
			if (live.contains("keys") && live["keys"].is_array())
				for (const auto& entry : live["keys"])
					if (entry.is_array() && entry.size() == 2 && entry[0].is_string() && entry[1].is_string() && liveKeys.size() < MAX_LIVE_KEYS)
						liveKeys.emplace_back(entry[0].get<std::string>(), entry[1].get<std::string>());
			songAskWhere = jsonIO::tryGetValue<bool>(live, "song_ask_where", false);
			songFolder = jsonIO::tryGetValue<std::string>(live, "song_folder", "");
			receivedSongs.clear();
			if (live.contains("received_songs") && live["received_songs"].is_array())
				for (const auto& file : live["received_songs"])
					if (file.is_string() && receivedSongs.size() < MAX_RECEIVED_SONGS)
						receivedSongs.push_back(file.get<std::string>());
			chatPopups = jsonIO::tryGetValue<bool>(live, "chat_popups", true);
			chatOpacity = std::clamp(jsonIO::tryGetValue<float>(live, "chat_opacity", 0.6f), 0.0f, 1.0f);
			chatX = std::clamp(jsonIO::tryGetValue<float>(live, "chat_x", -1.0f), -1.0f, 1.0f);
			chatY = std::clamp(jsonIO::tryGetValue<float>(live, "chat_y", -1.0f), -1.0f, 1.0f);
			chatWidth = std::clamp(jsonIO::tryGetValue<float>(live, "chat_width", 20.0f), 12.0f, 60.0f);
			chatHeight = std::clamp(jsonIO::tryGetValue<float>(live, "chat_height", 14.0f), 6.0f, 60.0f);
		}

		if (config.contains("preview"))
		{
			const auto& pCfg = config["preview"];
			previewNoteskinIndex = jsonIO::tryGetValue<int>(pCfg, "noteskin", 0);
			previewStageskinIndex = jsonIO::tryGetValue<int>(pCfg, "stageskin", 0);
			previewNoteSpeed = std::clamp(jsonIO::tryGetValue<float>(pCfg, "note_speed", 10.0f), 1.0f, 20.0f);
			previewNoteSize = std::clamp(jsonIO::tryGetValue<float>(pCfg, "note_size", 1.0f), 0.5f, 2.0f);
			previewParticleSize = std::clamp(jsonIO::tryGetValue<float>(pCfg, "particle_size", 1.0f), 0.25f, 2.0f);
			previewLaneBallSize = std::clamp(jsonIO::tryGetValue<float>(pCfg, "lane_ball_size", 1.0f), 0.25f, 2.0f);
			previewStarSprayDistance = std::clamp(jsonIO::tryGetValue<float>(pCfg, "star_spray_distance", 1.0f), 0.25f, 2.0f);
			previewConnectorWidth = std::clamp(jsonIO::tryGetValue<float>(pCfg, "connector_width", 1.0f), 0.25f, 2.0f);
			previewConnectorOpacity = std::clamp(jsonIO::tryGetValue<float>(pCfg, "connector_opacity", 0.50f), 0.0f, 1.0f);
			previewShowGuides = jsonIO::tryGetValue<bool>(pCfg, "show_guides", false);
			previewLockPlayback = jsonIO::tryGetValue<bool>(pCfg, "lock_playback", false);
			previewOverlay = jsonIO::tryGetValue<bool>(pCfg, "overlay", false);
			previewOverlayOpacity = std::clamp(jsonIO::tryGetValue<float>(pCfg, "overlay_opacity", 0.85f), 0.15f, 1.0f);
			previewOverlayX = std::clamp(jsonIO::tryGetValue<float>(pCfg, "overlay_x", 0.58f), 0.0f, 1.0f);
			previewOverlayY = std::clamp(jsonIO::tryGetValue<float>(pCfg, "overlay_y", 0.10f), 0.0f, 1.0f);
			previewOverlayWidth = std::clamp(jsonIO::tryGetValue<float>(pCfg, "overlay_width", 0.25f), 0.1f, 1.0f);
			previewDrawBackground = jsonIO::tryGetValue<bool>(pCfg, "draw_background", true);
			previewBackgroundImage = jsonIO::tryGetValue<std::string>(pCfg, "background_image", "");
			previewBackgroundBrightness = std::clamp(jsonIO::tryGetValue<float>(pCfg, "background_brightness", 0.5f), 0.0f, 1.0f);
			previewBackgroundBlur = std::clamp(jsonIO::tryGetValue<float>(pCfg, "background_blur", 0.20f), 0.0f, 1.0f);
			previewBackgroundMask = jsonIO::tryGetValue(pCfg, "background_mask", Color{ 0.0f, 0.0f, 0.0f, 0x50 / 255.f });
			previewConnectorColor = jsonIO::tryGetValue(pCfg, "connector_color", Color{ 0.85f, 0.90f, 0.98f, 1.0f });

			if (pCfg.contains("particle_overrides"))
			{
				const json& skins = pCfg["particle_overrides"];
				if (skins.is_object())
				{
					for (const auto& [skin, colors] : skins.items())
					{
						ParticleColors().forEach([&](const char* group, const char* name, Color&) {
							if (const auto color = readHexColor(colors, group, name))
								previewParticleOverrides[skin][particleKey(group, name)] = *color;
						});
					}
				}
			}
			else
			{
				// Older versions saved one set for all noteskins, whether the user had changed it or not
				ParticleColors().forEach([&](const char* group, const char* name, Color& standard) {
					const std::string key = std::string(group) + "_particles";
					if (!pCfg.contains(key))
						return;
					const Color color = jsonIO::tryGetValue(pCfg[key], name, standard);
					if (toHex(color) != toHex(standard))
						legacyParticleOverrides[particleKey(group, name)] = color;
				});
			}
		}

		if (config.contains("theme"))
		{
			accentColor = jsonIO::tryGetValue<int>(config["theme"], "accent_color", 1);
			userColor = jsonIO::tryGetValue(config["theme"], "user_color", Color{});
			baseTheme = (BaseTheme)jsonIO::tryGetValue<int>(config["theme"], "base_theme", 0);
		}

		if (config.contains("save"))
		{
			autoSaveEnabled = jsonIO::tryGetValue<bool>(config["save"], "auto_save_enabled", true);
			autoSaveInterval = jsonIO::tryGetValue<int>(config["save"], "auto_save_interval", 5);
			autoSaveMaxCount = jsonIO::tryGetValue<int>(config["save"], "auto_save_max_count", 100);
			maxCopyHistoryEntries = jsonIO::tryGetValue<int>(config["save"], "max_copy_history_entries", 25);
		}

		if (config.contains("audio"))
		{
			seProfileIndex = jsonIO::tryGetValue<int>(config["audio"], "se_profile", 0);
			masterVolume = std::clamp(jsonIO::tryGetValue<float>(config["audio"], "master_volume", 1.f), 0.f, 1.f);
			bgmVolume = std::clamp(jsonIO::tryGetValue<float>(config["audio"], "bgm_volume", 1.f), 0.f, 1.f);
			seVolume = std::clamp(jsonIO::tryGetValue<float>(config["audio"], "se_volume", 1.f), 0.f, 1.f);
			metronomeVolume = std::clamp(jsonIO::tryGetValue<float>(config["audio"], "metronome_volume", 0.8f), 0.f, 1.f);
			defaultTapSfx = jsonIO::tryGetValue<int>(config["audio"], "default_tap_sfx", 0);
			defaultFlickSfx = jsonIO::tryGetValue<int>(config["audio"], "default_flick_sfx", 0);
			defaultHoldStartSfx = jsonIO::tryGetValue<int>(config["audio"], "default_hold_start_sfx", 0);
			defaultTickSfx = jsonIO::tryGetValue<int>(config["audio"], "default_tick_sfx", 0);
			defaultConnectorSfx = jsonIO::tryGetValue<int>(config["audio"], "default_connector_sfx", 0);
		}

		if (config.contains("input") && config["input"].contains("bindings"))
		{
			auto& bindingsJson = config["input"]["bindings"];
			if (bindingsJson.contains("previous_comment") && bindingsJson["previous_comment"].is_array())
			{
				for (auto& val : bindingsJson["previous_comment"])
				{
					if (val == "[") {
						val = "Ctrl+Down";
					}
				}
			}
			if (bindingsJson.contains("next_comment") && bindingsJson["next_comment"].is_array())
			{
				for (auto& val : bindingsJson["next_comment"])
				{
					if (val == "]") {
						val = "Ctrl+Up";
					}
				}
			}
			if (bindingsJson.contains("redo") && bindingsJson["redo"].is_array())
			{
				for (auto& val : bindingsJson["redo"])
				{
					if (val == "Ctrl+Shift+Z") {
						val = "Ctrl+Y";
					}
				}
			}

			for (auto &[key, value] : config["input"]["bindings"].items())
			{
				for (int i = 0; i < sizeof(bindings) / sizeof(MultiInputBinding *); ++i)
				{
					if (bindings[i]->name == key)
					{
						const auto keysCount = std::min(value.size(), bindings[i]->bindings.size());
						for (int k = 0; k < keysCount; ++k)
							bindings[i]->bindings[k] = FromSerializedString(value[k]);

						bindings[i]->count = keysCount;
					}
				}
			}

			if (!bindingsJson.contains("timeline_connector_hider") ||
			    (bindingsJson.contains("timeline_bpm") && bindingsJson["timeline_bpm"].is_array() && bindingsJson["timeline_bpm"].size() > 0 && (bindingsJson["timeline_bpm"][0] == "7" || bindingsJson["timeline_bpm"][0] == "Keypad7")))
			{
				input.timelineHider.bindings[0] = ImGuiKey_6;
				input.timelineHider.bindings[1] = ImGuiKey_Keypad6;
				input.timelineHider.count = 2;

				input.timelineConnectorHider.bindings[0] = ImGuiKey_7;
				input.timelineConnectorHider.bindings[1] = ImGuiKey_Keypad7;
				input.timelineConnectorHider.count = 2;

				input.timelineBpm.bindings[0] = ImGuiKey_8;
				input.timelineBpm.bindings[1] = ImGuiKey_Keypad8;
				input.timelineBpm.count = 2;

				input.timelineTimeSignature.bindings[0] = ImGuiKey_9;
				input.timelineTimeSignature.bindings[1] = ImGuiKey_Keypad9;
				input.timelineTimeSignature.count = 2;
			}
		}

		if (config.contains("last_dirs"))
		{
			const auto& dirs = config["last_dirs"];
			lastChartDir       = jsonIO::tryGetValue<std::string>(dirs, "chart", "");
			lastMusicDir       = jsonIO::tryGetValue<std::string>(dirs, "music", "");
			lastBackgroundDir  = jsonIO::tryGetValue<std::string>(dirs, "background", "");
			lastVideoExportDir = jsonIO::tryGetValue<std::string>(dirs, "video_export", "");
		}

		if (jsonIO::arrayHasData(config, "recent_files"))
		{
			const auto &recentFilesJson = config["recent_files"];
			const auto count = std::min(recentFilesJson.size(), maxRecentFilesEntries);
			try
			{
				recentFiles.insert(recentFiles.end(),
								   recentFilesJson.begin(),
								   recentFilesJson.begin() + count);
			}
			catch (const json::type_error &)
			{
				// Silently reset the recent files list in case of older versions of the config file
			}
		}
	}

	void ApplicationConfiguration::write(const std::string &filename) const
	{
		json config;

		// update to latest version
		config["mmwCfgVersion"] = CONFIG_VERSION;
		config["language"] = language;
		config["debug"] = debugEnabled;
		config["window"]["position"] = {{ "x", windowPos.x }, { "y", windowPos.y }};

		config["window"]["size"] = {{ "x", windowSize.x }, { "y", windowSize.y }};

		config["window"]["maximized"] = maximized;
		config["window"]["vsync"] = vsync;
		config["window"]["show_fps"] = showFPS;

		config["timeline"] =
		{
			{ "lane_width", timelineWidth },
			{ "notes_height", notesHeight },
			{ "noteskin", noteskinIndex },
			{ "match_notes_size_to_timeline", matchNoteHeightToLaneWidth },
			{ "division", division },
			{ "zoom", zoom },
			{ "snapMode", snapMode },
			{ "lane_opacity", laneOpacity },
			{ "lane_extension", laneExtension },
			{ "lane_color",
				{ { "r", laneColor.r },
				{ "g", laneColor.g },
				{ "b", laneColor.b },
				{ "a", laneColor.a } } },
			{ "sub_lane_color",
				{ { "r", subLaneColor.r },
				{ "g", subLaneColor.g },
				{ "b", subLaneColor.b },
				{ "a", subLaneColor.a } } },
			{ "main_lane_color",
				{ { "r", mainLaneColor.r },
				{ "g", mainLaneColor.g },
				{ "b", mainLaneColor.b },
				{ "a", mainLaneColor.a } } },
			{ "speed_change_lane_color1",
				{ { "r", speedChangeLaneColor1.r },
				{ "g", speedChangeLaneColor1.g },
				{ "b", speedChangeLaneColor1.b },
				{ "a", speedChangeLaneColor1.a } } },
			{ "speed_change_lane_color2",
				{ { "r", speedChangeLaneColor2.r },
				{ "g", speedChangeLaneColor2.g },
				{ "b", speedChangeLaneColor2.b },
				{ "a", speedChangeLaneColor2.a } } },

			{ "measure_and_beat_color",
				{ { "r", measureAndBeatColor.r },
				{ "g", measureAndBeatColor.g },
				{ "b", measureAndBeatColor.b },
				{ "a", measureAndBeatColor.a } } },
			{ "divider_color",
				{ { "r", dividerColor.r },
				{ "g", dividerColor.g },
				{ "b", dividerColor.b },
				{ "a", dividerColor.a } } },
			{ "background_brightness", backgroundBrightness },
			{ "draw_background", drawBackground },
			{ "background_image", backgroundImage },
			{ "smooth_scrolling_enable", useSmoothScrolling },
			{ "smooth_scrolling_time", smoothScrollingTime },
			{ "scroll_speed_normal", scrollSpeedNormal },
			{ "scroll_speed_fast", scrollSpeedShift },
			{ "draw_waveform", drawWaveform },
			{ "waveform_color",
				{ { "r", waveformColor.r },
				{ "g", waveformColor.g },
				{ "b", waveformColor.b },
				{ "a", waveformColor.a } } },
			{ "waveform_opacity", waveformOpacity },
			{ "return_to_last_tick_on_pause", returnToLastSelectedTickOnPause },
			{ "cursor_position_threshold", cursorPositionThreshold },
			{ "show_tick_in_properties", showTickInProperties },
			{ "hold_extension_max_measure_count", hold_extension_max_measure_count },
			{ "hold_extension_beat_weight", hold_extension_beat_weight },
			{ "hold_extension_lane_weight", hold_extension_lane_weight },
			{ "hold_mid_npm_weight", hold_mid_npm_weight },
			{ "stats_show_taps", statsShowTaps },
			{ "stats_show_flicks", statsShowFlicks },
			{ "stats_show_holds", statsShowHolds },
			{ "stats_show_hold_ticks", statsShowHoldTicks },
			{ "stats_show_modifiers", statsShowModifiers },
			{ "stats_show_speed_changes", statsShowSpeedChanges },
			{ "stats_show_time_skips", statsShowTimeSkips },
			{ "stats_show_note_hiders", statsShowNoteHiders },
			{ "stats_show_connector_hiders", statsShowConnectorHiders },
			{ "stats_show_sublayers", statsShowSublayers },
			{ "stats_show_hidden_notes", statsShowHiddenNotes },
			{ "stats_show_total", statsShowTotal },
			{ "stats_show_combo", statsShowCombo },
			{ "stats_show_npm", statsShowNpm },
			{ "stats_show_nps", statsShowNps },
			{ "stats_show_avg_diff", statsShowAvgDiff },
			{ "stats_show_hardest_segment", statsShowHardestSegment },
			{ "stats_show_easiest_segment", statsShowEasiestSegment },
			{ "base_health_per_minute", base_health_per_minute },
			{ "health_npm_threshold", health_npm_threshold },
			{ "drawNoteOverlapWarnGlow", drawNoteOverlapWarnGlow },
			{ "metronome", metronome },
			{ "double_interpolation_density", doubleInterpolationDensity },
		};

		auto serializeColor = [](const Color& c) -> json {
			return { { "r", c.r }, { "g", c.g }, { "b", c.b }, { "a", c.a } };
		};
		json particleOverrides = json::object();
		for (const auto& [skin, colors] : collectParticleOverrides())
		{
			for (const auto& [key, color] : colors)
			{
				const size_t dot = key.find('.');
				particleOverrides[skin][key.substr(0, dot)][key.substr(dot + 1)] = toHex(color);
			}
		}

		config["preview"] =
		{
			{ "noteskin", previewNoteskinIndex },
			{ "stageskin", previewStageskinIndex },
			{ "note_speed", previewNoteSpeed },
			{ "note_size", previewNoteSize },
			{ "particle_size", previewParticleSize },
			{ "lane_ball_size", previewLaneBallSize },
			{ "star_spray_distance", previewStarSprayDistance },
			{ "connector_width", previewConnectorWidth },
			{ "connector_opacity", previewConnectorOpacity },
			{ "show_guides", previewShowGuides },
			{ "lock_playback", previewLockPlayback },
			{ "overlay", previewOverlay },
			{ "overlay_opacity", previewOverlayOpacity },
			{ "overlay_x", previewOverlayX },
			{ "overlay_y", previewOverlayY },
			{ "overlay_width", previewOverlayWidth },
			{ "draw_background", previewDrawBackground },
			{ "background_image", previewBackgroundImage },
			{ "background_brightness", previewBackgroundBrightness },
			{ "background_blur", previewBackgroundBlur },
			{ "background_mask", serializeColor(previewBackgroundMask) },
			{ "connector_color", serializeColor(previewConnectorColor) },
			{ "particle_overrides", particleOverrides },
		};

		config["live"] =
		{
			{ "name", liveName },
			{ "polling", livePolling },
			{ "server", liveServer },
			{ "last_link", liveLastLink },
			{ "keys", liveKeys },
			{ "song_ask_where", songAskWhere },
			{ "song_folder", songFolder },
			{ "received_songs", receivedSongs },
			{ "chat_popups", chatPopups },
			{ "chat_opacity", chatOpacity },
			{ "chat_x", chatX },
			{ "chat_y", chatY },
			{ "chat_width", chatWidth },
			{ "chat_height", chatHeight },
		};

		config["theme"] =
		{
			{ "accent_color", accentColor },
			{ "user_color",
				{
					{ "r", userColor.r },
					{ "g", userColor.g },
					{ "b", userColor.b },
					{ "a", userColor.a }
				}
			},
			{ "base_theme", static_cast<int>(baseTheme) },
		};

		config["save"] =
		{
			{ "auto_save_enabled", autoSaveEnabled },
			{ "auto_save_interval", autoSaveInterval },
			{ "auto_save_max_count", autoSaveMaxCount },
			{ "max_copy_history_entries", maxCopyHistoryEntries },
		};

		config["audio"] = {{ "se_profile", seProfileIndex },
							{ "master_volume", masterVolume },
							{ "bgm_volume", bgmVolume },
							{ "se_volume", seVolume },
							{ "metronome_volume", metronomeVolume },
							{ "default_tap_sfx", defaultTapSfx },
							{ "default_flick_sfx", defaultFlickSfx },
							{ "default_hold_start_sfx", defaultHoldStartSfx },
							{ "default_tick_sfx", defaultTickSfx },
							{ "default_connector_sfx", defaultConnectorSfx },
		};

		json keyBindings;
		for (const auto &binding : bindings)
		{
			json keys;
			for (int k = 0; k < binding->count; ++k)
			{
				if (binding->bindings[k].keyCode != ImGuiKey_None)
					keys.push_back(ToSerializedString(binding->bindings[k]));
			}

			keyBindings[binding->name] = keys;
		}

		config["input"] = {{ "bindings", keyBindings }};

		config["last_dirs"] = {
			{ "chart", lastChartDir },
			{ "music", lastMusicDir },
			{ "background", lastBackgroundDir },
			{ "video_export", lastVideoExportDir },
		};

		config["recent_files"] = recentFiles;

		std::wstring wFilename = IO::mbToWideStr(filename);
		std::ofstream configFile(wFilename);
		configFile << std::setw(4) << config;
		configFile.flush();
		configFile.close();
	}

	void ApplicationConfiguration::loadPreviewParticles(const std::string& appDir, const std::string& noteskinName)
	{
		previewParticleOverrides = collectParticleOverrides();

		// Folder names come in the system's own encoding, but JSON only takes UTF-8
		const std::filesystem::path folder(noteskinName);
		previewParticleSkin = IO::wideStringToMb(folder.wstring());

		json skin;
		std::ifstream skinFile(std::filesystem::path(IO::mbToWideStr(appDir)) / "res" / "textures" / "timeline" / folder / "particles.json");
		if (skinFile.is_open())
			skin = json::parse(skinFile, nullptr, false);

		auto& overrides = previewParticleOverrides[previewParticleSkin];
		overrides.merge(legacyParticleOverrides);
		legacyParticleOverrides.clear();

		previewSkinParticles = {};
		previewSkinParticles.forEach([&](const char* group, const char* name, Color& color) {
			if (const auto skinColor = readHexColor(skin, group, name))
				color = *skinColor;
		});

		previewParticles = previewSkinParticles;
		previewParticles.forEach([&](const char* group, const char* name, Color& color) {
			const auto it = overrides.find(particleKey(group, name));
			if (it != overrides.end())
				color = it->second;
		});
	}

	ApplicationConfiguration::ParticleOverrides ApplicationConfiguration::collectParticleOverrides() const
	{
		ParticleOverrides result = previewParticleOverrides;
		if (previewParticleSkin.empty())
			return result;

		std::map<std::string, Color> skinColors;
		ParticleColors skin = previewSkinParticles;
		skin.forEach([&](const char* group, const char* name, Color& color) { skinColors[particleKey(group, name)] = color; });

		auto& overrides = result[previewParticleSkin];
		overrides.clear();
		ParticleColors current = previewParticles;
		current.forEach([&](const char* group, const char* name, Color& color) {
			const std::string key = particleKey(group, name);
			if (toHex(color) != toHex(skinColors[key]))
				overrides[key] = color;
		});
		if (overrides.empty())
			result.erase(previewParticleSkin);
		return result;
	}

	void ApplicationConfiguration::restoreDefault()
	{
		windowPos = Vector2(150, 100);
		windowSize = Vector2(1000, 800);
		maximized = false;
		vsync = true;
		accentColor = 1;
		userColor = Color(.2f, .2f, .2f, 1.f);
		language = "auto";

		timelineWidth = DEFAULT_LANE_WIDTH;
		notesHeight = 26;
		noteskinIndex = 0;
		previewNoteskinIndex = 0;
		previewNoteSpeed = 10.0f;
		previewNoteSize = 1.0f;
		previewParticleSize = 1.0f;
		previewLaneBallSize = 1.0f;
		previewStarSprayDistance = 1.0f;
		previewConnectorWidth = 1.0f;
		previewConnectorOpacity = 0.50f;
		previewShowGuides = false;
		previewLockPlayback = false;
		previewOverlay = false;
		previewOverlayOpacity = 0.85f;
		previewOverlayX = 0.58f;
		previewOverlayY = 0.10f;
		previewOverlayWidth = 0.25f;
		liveName = "";
		livePolling = 1.0f;
		liveServer = DEFAULT_LIVE_SERVER;
		liveLastLink = "";
		liveKeys.clear();
		songAskWhere = false;
		songFolder.clear();
		receivedSongs.clear();
		chatPopups = true;
		chatOpacity = 0.6f;
		chatX = -1.0f;
		chatY = -1.0f;
		chatWidth = 20.0f;
		chatHeight = 14.0f;
		previewDrawBackground = true;
		previewBackgroundImage = "";
		previewBackgroundBrightness = 0.5f;
		previewBackgroundBlur = 0.20f;
		previewBackgroundMask = Color{ 0.0f, 0.0f, 0.0f, 0x50 / 255.f };
		previewConnectorColor = Color{ 0.85f, 0.90f, 0.98f, 1.0f };
		previewParticles = {};
		previewSkinParticles = {};
		previewParticleSkin.clear();
		previewParticleOverrides.clear();
		legacyParticleOverrides.clear();
		matchNoteHeightToLaneWidth = true;
		division = 8;
		zoom = 2.f;
		snapMode = SnapMode::Absolute;
		laneOpacity = 1.f;
		laneExtension = MIN_LANE_EXTENSION;
		laneColor = Color(0x32 / 255.f, 0x32 / 255.f, 0x32 / 255.f);
		subLaneColor = Color(0x2a / 255.f, 0x2a / 255.f, 0x2a / 255.f);
		mainLaneColor = Color(0x3a / 255.f, 0x3a / 255.f, 0x3a / 255.f);
		speedChangeLaneColor1 = Color(0x46 / 255.f, 0x2a / 255.f, 0x2a / 255.f);
		speedChangeLaneColor2 = Color(0x50 / 255.f, 0x32 / 255.f, 0x32 / 255.f);
		measureAndBeatColor = Color(0xCC / 255.f, 0xCC / 255.f, 0xCC / 255.f);
		dividerColor = Color(0x77 / 255.f, 0x77 / 255.f, 0x77 / 255.f);
		backgroundBrightness = .5f;
		drawBackground = true;
		backgroundImage = "";
		useSmoothScrolling = true;
		smoothScrollingTime = 48.f;
		scrollSpeedNormal = 2.f;
		hold_extension_max_measure_count = 4.f;
		hold_extension_beat_weight = 1.f;
		hold_extension_lane_weight = 1.f;
		hold_mid_npm_weight = 1.f;
		statsShowTaps = true;
		statsShowFlicks = true;
		statsShowHolds = true;
		statsShowHoldTicks = true;
		statsShowModifiers = true;
		statsShowSpeedChanges = false;
		statsShowTimeSkips = false;
		statsShowNoteHiders = false;
		statsShowConnectorHiders = false;
		statsShowSublayers = false;
		statsShowHiddenNotes = false;
		statsShowTotal = true;
		statsShowCombo = true;
		statsShowNpm = true;
		statsShowNps = false;
		statsShowAvgDiff = true;
		statsShowHardestSegment = true;
		statsShowEasiestSegment = true;
		base_health_per_minute = 8.f;
		health_npm_threshold = 60.f;
		doubleInterpolationDensity = 30;
		scrollSpeedShift = 5.f;
		cursorPositionThreshold = .5f;
		drawWaveform = true;
		waveformColor = Color(0x64 / 255.f, 0x64 / 255.f, 0x64 / 255.f);
		waveformOpacity = 0x80 / 255.f;
		showTickInProperties = false;
		followCursorInPlayback = true;
		metronome = false;
		returnToLastSelectedTickOnPause = false;

#ifdef _DEBUG
		autoSaveEnabled = false;
#else
		autoSaveEnabled = true;
#endif
		autoSaveInterval = 5;
		autoSaveMaxCount = 100;
		maxCopyHistoryEntries = 25;

		seProfileIndex = 0;
		masterVolume = 1.f;
		bgmVolume = 1.f;
		seVolume = 1.f;
		metronomeVolume = 0.8f;
		defaultTapSfx = 0;
		defaultFlickSfx = 0;
		defaultHoldStartSfx = 0;
		defaultTickSfx = 0;
		defaultConnectorSfx = 0;

		debugEnabled = false;

		lastChartDir = "";
		lastMusicDir = "";
		lastBackgroundDir = "";
		lastVideoExportDir = "";

		drawNoteOverlapWarnGlow = true;
	}
}
