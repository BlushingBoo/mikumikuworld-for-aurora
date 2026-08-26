#include <algorithm>

#include "ApplicationConfiguration.h"
#include "Score.h"
#include "ScoreStats.h"
#include "Utilities.h"

namespace MikuMikuWorld
{
	float ScoreStats::getSonolusAvgDiff(const float npm) const
	{
		if (npm <= 0 ||
			std::isinf(npm) ||
			std::isnan(npm))
		{
			// Error handling
			return AVG_DIFF_UNDER_THRESHOLD;
		}

		return npm < AVG_DIFF_THRESHOLD ? AVG_DIFF_UNDER_THRESHOLD : -44.f + 12.2f * std::log(npm);
	}

	ScoreStats::ScoreStats()
	{
		resetStats();
	}

	void ScoreStats::resetStats()
	{
		taps = taps_from_start = taps_in_segment = 0u;
		flicks = flicks_from_start = flicks_in_segment = 0u;
		holds = holds_from_start = holds_in_segment = 0u;
		ticks = ticks_from_start = ticks_in_segment = 0u;
		speed_changes = speed_changes_from_start = speed_changes_in_segment = 0u;
		total = total_from_start = total_in_segment = 0u;
		combo = combo_from_start = combo_in_segment = 0u;
		npm = npm_from_start = npm_in_segment = 0.f;
		avg_diff = avg_diff_from_start = avg_diff_in_segment = 0.f;
		hardest_segm = easiest_segm = 0.f;
	}

