#pragma once
#include <map>
#include <unordered_map>
#include <vector>

namespace MikuMikuWorld
{
	struct SpeedChange;

	struct TimeSignature
	{
		int measure;
		int numerator;
		int denominator;

		/// @brief The lane where Aurora Eclipse Editor shows this time signature, in the units of the chart file.
		/// @brief Not used by this editor, only kept so that saving a chart doesn't lose it.
		double lane{DEFAULT_LANE};

		/// @brief The lane Aurora Eclipse Editor assumes when the file doesn't specify one
		static constexpr double DEFAULT_LANE = 5.0;
	};

	struct Tempo
	{
		int tick;
		float bpm;

		/// @brief The lane where Aurora Eclipse Editor shows this BPM change, in the units of the chart file.
		/// @brief Not used by this editor, only kept so that saving a chart doesn't lose it.
		double lane;

		/// @brief The lane Aurora Eclipse Editor assumes when the file doesn't specify one
		static constexpr double DEFAULT_LANE = 6.0;

		Tempo();
		Tempo(int tick, float bpm, double lane = DEFAULT_LANE);
	};

	int snapTick(int tick, int div);
	float beatsPerMeasure(const TimeSignature &t);

	float ticksToSec(int ticks, int beatTicks, float bpm);
	int secsToTicks(float secs, int beatTicks, float bpm);

	float accumulateDuration(int tick, int beatTicks, const std::vector<Tempo> &tempos);
	int accumulateTicks(float sec, int beatTicks, const std::vector<Tempo> &tempos);

	int accumulateMeasures(int ticks, int beatTicks, const std::map<int, TimeSignature> &ts);
	int measureToTicks(int measure, int beatTicks, const std::map<int, TimeSignature> &ts);

	const Tempo &getTempoAt(int tick, const std::vector<Tempo> &tempos);
	int findTimeSignature(int measure, const std::map<int, TimeSignature> &ts);

	/// @brief Get the ID of a speed change on a given tick and layer
	/// @param tick The tick where to search for the speed change
	/// @param speedChanges The list of speed changes to search
	/// @param selectedLayer The layer where the speed change is located
	/// @return The ID of the speed change if found or -1 if no speed change is found on the given tick and layer
	int findHighSpeedChange(const int tick,
							const std::unordered_map<int, SpeedChange> &speedChanges,
							const int selectedLayer);

	float getSpeedAt(const int tick,
					 const std::unordered_map<int, SpeedChange> &speedChanges,
					 const int selectedLayer);
}
