#pragma once

#include <map>
#include <string>
#include <utility>

#include "Constants.h"
#include "InputBinding.h"
#include "Math.h"
#include "TimelineMode.h"
#include "UI.h"

namespace MikuMikuWorld
{
	struct InputConfiguration
	{
		MultiInputBinding togglePlayback = {"toggle_playback", { ImGuiKey_Space, ImGuiMod_None }};
		MultiInputBinding stop = {"stop", { ImGuiKey_Backspace }};
		MultiInputBinding shrinkDown = {"shrink_down", {}};
		MultiInputBinding shrinkUp = {"shrink_up", {}};
		MultiInputBinding connectHolds = {"connect_holds", {}};
		MultiInputBinding splitHold = {"split_hold", {}};
		MultiInputBinding lerpSpeedChanges = {"lerp_speed_changes", {}};
		MultiInputBinding openHelp = {"help_fixed", {}};;
		MultiInputBinding openSettings = {"settings", { ImGuiKey_Comma, ImGuiMod_Ctrl }};
		MultiInputBinding deleteSelection = {"delete", { ImGuiKey_Delete }};
		MultiInputBinding copySelection = {"copy", { ImGuiKey_C, ImGuiMod_Ctrl }};
		MultiInputBinding cutSelection = {"cut", { ImGuiKey_X, ImGuiMod_Ctrl }};
		MultiInputBinding paste = {"paste", { ImGuiKey_V, ImGuiMod_Ctrl }};
		MultiInputBinding flipPaste = {"flip_paste", { ImGuiKey_V, ImGuiMod_Ctrl | ImGuiMod_Shift }};
		MultiInputBinding duplicate = {"duplicate", { ImGuiKey_D, ImGuiMod_Ctrl }};
		MultiInputBinding flipDuplicate = {"flip_duplicate", { ImGuiKey_D, ImGuiMod_Ctrl | ImGuiMod_Shift }};
		MultiInputBinding flip = {"flip", { ImGuiKey_F, ImGuiMod_Ctrl }};
		MultiInputBinding mirror = {"mirror", { ImGuiKey_F, ImGuiMod_Ctrl | ImGuiMod_Shift }};
		MultiInputBinding clamp = {"clamp", { ImGuiKey_X }};
		MultiInputBinding spread = {"spread", { ImGuiKey_C }};
		MultiInputBinding align = {"align", { ImGuiKey_A, ImGuiMod_Ctrl | ImGuiMod_Shift }};
		MultiInputBinding group = {"group", { ImGuiKey_G, ImGuiMod_Ctrl }};
		MultiInputBinding ungroup = {"ungroup", { ImGuiKey_G, ImGuiMod_Ctrl | ImGuiMod_Shift }};
		MultiInputBinding quantize = {"quantize", { ImGuiKey_Q, ImGuiMod_Ctrl }};
		MultiInputBinding cancelPaste = {"cancel_paste", { ImGuiKey_Escape }};
		MultiInputBinding previousTick = {"previous_tick", { ImGuiKey_DownArrow }};
		MultiInputBinding nextTick = {"next_tick", { ImGuiKey_UpArrow }};
		MultiInputBinding create = {"new_chart", { ImGuiKey_N, ImGuiMod_Ctrl }};
		MultiInputBinding open = {"open", { ImGuiKey_O, ImGuiMod_Ctrl }};
		MultiInputBinding save = {"save", { ImGuiKey_S, ImGuiMod_Ctrl }};
		MultiInputBinding saveAs = {"save_as", { ImGuiKey_S, ImGuiMod_Ctrl | ImGuiMod_Shift }};
		MultiInputBinding selectAll = {"select_all", { ImGuiKey_A, ImGuiMod_Ctrl }};
		MultiInputBinding undo = {"undo", { ImGuiKey_Z, ImGuiMod_Ctrl }};
		MultiInputBinding redo = {"redo", { ImGuiKey_Y, ImGuiMod_Ctrl }};
		MultiInputBinding zoomOut = {"zoom_out", {}};
		MultiInputBinding zoomIn = {"zoom_in", {}};

