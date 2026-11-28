#pragma once

namespace MikuMikuWorld
{
	struct Score;

	class ScoreStats
	{
		/// @brief The threshold under which the average difficulty is constant
		static constexpr auto AVG_DIFF_THRESHOLD = 40.f;

		/// @brief The value of the average difficulty if the argument is under the threshold
		static constexpr auto AVG_DIFF_UNDER_THRESHOLD = 1.f;

		/// @brief Compute the average difficulty as per the Sonolus formula
		/// @param npm The notes per minute
		/// @return The average difficulty depending on the NpM metric
		float getSonolusAvgDiff(const float npm) const;

		public:

		uint16_t taps;

		uint16_t taps_from_start;

		uint16_t taps_in_segment;

		uint16_t flicks;

		uint16_t flicks_from_start;

		uint16_t flicks_in_segment;

		uint16_t holds;

		uint16_t holds_from_start;

		uint16_t holds_in_segment;

		uint16_t ticks;

		uint16_t ticks_from_start;

		uint16_t ticks_in_segment;

		uint16_t speed_changes;

		uint16_t speed_changes_from_start;

		uint16_t speed_changes_in_segment;

		uint16_t speed_changes_only;

		uint16_t speed_changes_only_from_start;

		uint16_t speed_changes_only_in_segment;

		uint16_t time_skips;

		uint16_t time_skips_from_start;

		uint16_t time_skips_in_segment;

		uint16_t note_hiders;

		uint16_t note_hiders_from_start;

		uint16_t note_hiders_in_segment;

		uint16_t connector_hiders;

		uint16_t connector_hiders_from_start;

		uint16_t connector_hiders_in_segment;

		uint16_t hidden_notes;

		uint16_t hidden_notes_from_start;

		uint16_t hidden_notes_in_segment;

		uint16_t sublayers;

		uint16_t sublayers_from_start;

		uint16_t sublayers_in_segment;

		uint16_t total;

		uint16_t total_from_start;

		uint16_t total_in_segment;

		uint16_t combo;

		uint16_t combo_from_start;

		uint16_t combo_in_segment;

		float npm;

		float npm_from_start;

		float npm_in_segment;

		float avg_diff;

		float avg_diff_from_start;

		float avg_diff_in_segment;

		float hardest_segm;

		float easiest_segm;
		
		ScoreStats();
		void calculateStats(const Score &score, const int cursorTick);
		void resetStats();
	};
}
