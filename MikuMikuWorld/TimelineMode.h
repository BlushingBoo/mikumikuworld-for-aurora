#pragma once

#include <cstdint>

namespace MikuMikuWorld
{
	enum class TimelineMode : uint8_t
	{
		Select,
		InsertTap,
		InsertHoldStart,
		InsertHoldMid,
		InsertFlickLeft,
		InsertFlickRight,
		InsertFlickUp,
		InsertFlickDown,
		InsertBPM,
		InsertTimeSkip,
		InsertHider,
		InsertConnectorHider,
		InsertTimeSign,
		InsertSpeedChange,
		TimelineModeMax
	};

	constexpr const char *const timelineModes[]{"select", "tap", "hold_start", "hold_step",
												"flick_left", "flick_right", "flick_up", "flick_down",
												"bpm", "time_skip", "hider", "connector_hider", "time_signature", "speed_change"};

	constexpr int divisions[]{4, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192};

	enum class SnapMode : uint8_t
	{
		Absolute,
		Relative,
		IndividualAbsolute,
		SnapModeMax
	};

	constexpr const char *const snapModes[]{"snap_mode_absolute", "snap_mode_relative", "snap_mode_individual_absolute"};

	constexpr int timeSignatureDenominators[]{2, 4, 8, 16, 32, 64};

	enum class EventType : uint8_t
	{
		None,
		BPM,
		TimeSignature,
		TimeSkip,
		Hider,
		SpeedChange,
		Waypoint,
		EventTypeMax
	};

	constexpr const char *const eventTypes[]{"none", "bpm", "time_signature", "time_skip", "hider", "speed_change", "waypoint"};

	enum class Direction : uint8_t
	{
		Down,
		Up,
		DirectionMax
	};
}