		MultiInputBinding timelineSelect = {"timeline_select", { ImGuiKey_Escape }, { ImGuiKey_KeypadMultiply }};
		MultiInputBinding timelineTap = {"timeline_tap", { ImGuiKey_1 }, { ImGuiKey_Keypad1 }};
		MultiInputBinding timelineHold = {"timeline_hold", { ImGuiKey_2 }, { ImGuiKey_Keypad2 }};
		MultiInputBinding timelineHoldMid = {"timeline_hold_step", { ImGuiKey_3 }, { ImGuiKey_Keypad3 }};
		MultiInputBinding timelineSpeedChange = {"timeline_speed_change", { ImGuiKey_4 }, { ImGuiKey_Keypad4 }};
		MultiInputBinding timelineTimeSkip = {"timeline_time_skip", { ImGuiKey_5 }, { ImGuiKey_Keypad5 }};
		MultiInputBinding timelineHider = {"timeline_hider", { ImGuiKey_6 }, { ImGuiKey_Keypad6 }};
		MultiInputBinding timelineConnectorHider = {"timeline_connector_hider", { ImGuiKey_7 }, { ImGuiKey_Keypad7 }};
		MultiInputBinding timelineBpm = {"timeline_bpm", { ImGuiKey_8 }, { ImGuiKey_Keypad8 }};
		MultiInputBinding timelineTimeSignature = {"timeline_time_signature", { ImGuiKey_9 }, { ImGuiKey_Keypad9 }};

		// Timeline note modifier keys
		MultiInputBinding makeFlickLeft = {"make_flick_left", { ImGuiKey_A }};
		MultiInputBinding makeFlickRight = {"make_flick_right", { ImGuiKey_D }};
		MultiInputBinding makeFlickUp = {"make_flick_up", { ImGuiKey_W }};
		MultiInputBinding makeFlickDown = {"make_flick_down", { ImGuiKey_S }};
		MultiInputBinding makeHoldNoteHidden = {"make_hold_note_hidden", { ImGuiKey_F }};
		MultiInputBinding makeMidSkipped = {"make_mid_skipped", { ImGuiKey_T }};
		MultiInputBinding shortenToPerfectWindow = {"shorten_to_window_perfect", { ImGuiKey_E }};
		MultiInputBinding shortenToGreatWindow = {"shorten_to_window_great", { ImGuiKey_R }};
		MultiInputBinding shortenToGoodWindow = {"shorten_to_window_good", { ImGuiKey_G }};
		MultiInputBinding resetNoteProps = {"reset_note", { ImGuiKey_Q }};
		MultiInputBinding resetNoteSfx = {"reset_note_sfx", { ImGuiKey_F5 }};

		MultiInputBinding makeSfxMute = {"make_sfx_mute_fkeys", { ImGuiKey_F1 }};
		MultiInputBinding makeSfxAlt2 = {"make_sfx_alt2_fkeys", { ImGuiKey_F2 }};
		MultiInputBinding makeSfxAlt3 = {"make_sfx_alt3_fkeys", { ImGuiKey_F3 }};
		MultiInputBinding makeSfxAlt4 = {"make_sfx_alt4_fkeys", { ImGuiKey_F4 }};

		MultiInputBinding makeConnSfxMute = {"make_conn_sfx_mute", { ImGuiKey_F1, ImGuiMod_Shift }};
		MultiInputBinding makeConnSfxAlt2 = {"make_conn_sfx_alt2", { ImGuiKey_F2, ImGuiMod_Shift }};
		MultiInputBinding makeConnSfxAlt3 = {"make_conn_sfx_alt3", { ImGuiKey_F3, ImGuiMod_Shift }};
		MultiInputBinding makeConnSfxAlt4 = {"make_conn_sfx_alt4", { ImGuiKey_F4, ImGuiMod_Shift }};