	void ScoreStats::calculateStats(const Score &score, const int cursorTick)
	{
		if (score.notes.empty() && score.speedChanges.empty())
		{
			resetStats();
			return;
		}

		if (score.notes.empty())
		{
			taps = taps_from_start = taps_in_segment = 0u;
			flicks = flicks_from_start = flicks_in_segment = 0u;
			holds = holds_from_start = holds_in_segment = 0u;
			ticks = ticks_from_start = ticks_in_segment = 0u;
			combo = combo_from_start = combo_in_segment = 0u;
			npm = npm_from_start = npm_in_segment = 0.f;
			avg_diff = avg_diff_from_start = avg_diff_in_segment = 0.f;
			hardest_segm = easiest_segm = 0.f;

			speed_changes = score.speedChanges.size() + score.timeSkips.size() + score.hiders.size();

			speed_changes_from_start = std::ranges::count_if(score.speedChanges, [cursorTick](const auto &s) { return s.second.tick <= cursorTick; }) +
				std::ranges::count_if(score.timeSkips, [cursorTick](const auto &s) { return s.second.tick <= cursorTick; }) +
				std::ranges::count_if(score.hiders, [cursorTick](const auto &s) { return s.second.tick <= cursorTick; });

			int lowerWaypointTick = 0;
			int upperWaypointTick = INT_MAX;
			if (!score.waypoints.empty())
			{
				const auto belowWaypoint = std::ranges::max_element(score.waypoints, [cursorTick](const auto &current_max, const auto &current_waypoint)
				{
					return current_waypoint.tick > current_max.tick &&
						current_waypoint.tick <= cursorTick;
				});
				lowerWaypointTick = belowWaypoint != score.waypoints.cend() ? belowWaypoint->tick : 0;
				const auto aboveWaypoint = belowWaypoint != score.waypoints.cend() ? belowWaypoint + 1 : score.waypoints.cend();
				upperWaypointTick = aboveWaypoint != score.waypoints.cend() ? aboveWaypoint->tick : INT_MAX;
			}

			speed_changes_in_segment = std::ranges::count_if(score.speedChanges, [lowerWaypointTick, upperWaypointTick](const auto &s) { return s.second.tick >= lowerWaypointTick && s.second.tick < upperWaypointTick; }) +
				std::ranges::count_if(score.timeSkips, [lowerWaypointTick, upperWaypointTick](const auto &s) { return s.second.tick >= lowerWaypointTick && s.second.tick < upperWaypointTick; }) +
				std::ranges::count_if(score.hiders, [lowerWaypointTick, upperWaypointTick](const auto &s) { return s.second.tick >= lowerWaypointTick && s.second.tick < upperWaypointTick; });

			total = speed_changes;
			total_from_start = speed_changes_from_start;
			total_in_segment = speed_changes_in_segment;
			return;
		}

		// The lowest and respectively highest-placed note on the chart
		const auto [lowestNote, highestNote] = std::ranges::minmax_element(score.notes, {}, [](const auto &note)
		{
			return note.second.tick;
		});

		// Extend the waypoints list with virtual ones at the tick of the downmost note and at the tick of the upmost note for easy metrics calculation
		auto extendedWaypoints = score.waypoints;
		if (extendedWaypoints.empty() || extendedWaypoints.front().tick > lowestNote->second.tick)
		{
			// Only add this one if there're notes below the downmost waypoint
			extendedWaypoints.insert(extendedWaypoints.begin(), {.waypoint_name = "Dummy beginning waypoint", .tick = lowestNote->second.tick});
		}
		if (extendedWaypoints.empty() || extendedWaypoints.back().tick < highestNote->second.tick)
		{
			// Only add this one if there're notes above the upmost waypoint
			extendedWaypoints.emplace_back(Waypoint{.waypoint_name = "Dummy ending waypoint", .tick = highestNote->second.tick});
		}

		const auto belowWaypoint = std::ranges::max_element(extendedWaypoints, [cursorTick](const auto &current_max, const auto &current_waypoint)
		{
			return current_waypoint.tick > current_max.tick &&
				current_waypoint.tick <= cursorTick;
		});

		auto lowerWaypointTick = belowWaypoint != extendedWaypoints.cend() ? belowWaypoint->tick : 0;

		// This works because waypoints are always sorted ascendingly by tick
		const auto aboveWaypoint = belowWaypoint != extendedWaypoints.cend() ? belowWaypoint + 1 : extendedWaypoints.cend();

		auto upperWaypointTick = aboveWaypoint != extendedWaypoints.cend() ? aboveWaypoint->tick : INT_MAX;

		if (upperWaypointTick == INT_MAX)
		{
			upperWaypointTick = lowerWaypointTick;

			if (belowWaypoint != extendedWaypoints.cbegin())
			{
				lowerWaypointTick = (belowWaypoint - 1)->tick;
			}
		}

		taps = std::ranges::count_if(score.notes, [](const auto &n)
		{
			const Note &note = n.second;
			return note.getType() == NoteType::Tap;
		});

		taps_from_start = std::ranges::count_if(score.notes, [cursorTick](const auto &n)
		{
			const Note &note = n.second;
			return note.getType() == NoteType::Tap &&
				note.tick <= cursorTick;
		});

		taps_in_segment = std::ranges::count_if(score.notes, [lowerWaypointTick, upperWaypointTick](const auto &n)
		{
			const Note &note = n.second;
			return note.getType() == NoteType::Tap &&
				note.tick >= lowerWaypointTick &&
				note.tick < upperWaypointTick;
		});

		holds = std::ranges::count_if(score.notes, [score](const auto &n)
		{
			return n.second.isHoldStart(score.holdNotes);
		});

		holds_from_start = std::ranges::count_if(score.notes, [cursorTick, score](const auto &n)
		{
			const Note &note = n.second;
			return note.isHoldStart(score.holdNotes) &&
				note.tick <= cursorTick;
		});

		holds_in_segment = std::ranges::count_if(score.notes, [lowerWaypointTick, upperWaypointTick, score](const auto &n)
		{
			const Note &note = n.second;
			return note.isHoldStart(score.holdNotes) &&
				note.tick >= lowerWaypointTick &&
				note.tick < upperWaypointTick;
		});

		const auto hold_ends = std::ranges::count_if(score.notes, [](const auto &n)
		{
			const Note &note = n.second;
			return note.getType() == NoteType::HoldEnd && note.getStepType() != HoldStepType::Hidden;
		});

		const auto hold_ends_from_start = std::ranges::count_if(score.notes, [cursorTick](const auto &n)
		{
			const Note &note = n.second;
			return note.getType() == NoteType::HoldEnd && note.getStepType() != HoldStepType::Hidden && note.tick <= cursorTick;
		});

		const auto hold_ends_in_segment = std::ranges::count_if(score.notes, [lowerWaypointTick, upperWaypointTick](const auto &n)
		{
			const Note &note = n.second;
			return note.getType() == NoteType::HoldEnd && note.getStepType() != HoldStepType::Hidden &&
				note.tick >= lowerWaypointTick && note.tick < upperWaypointTick;
		});

		const auto normal_non_flick_mids = std::ranges::count_if(score.notes, [](const auto &n)
		{
			const Note &note = n.second;
			return note.getType() == NoteType::HoldMid && note.getStepType() == HoldStepType::Normal;
		});

		const auto normal_non_flick_mids_from_start = std::ranges::count_if(score.notes, [cursorTick](const auto &n)
		{
			const Note &note = n.second;
			return note.getType() == NoteType::HoldMid && note.getStepType() == HoldStepType::Normal && note.tick <= cursorTick;
		});

		const auto normal_non_flick_mids_in_segment = std::ranges::count_if(score.notes, [lowerWaypointTick, upperWaypointTick](const auto &n)
		{
			const Note &note = n.second;
			return note.getType() == NoteType::HoldMid && note.getStepType() == HoldStepType::Normal &&
				note.tick >= lowerWaypointTick && note.tick < upperWaypointTick;
		});

		const auto hidden_notes = std::ranges::count_if(score.notes, [](const auto &n)
		{
			return n.second.getStepType() == HoldStepType::Hidden;
		});

		const auto hidden_notes_from_start = std::ranges::count_if(score.notes, [cursorTick](const auto &n)
		{
			const Note &note = n.second;
			return note.getStepType() == HoldStepType::Hidden && note.tick <= cursorTick;
		});

		const auto hidden_notes_in_segment = std::ranges::count_if(score.notes, [lowerWaypointTick, upperWaypointTick](const auto &n)
		{
			const Note &note = n.second;
			return note.getStepType() == HoldStepType::Hidden &&
				note.tick >= lowerWaypointTick && note.tick < upperWaypointTick;
		});

		ticks = hold_ends + normal_non_flick_mids;

		ticks_from_start = hold_ends_from_start + normal_non_flick_mids_from_start;

		ticks_in_segment = hold_ends_in_segment + normal_non_flick_mids_in_segment;

		flicks = std::ranges::count_if(score.notes, [](const auto &n)
		{
			return n.second.isFlick();
		});

		flicks_from_start = std::ranges::count_if(score.notes, [cursorTick](const auto &n)
		{
			const Note &note = n.second;
			return note.isFlick() &&
				note.tick <= cursorTick;
		});

		flicks_in_segment = std::ranges::count_if(score.notes, [lowerWaypointTick, upperWaypointTick](const auto &n)
		{
			const Note &note = n.second;
			return note.isFlick() &&
				note.tick >= lowerWaypointTick &&
				note.tick < upperWaypointTick;
		});

		speed_changes = score.speedChanges.size() + score.timeSkips.size() + score.hiders.size();

		speed_changes_from_start = std::ranges::count_if(score.speedChanges, [cursorTick](const auto &s) { return s.second.tick <= cursorTick; }) +
			std::ranges::count_if(score.timeSkips, [cursorTick](const auto &s) { return s.second.tick <= cursorTick; }) +
			std::ranges::count_if(score.hiders, [cursorTick](const auto &s) { return s.second.tick <= cursorTick; });

		speed_changes_in_segment = std::ranges::count_if(score.speedChanges, [lowerWaypointTick, upperWaypointTick](const auto &s) { return s.second.tick >= lowerWaypointTick && s.second.tick < upperWaypointTick; }) +
			std::ranges::count_if(score.timeSkips, [lowerWaypointTick, upperWaypointTick](const auto &s) { return s.second.tick >= lowerWaypointTick && s.second.tick < upperWaypointTick; }) +
			std::ranges::count_if(score.hiders, [lowerWaypointTick, upperWaypointTick](const auto &s) { return s.second.tick >= lowerWaypointTick && s.second.tick < upperWaypointTick; });

		total = score.notes.size() + speed_changes;
		total_from_start = std::ranges::count_if(score.notes, [cursorTick](const auto &n)
		{
			return n.second.tick <= cursorTick;
		}) + speed_changes_from_start;
		total_in_segment = std::ranges::count_if(score.notes, [lowerWaypointTick, upperWaypointTick](const auto &n)
		{
			return n.second.tick >= lowerWaypointTick &&
				n.second.tick < upperWaypointTick;
		}) + speed_changes_in_segment;

		combo = (total - speed_changes) - hidden_notes;
		combo_from_start = (total_from_start - speed_changes_from_start) - hidden_notes_from_start;
		combo_in_segment = (total_in_segment - speed_changes_in_segment) - hidden_notes_in_segment;

		// Time of the highest-placed note on the chart (in seconds)
		const auto maxSeconds = accumulateDuration(highestNote->second.tick, TICKS_PER_BEAT, score.tempoChanges);

		// The normal non-flick mids need to be weighted, so, since they're already counted in:
		// - first remove them
		// - then re-add them weighted
		npm = (combo - normal_non_flick_mids + config.hold_mid_npm_weight * normal_non_flick_mids) / maxSeconds * 60u;

		const auto cursorSeconds = accumulateDuration(cursorTick, TICKS_PER_BEAT, score.tempoChanges);

		if (!Utilities::fp_eq(cursorSeconds, 0.f))
		{
			npm_from_start = (combo_from_start - normal_non_flick_mids_from_start + config.hold_mid_npm_weight * normal_non_flick_mids_from_start) / cursorSeconds * 60u;
		}

		if (upperWaypointTick != lowerWaypointTick)
		{
			const auto lowerWaypointSeconds = accumulateDuration(lowerWaypointTick, TICKS_PER_BEAT, score.tempoChanges);
			const auto upperWaypointSeconds = accumulateDuration(upperWaypointTick, TICKS_PER_BEAT, score.tempoChanges);
			npm_in_segment = (combo_in_segment - normal_non_flick_mids_in_segment + config.hold_mid_npm_weight * normal_non_flick_mids_in_segment) / (upperWaypointSeconds - lowerWaypointSeconds) * 60u;
		}

		avg_diff = getSonolusAvgDiff(npm);
		avg_diff_from_start = getSonolusAvgDiff(npm_from_start);
		avg_diff_in_segment = getSonolusAvgDiff(npm_in_segment);

		easiest_segm = std::numeric_limits<decltype(easiest_segm)>::max();
		hardest_segm = 0.f;

		for (uint8_t i = 0; i < extendedWaypoints.size() - 1; i++)
		{
			const auto segment_normal_non_flick_mids = std::ranges::count_if(score.notes, [&extendedWaypoints, &score, i](const auto &n)
			{
				const Note &note = n.second;

				if (note.tick >= extendedWaypoints[i + 1].tick ||
					note.tick < extendedWaypoints[i].tick)
				{
					return false;
				}

				if (note.getType() != NoteType::HoldMid)
				{
					return false;
				}

				const auto holdID = note.parentID;
				const auto &holdNote = score.holdNotes.at(holdID);
				const auto holdStep = std::ranges::find(holdNote.steps, note.ID, &HoldStep::ID);
				return holdStep != holdNote.steps.cend() ? holdStep->step_type == HoldStepType::Normal : false;
			});

			const auto segmentCombo = std::ranges::count_if(score.notes, [&extendedWaypoints, &score, i](const auto &n)
			{
				const Note &note = n.second;

				if (note.tick >= extendedWaypoints[i + 1].tick ||
					note.tick < extendedWaypoints[i].tick)
				{
					return false;
				}

				if (note.getType() == NoteType::HoldMid)
				{
					const auto holdID = note.parentID;
					const auto &holdNote = score.holdNotes.at(holdID);
					const auto holdStep = std::ranges::find(holdNote.steps, note.ID, &HoldStep::ID);
					return holdStep != holdNote.steps.cend() ? holdStep->step_type != HoldStepType::Hidden : false;
				}

				return true;
			});

			const auto lowerWaypointSeconds = accumulateDuration(extendedWaypoints[i].tick, TICKS_PER_BEAT, score.tempoChanges);
			const auto upperWaypointSeconds = accumulateDuration(extendedWaypoints[i + 1].tick, TICKS_PER_BEAT, score.tempoChanges);
			const auto segmentNpM = extendedWaypoints[i].tick == extendedWaypoints[i + 1].tick ? 0.f : (segmentCombo - segment_normal_non_flick_mids + config.hold_mid_npm_weight * segment_normal_non_flick_mids) / (upperWaypointSeconds - lowerWaypointSeconds) * 60u;
			const auto segmentAvgDiff = getSonolusAvgDiff(segmentNpM);

			if (easiest_segm > segmentAvgDiff)
			{
				easiest_segm = segmentAvgDiff;
			}

			if (hardest_segm < segmentAvgDiff)
			{
				hardest_segm = segmentAvgDiff;
			}
		}
	} // calculateStats
} // namespace
