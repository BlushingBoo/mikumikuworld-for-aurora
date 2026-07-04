#pragma once

namespace MikuMikuWorld
{
	static constexpr uint16_t TICKS_PER_BEAT = 480;

	static constexpr auto MEASURE_WIDTH = 30.f;

	static constexpr uint8_t DEFAULT_LANE_WIDTH = 60;
	static constexpr uint8_t MIN_LANE_WIDTH = 24;
	static constexpr uint8_t MAX_LANE_WIDTH = 250;
	static constexpr uint8_t MIN_NOTES_HEIGHT = 24;
	static constexpr uint8_t MAX_NOTES_HEIGHT = 250;

	static constexpr auto MIN_TIME_SIGNATURE = 1;
	static constexpr auto MAX_TIME_SIGNATURE_NUMERATOR = 32;
	static constexpr auto MAX_TIME_SIGNATURE_DENOMINATOR = 64;

	static constexpr auto MIN_BPM = 10.f;
	static constexpr auto MAX_BPM = 10'000.f;

	static constexpr const auto APP_CONFIG_FILENAME = "app_config.json";
	static constexpr const auto IMGUI_CONFIG_FILENAME = "imgui_config.ini";

	static constexpr const auto AURORA_EXTENSION = ".gz";

	static constexpr uint8_t DEFAULT_HITPOINTS_NUMBER = 20;
}