		// Timeline speed change modifier keys
		MultiInputBinding speedChangeEnableEasing = {"speed_change_enable_easing", { ImGuiKey_Y }};
		MultiInputBinding makeHiderConnector = {"make_hider_connector", { ImGuiKey_Z }};
		MultiInputBinding speedChangeBigIncrease = {"speed_change_bi", { ImGuiKey_W }};
		MultiInputBinding speedChangeBigDecrease = {"speed_change_bd", { ImGuiKey_S }};
		MultiInputBinding speedChangeSmallIncrease = {"speed_change_si", { ImGuiKey_D }};
		MultiInputBinding speedChangeSmallDecrease = {"speed_change_sd", { ImGuiKey_A }};

		// Note Comments
		MultiInputBinding markNote = {"mark_note", { ImGuiKey_M }};
		MultiInputBinding clearNoteMarker = {"clear_note_marker", { ImGuiKey_N }};
		MultiInputBinding previousComment = {"previous_comment", { ImGuiKey_DownArrow, ImGuiMod_Ctrl }};
		MultiInputBinding nextComment = {"next_comment", { ImGuiKey_UpArrow, ImGuiMod_Ctrl }};
		MultiInputBinding toggleShowAllLayers = {"toggle_show_all_layers", { ImGuiKey_Tab, ImGuiMod_Ctrl }};
	};

	constexpr size_t maxRecentFilesEntries = 10;

	struct ParticleColorSet
	{
		Color ring{ 1.0f, 1.0f, 1.0f, 1.0f };
		Color star1{ 1.0f, 1.0f, 1.0f, 1.0f };
		Color star2{ 1.0f, 1.0f, 1.0f, 1.0f };
	};

	/// Hit effect colors of a noteskin. The values here are for skins that don't bring their own.
	struct ParticleColors
	{
		ParticleColorSet tap{
			{ 0x00 / 255.f, 0x50 / 255.f, 0xFF / 255.f, 1.f },
			{ 0x26 / 255.f, 0x90 / 255.f, 0xFF / 255.f, 1.f },
			{ 1.f, 1.f, 1.f, 1.f }
		};
		ParticleColorSet hold{
			{ 0x40 / 255.f, 0xFF / 255.f, 0x40 / 255.f, 1.f },
			{ 0x01 / 255.f, 0xC3 / 255.f, 0x20 / 255.f, 1.f },
			{ 1.f, 1.f, 1.f, 1.f }
		};
		ParticleColorSet flickLeft{
			{ 0xFF / 255.f, 0x00 / 255.f, 0x00 / 255.f, 1.f },
			{ 0xFB / 255.f, 0x73 / 255.f, 0x73 / 255.f, 1.f },
			{ 1.f, 1.f, 1.f, 1.f }
		};
		ParticleColorSet flickRight{
			{ 0xFF / 255.f, 0x80 / 255.f, 0x00 / 255.f, 1.f },
			{ 0xFF / 255.f, 0xB4 / 255.f, 0x6F / 255.f, 1.f },
			{ 1.f, 1.f, 1.f, 1.f }
		};
		ParticleColorSet flickUp{
			{ 0xFF / 255.f, 0x00 / 255.f, 0x80 / 255.f, 1.f },
			{ 0xFB / 255.f, 0x73 / 255.f, 0xB7 / 255.f, 1.f },
			{ 1.f, 1.f, 1.f, 1.f }
		};
		ParticleColorSet flickDown{
			{ 0x80 / 255.f, 0x00 / 255.f, 0xFF / 255.f, 1.f },
			{ 0xB7 / 255.f, 0x73 / 255.f, 0xFB / 255.f, 1.f },
			{ 1.f, 1.f, 1.f, 1.f }
		};

