#pragma once

#include <cstdint>

namespace MikuMikuWorld
{
	enum class NoteType : uint8_t
	{
		None,
		Tap,
		HoldStart,
		HoldMid,
		HoldEnd,
		FlickLeft,
		FlickRight,
		FlickUp,
		FlickDown,
	};

	enum class FlickType : uint8_t
	{
		None,
		Left,
		Right,
		Up,
		Down,
		FlickTypeCount
	};

	constexpr const char *const flickTypes[]{"none", "left", "right", "up", "down"};

	enum class HoldStepType : uint8_t
	{
		Normal,
		Hidden,
		Skip,
		HoldStepTypeCount
	};

	constexpr const char *const holdMidStepTypes[]{"normal", "hidden", "skip"};
	constexpr const char *const holdEdgeStepTypes[]{"normal", "hidden"};

	enum class ShortenToWindowType : uint8_t
	{
		None,
		Perfect,
		Great,
		Good,
		ShortenToWindowTypeCount,
	};

	constexpr const char * const shortenWindowTypes[]{"none", "perfect", "great", "good"};
	constexpr const char * const noGoodShortenWindowTypes[]{"none", "perfect", "great"};

	constexpr const char * const customSoundEffects[]{"Default", "Alternative 2", "Alternative 3", "Alternative 4", "Mute"};
}