		/// Calls f(group name, color name, color) for all of them, with the names used in the files
		template <typename F>
		void forEach(F&& f)
		{
			const std::pair<const char*, ParticleColorSet*> groups[] = {
				{ "tap", &tap }, { "hold", &hold }, { "flick_left", &flickLeft },
				{ "flick_right", &flickRight }, { "flick_up", &flickUp }, { "flick_down", &flickDown }
			};
			for (const auto& [name, set] : groups)
			{
				f(name, "ring", set->ring);
				f(name, "star1", set->star1);
				f(name, "star2", set->star2);
			}
		}
	};

	struct ApplicationConfiguration
	{
		std::string mmwCfgVersion;

		// session state
		Vector2 windowPos;
		Vector2 windowSize;
		bool maximized;
		bool vsync;
		bool showFPS;
		bool firstRun{false};
		int accentColor;
		Color userColor;
		Color laneColor;
		Color subLaneColor;
		Color mainLaneColor;
		Color speedChangeLaneColor1;
		Color speedChangeLaneColor2;
		Color measureAndBeatColor;
		Color dividerColor;
		Color waveformColor;
		BaseTheme baseTheme;
		std::string language;
		int division;
		float zoom;
		SnapMode snapMode;

		// settings
		int timelineWidth;
		int notesHeight;
		int noteskinIndex;
		int previewNoteskinIndex{ 0 };
		int previewStageskinIndex{ 0 };
		float previewNoteSpeed{ 10.0f };
		float previewNoteSize{ 1.0f };
		float previewParticleSize{ 1.0f };
		float previewLaneBallSize{ 1.0f };
		float previewStarSprayDistance{ 1.0f };
		float previewConnectorWidth{ 1.0f };
		float previewConnectorOpacity{ 0.50f };
		bool previewShowGuides{ false };
		bool previewLockPlayback{ false };

		// Preview on top of the editor, shown while the preview window itself is not visible.
		// Position and width are fractions of the main window, so they survive resizing it.
		bool previewOverlay{ false };
		float previewOverlayOpacity{ 0.85f };
		float previewOverlayX{ 0.58f };
		float previewOverlayY{ 0.10f };
		float previewOverlayWidth{ 0.25f };

		// Editing together with others
		static constexpr const char* DEFAULT_LIVE_SERVER = "https://aurora-eclipse-editor.apps.grok.bot/";
		std::string liveName;
		/// @brief Seconds between two questions for the edits of others
		float livePolling{ 1.0f };
		std::string liveServer{ DEFAULT_LIVE_SERVER };
		/// @brief The invite link of the last shared chart
		std::string liveLastLink;
		/// @brief What the server knows one by in each shared chart, latest first. It keeps the role of the host, so nobody else should see it.
		std::vector<std::pair<std::string, std::string>> liveKeys;
		static constexpr size_t MAX_LIVE_KEYS = 20;
		/// @brief Whether to choose a place for each song that others send, and not put them all in one folder
		bool songAskWhere{ false };
		/// @brief Where songs from others go. Empty for a folder next to the program.
		std::string songFolder;
		/// @brief The songs that came from others, newest first, to find them again wherever they were saved
		std::vector<std::string> receivedSongs;
		static constexpr size_t MAX_RECEIVED_SONGS = 50;
		bool chatPopups{ true };
		float chatOpacity{ 0.6f };
		/// @brief Where the chat is in the window, as a share of its size. Below 0 for the corner of the timeline.
		float chatX{ -1.0f };
		float chatY{ -1.0f };
		/// @brief Size of the opened chat in units of the font size
		float chatWidth{ 20.0f };
		float chatHeight{ 14.0f };

		bool previewDrawBackground{ true };
		std::string previewBackgroundImage{ "" };
		float previewBackgroundBrightness{ 0.5f };
		float previewBackgroundBlur{ 0.20f };
		Color previewBackgroundMask{ 0.0f, 0.0f, 0.0f, 0x50 / 255.f };
		Color previewConnectorColor{ 0.85f, 0.90f, 0.98f, 1.0f };

		// The colors in use. They come from the preview noteskin's particles.json, with the user's own
		// changes on top. Only those changes are saved, separately for every noteskin.
		ParticleColors previewParticles;
		ParticleColors previewSkinParticles;
		/// Name of the noteskin the colors above belong to, empty until one is loaded
		std::string previewParticleSkin;
		/// Noteskin name -> "group.color" -> color
		using ParticleOverrides = std::map<std::string, std::map<std::string, Color>>;
		ParticleOverrides previewParticleOverrides;
		/// Changed colors from before they were kept per noteskin. They go to the first noteskin loaded.
		std::map<std::string, Color> legacyParticleOverrides;
		bool matchNoteHeightToLaneWidth;
		float laneOpacity;

		/// @brief How many lanes are added on each side of the timeline. Charts that reach further out get more.
		int laneExtension{ MIN_LANE_EXTENSION };

		float waveformOpacity;
		float backgroundBrightness;
		bool drawBackground;
		std::string backgroundImage;
		bool useSmoothScrolling;
		float smoothScrollingTime;
		float cursorPositionThreshold;
		float scrollSpeedNormal;
		float scrollSpeedShift;
		bool returnToLastSelectedTickOnPause;
		bool followCursorInPlayback;
		bool metronome{ false };
		bool drawWaveform;
		bool showTickInProperties;
		float base_health_per_minute{ 8.0f };
		float health_npm_threshold{ 60.0f };
		/// @brief How many beats below we search for a hold to extend when placing a mid
		float hold_extension_max_measure_count;

		/// @brief The weight of the beats, in percentage, when choosing which hold to extend when placing a mid
		/// @brief Used when a mid is placed above multiple holds on the same beat
		float hold_extension_beat_weight;

		/// @brief The weight of the lane count, in percentage, when choosing which hold to extend when placing a mid
		/// @brief Used when a mid is placed above multiple holds on the same beat
		float hold_extension_lane_weight;

		/// @brief The weight of the hold mids, in percentage, when computing the NpM statistic
		/// @brief Useful when there are a lot of mids compared to the other note types
		float hold_mid_npm_weight{};

		bool statsShowTaps{ true };
		bool statsShowFlicks{ true };
		bool statsShowHolds{ true };
		bool statsShowHoldTicks{ true };
		bool statsShowModifiers{ true };
		bool statsShowSpeedChanges{ false };
		bool statsShowTimeSkips{ false };
		bool statsShowNoteHiders{ false };
		bool statsShowConnectorHiders{ false };
		bool statsShowSublayers{ false };
		bool statsShowHiddenNotes{ false };
		bool statsShowTotal{ true };
		bool statsShowCombo{ true };
		bool statsShowNpm{ true };
		bool statsShowNps{ false };
		bool statsShowAvgDiff{ true };
		bool statsShowHardestSegment{ true };
		bool statsShowEasiestSegment{ true };

		int maxCopyHistoryEntries{ 25 };

		bool autoSaveEnabled;
		int autoSaveInterval;
		int autoSaveMaxCount;
		int doubleInterpolationDensity;
		float masterVolume;
		float bgmVolume;
		float seVolume;
		float metronomeVolume;
		int seProfileIndex;
		int defaultTapSfx;
		int defaultFlickSfx;
		int defaultHoldStartSfx;
		int defaultTickSfx;
		int defaultConnectorSfx;
		bool debugEnabled;

		/// @brief Enable or disable showing a warning glow around notes stacked on each other
		bool drawNoteOverlapWarnGlow;

		/// @brief Cached per-category file dialog directories
		std::string lastChartDir{ "" };
		std::string lastMusicDir{ "" };
		std::string lastBackgroundDir{ "" };
		std::string lastVideoExportDir{ "" };

		InputConfiguration input;

		/// @brief The list of recent files.
		/// @brief The first element in the pair is the recent file itself
		/// @brief The second element in the pair is the loaded music file, for convenience
		std::vector<std::pair<std::string, std::string>> recentFiles;

		ApplicationConfiguration();

		void read(const std::string &filename);
		void write(const std::string &filename) const;
		void restoreDefault();

		/// Takes the hit effect colors of a noteskin into use, along with the user's changes to them
		void loadPreviewParticles(const std::string& appDir, const std::string& noteskinName);
		/// The saved overrides, updated with the changes made to the current noteskin's colors
		ParticleOverrides collectParticleOverrides() const;
	};

	extern ApplicationConfiguration config;

	static MultiInputBinding *bindings[] = {
		&config.input.create,
		&config.input.open,
		&config.input.save,
		&config.input.saveAs,
		&config.input.undo,
		&config.input.redo,

		&config.input.cutSelection,
		&config.input.copySelection,
		&config.input.paste,
		&config.input.flipPaste,
		&config.input.duplicate,
		&config.input.flipDuplicate,
		&config.input.flip,
		&config.input.mirror,
		&config.input.clamp,
		&config.input.spread,
		&config.input.align,
		&config.input.group,
		&config.input.ungroup,
		&config.input.quantize,
		&config.input.cancelPaste,
		&config.input.deleteSelection,
		&config.input.shrinkDown,
		&config.input.shrinkUp,
		&config.input.connectHolds,
		&config.input.splitHold,
		&config.input.lerpSpeedChanges,
		&config.input.selectAll,

		&config.input.togglePlayback,
		&config.input.stop,
		&config.input.previousTick,
		&config.input.nextTick,
		&config.input.zoomOut,
		&config.input.zoomIn,

		&config.input.openHelp,
		&config.input.openSettings,

		// Timeline mode keyboard shortcuts
		&config.input.timelineSelect,
		&config.input.timelineTap,
		&config.input.timelineHold,
		&config.input.timelineHoldMid,
		&config.input.timelineBpm,
		&config.input.timelineTimeSkip,
		&config.input.timelineTimeSignature,
		&config.input.timelineSpeedChange,
		&config.input.timelineHider,
		&config.input.timelineConnectorHider,

		// Timeline note modifier keys
		&config.input.makeFlickLeft,
		&config.input.makeFlickRight,
		&config.input.makeFlickUp,
		&config.input.makeFlickDown,
		&config.input.makeHoldNoteHidden,
		&config.input.makeMidSkipped,
		&config.input.shortenToPerfectWindow,
		&config.input.shortenToGreatWindow,
		&config.input.shortenToGoodWindow,
		&config.input.resetNoteProps,
		&config.input.resetNoteSfx,

		&config.input.makeSfxAlt2,
		&config.input.makeSfxAlt3,
		&config.input.makeSfxAlt4,
		&config.input.makeSfxMute,

		&config.input.makeConnSfxMute,
		&config.input.makeConnSfxAlt2,
		&config.input.makeConnSfxAlt3,
		&config.input.makeConnSfxAlt4,

		// Timeline speed change modifier keys
		&config.input.speedChangeEnableEasing,
		&config.input.makeHiderConnector,
		&config.input.speedChangeBigIncrease,
		&config.input.speedChangeBigDecrease,
		&config.input.speedChangeSmallIncrease,
		&config.input.speedChangeSmallDecrease,

		// Note Comments
		&config.input.markNote,
		&config.input.clearNoteMarker,
		&config.input.previousComment,
		&config.input.nextComment,
		&config.input.toggleShowAllLayers,
	};

	static_assert(sizeof(InputConfiguration) / sizeof(MultiInputBinding) ==
				  sizeof(bindings) / sizeof(MultiInputBinding *),
				  "Too many or too few items in the input key bindings");
}
