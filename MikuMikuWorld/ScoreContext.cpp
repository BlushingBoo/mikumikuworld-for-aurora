#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

#include "ApplicationConfiguration.h"
#include "File.h"
#include "IO.h"
#include "JsonIO.h"
#include "ScoreContext.h"
#include "UI.h"
#include "Utilities.h"

using json = nlohmann::json;
using namespace IO;

namespace MikuMikuWorld
{
	static constexpr const auto CLIPBOARD_SIGNATURE = "MikuMikuWorld for Aurora clipboard\n";

	EditorScoreData::EditorScoreData(const ScoreMetadata &metadata, const std::string &filename)
		: musicFilename{metadata.musicFile}
		, musicOffset{metadata.musicOffset}
		, life{metadata.life}
	{
		this->filename = filename;
	}



	ScoreContext::ScoreContext()
		: noteIDToTickProjection([this](const auto i)
	{
		return score.notes.at(i).tick;
	})
		, noteIDToNoteProjection([this](const auto i)
	{
		return score.notes.at(i);
	})
		, speedChangeIDToSpeedChangeProjection([this](const auto i)
	{
		return score.speedChanges.at(i);
	})
	{
	}

	void ScoreContext::setLayer(int layer)
	{
		if (selectedNotes.empty() && selectedSpeedChanges.empty() && selectedTimeSkips.empty() && selectedHiders.empty())
		{
			return;
		}

		Score prev = score;

		// If only some members of a sublayer group are being moved to a different layer,
		// break the partial sublayer group apart
		ungroupPartialSublayers(selectedNotes, selectedSpeedChanges, selectedTimeSkips, selectedHiders);

		bool edit = false;
		for (int id : selectedNotes)
		{
			const auto it = score.notes.find(id);
			if (it == score.notes.end() || it->second.layer_id == layer)
				continue;
			it->second.layer_id = layer;
			edit = true;
		}

		for (int id : selectedSpeedChanges)
		{
			const auto it = score.speedChanges.find(id);
			if (it == score.speedChanges.end() || it->second.layer_id == layer)
				continue;
			it->second.layer_id = layer;
			edit = true;
		}

		for (int id : selectedTimeSkips)
		{
			const auto it = score.timeSkips.find(id);
			if (it == score.timeSkips.end() || it->second.layer_id == layer)
				continue;
			it->second.layer_id = layer;
			edit = true;
		}

		for (int id : selectedHiders)
		{
			const auto it = score.hiders.find(id);
			if (it == score.hiders.end() || it->second.layer_id == layer)
				continue;
			it->second.layer_id = layer;
			edit = true;
		}

		if (edit)
		{
			pushHistory("Change layer", prev, score);
		}
	}

	void ScoreContext::deleteSelection(const std::unordered_set<int> noteList, const std::unordered_set<int> highSpeedChangeList, const std::unordered_set<int> timeSkipList, const std::unordered_set<int> hiderList, bool pushToHistory)
	{
		if (noteList.empty() && highSpeedChangeList.empty() && timeSkipList.empty() && hiderList.empty())
		{
			return;
		}

		const auto prev = score;
		const auto actuallyDeletedNotes = getNotesActuallyDeleted(noteList);
		ungroupPartialSublayers(actuallyDeletedNotes, highSpeedChangeList, timeSkipList, hiderList);

		auto edited = false;
		for (const auto &id : noteList)
		{
			const auto notePos = score.notes.find(id);
			if (notePos == score.notes.end())
			{
				continue;
			}

			Note &note = notePos->second;
			HoldNote holdNote;
			if (score.holdNotes.find(note.parentID) != score.holdNotes.end())
			{
				holdNote = score.holdNotes.at(note.parentID);
			}

			if (!note.isHoldStart(score.holdNotes) &&
				!note.isHoldEnd(score.holdNotes))
			{
				if (note.parentID != -1)
				{
					// Find hold step and remove it from the steps data container
					if (score.holdNotes.find(note.parentID) != score.holdNotes.end())
					{
						auto &steps = score.holdNotes.at(note.parentID).steps;
						const auto it = std::ranges::find_if(steps, [&id](const HoldStep &s)
						{
							return s.ID == id;
						});

						if (it != steps.end())
						{
							steps.erase(it);
						}
					}
				}
				score.notes.erase(id);
				selectedNotes.erase(id);
			}
			else if (note.isHoldStart(score.holdNotes))
			{
				// Delete a hold note entirely
				const HoldNote &hold = score.holdNotes.at(note.ID);
				score.notes.erase(hold.hold_start.ID);
				selectedNotes.erase(hold.hold_start.ID);
				score.notes.erase(hold.hold_end.ID);
				selectedNotes.erase(hold.hold_end.ID);

				for (const auto &step : hold.steps)
				{
					score.notes.erase(step.ID);
					selectedNotes.erase(step.ID);
				}

				score.holdNotes.erase(hold.hold_start.ID);
			}
			else
			{
				// Delete a hold end (proper or flick)
				HoldNote &hold = score.holdNotes.at(note.parentID);
				score.notes.erase(hold.hold_end.ID);
				selectedNotes.erase(hold.hold_end.ID);

				if (hold.steps.empty())
				{
					// Delete the whole hold note if there are no hold mids
					score.notes.erase(hold.hold_start.ID);
					selectedNotes.erase(hold.hold_start.ID);
					score.holdNotes.erase(hold.hold_start.ID);
				}
				else
				{
					// Convert the last hold mid into a hold end if there are hold mids
					const auto lastHoldStep = hold.steps.back();

					// Promote the last hold step to hold end
					hold.hold_end.ID = lastHoldStep.ID;

					// Remove it from the list of hold steps
					hold.steps.pop_back();

					// Change its type if it's not a flick
					auto &lastHoldStepNote = score.notes.at(lastHoldStep.ID);
					if (lastHoldStepNote.getType() == NoteType::HoldMid)
					{
						lastHoldStepNote.setType(NoteType::HoldEnd);
					}

					if (lastHoldStepNote.getStepType() == HoldStepType::Skip)
					{
						lastHoldStepNote.setHoldType(score.holdNotes, HoldStepType::Normal);
					}
					else
					{
						lastHoldStepNote.setHoldType(score.holdNotes, lastHoldStepNote.getStepType());
					}
				}
			}

			edited = true;
		}

		for (const auto &id : highSpeedChangeList)
		{
			const auto scIt = score.speedChanges.find(id);
			if (scIt == score.speedChanges.end())
			{
				continue;
			}

			score.speedChanges.erase(id);
			selectedSpeedChanges.erase(id);

			edited = true;
		}

		for (const auto &id : timeSkipList)
		{
			score.timeSkips.erase(id);
			selectedTimeSkips.erase(id);

			edited = true;
		}

		for (const auto &id : hiderList)
		{
			score.hiders.erase(id);
			selectedHiders.erase(id);

			edited = true;
		}

		std::erase_if(score.sublayers, [this](uint8_t subId) {
			for (const auto& [_, n] : score.notes) if (n.sublayer_id == subId) return false;
			for (const auto& [_, sc] : score.speedChanges) if (sc.sublayer_id == subId) return false;
			for (const auto& [_, ts] : score.timeSkips) if (ts.sublayer_id == subId) return false;
			for (const auto& [_, h] : score.hiders) if (h.sublayer_id == subId) return false;
			return true;
		});

		if (edited && pushToHistory)
		{
			pushHistory("Delete notes/speed changes/time skips/hiders", prev, score);
		}
	}

	void ScoreContext::flipSelection()
	{
		if (selectedNotes.empty() && selectedSpeedChanges.empty() && selectedTimeSkips.empty() && selectedHiders.empty())
		{
			return;
		}

		float leftmostLane = 1e9f;
		float rightmostLane = -1e9f;

		for (const auto id : selectedNotes)
		{
			const Note &note = score.notes.at(id);
			leftmostLane = std::min(leftmostLane, note.lane);
			rightmostLane = std::max(rightmostLane, note.lane + note.width - 1);
		}
		for (const auto id : selectedSpeedChanges)
		{
			const SpeedChange &sc = score.speedChanges.at(id);
			leftmostLane = std::min(leftmostLane, sc.lane);
			rightmostLane = std::max(rightmostLane, sc.lane + sc.width - 1);
		}
		for (const auto id : selectedTimeSkips)
		{
			const TimeSkip &ts = score.timeSkips.at(id);
			leftmostLane = std::min(leftmostLane, ts.lane);
			rightmostLane = std::max(rightmostLane, ts.lane + ts.width - 1);
		}
		for (const auto id : selectedHiders)
		{
			const Hider &h = score.hiders.at(id);
			leftmostLane = std::min(leftmostLane, h.lane);
			rightmostLane = std::max(rightmostLane, h.lane + h.width - 1);
		}

		if (leftmostLane == 1e9f)
		{
			return;
		}

		const auto refLane = leftmostLane + rightmostLane;

		Score prev = score;
		for (const auto id : selectedNotes)
		{
			Note &note = score.notes.at(id);
			note.lane = refLane - note.lane - note.width + 1;
			note.flip();
		}
		for (const auto id : selectedSpeedChanges)
		{
			SpeedChange &sc = score.speedChanges.at(id);
			sc.lane = refLane - sc.lane - sc.width + 1;
		}
		for (const auto id : selectedTimeSkips)
		{
			TimeSkip &ts = score.timeSkips.at(id);
			ts.lane = refLane - ts.lane - ts.width + 1;
		}
		for (const auto id : selectedHiders)
		{
			Hider &h = score.hiders.at(id);
			h.lane = refLane - h.lane - h.width + 1;
		}

		pushHistory("Flip selection", prev, score);
	}

	void ScoreContext::mirrorSelection()
	{
		if (selectedNotes.empty() && selectedSpeedChanges.empty() && selectedTimeSkips.empty() && selectedHiders.empty())
		{
			return;
		}

		Score prev = score;
		for (const auto id : selectedNotes)
		{
			Note &note = score.notes.at(id);
			note.lane = MAX_LANE - note.lane - note.width + 1;
			note.flip();
		}
		for (const auto id : selectedSpeedChanges)
		{
			SpeedChange &sc = score.speedChanges.at(id);
			sc.lane = MAX_LANE - sc.lane - sc.width + 1;
		}
		for (const auto id : selectedTimeSkips)
		{
			TimeSkip &ts = score.timeSkips.at(id);
			ts.lane = MAX_LANE - ts.lane - ts.width + 1;
		}
		for (const auto id : selectedHiders)
		{
			Hider &h = score.hiders.at(id);
			h.lane = MAX_LANE - h.lane - h.width + 1;
		}

		pushHistory("Mirror selection", prev, score);
	}

	void ScoreContext::clampSelection()
	{
		float minLane = 9999.0f;
		float maxLane = -9999.0f;
		bool found = false;

		for (const auto id : selectedNotes)
		{
			const auto it = score.notes.find(id);
			if (it == score.notes.end()) continue;
			minLane = std::min(minLane, it->second.lane);
			maxLane = std::max(maxLane, it->second.lane);
			found = true;
		}

		for (const auto id : selectedSpeedChanges)
		{
			const auto it = score.speedChanges.find(id);
			if (it == score.speedChanges.end()) continue;
			minLane = std::min(minLane, it->second.lane);
			maxLane = std::max(maxLane, it->second.lane);
			found = true;
		}

		for (const auto id : selectedTimeSkips)
		{
			const auto it = score.timeSkips.find(id);
			if (it == score.timeSkips.end()) continue;
			minLane = std::min(minLane, it->second.lane);
			maxLane = std::max(maxLane, it->second.lane);
			found = true;
		}

		for (const auto id : selectedHiders)
		{
			const auto it = score.hiders.find(id);
			if (it == score.hiders.end()) continue;
			minLane = std::min(minLane, it->second.lane);
			maxLane = std::max(maxLane, it->second.lane);
			found = true;
		}

		if (!found)
		{
			return;
		}

		const auto middleLane = (minLane + maxLane) / 2.0f;

		Score prev = score;
		const float noteMinL = (float)(MIN_LANE - 2 - score.metadata.laneExtension);
		const float noteMaxL = (float)(MAX_LANE + 2 + score.metadata.laneExtension);

		for (const auto id : selectedNotes)
		{
			const auto it = score.notes.find(id);
			if (it == score.notes.end()) continue;
			Note &note = it->second;
			if (note.lane < middleLane)
			{
				note.lane = std::clamp(note.lane + NOTE_TANDEM_MOVE_STEP, noteMinL, noteMaxL - note.width + 1.0f);
			}
			else if (note.lane > middleLane)
			{
				note.lane = std::clamp(note.lane - NOTE_TANDEM_MOVE_STEP, noteMinL, noteMaxL - note.width + 1.0f);
			}
		}

		for (const auto id : selectedSpeedChanges)
		{
			const auto it = score.speedChanges.find(id);
			if (it == score.speedChanges.end()) continue;
			SpeedChange &sc = it->second;
			if (sc.lane < middleLane)
			{
				sc.lane = std::clamp(sc.lane + NOTE_TANDEM_MOVE_STEP, noteMinL, noteMaxL - sc.width + 1.0f);
			}
			else if (sc.lane > middleLane)
			{
				sc.lane = std::clamp(sc.lane - NOTE_TANDEM_MOVE_STEP, noteMinL, noteMaxL - sc.width + 1.0f);
			}
		}

		for (const auto id : selectedTimeSkips)
		{
			const auto it = score.timeSkips.find(id);
			if (it == score.timeSkips.end()) continue;
			TimeSkip &ts = it->second;
			if (ts.lane < middleLane)
			{
				ts.lane = std::clamp(ts.lane + NOTE_TANDEM_MOVE_STEP, noteMinL, noteMaxL - ts.width + 1.0f);
			}
			else if (ts.lane > middleLane)
			{
				ts.lane = std::clamp(ts.lane - NOTE_TANDEM_MOVE_STEP, noteMinL, noteMaxL - ts.width + 1.0f);
			}
		}

		for (const auto id : selectedHiders)
		{
			const auto it = score.hiders.find(id);
			if (it == score.hiders.end()) continue;
			Hider &h = it->second;
			if (h.lane < middleLane)
			{
				h.lane = std::clamp(h.lane + NOTE_TANDEM_MOVE_STEP, noteMinL, noteMaxL - h.width + 1.0f);
			}
			else if (h.lane > middleLane)
			{
				h.lane = std::clamp(h.lane - NOTE_TANDEM_MOVE_STEP, noteMinL, noteMaxL - h.width + 1.0f);
			}
		}

		pushHistory("Clamp selection", prev, score);
	}

	void ScoreContext::spreadSelection()
	{
		float minLane = 9999.0f;
		float maxLane = -9999.0f;
		bool found = false;

		for (const auto id : selectedNotes)
		{
			const auto it = score.notes.find(id);
			if (it == score.notes.end()) continue;
			minLane = std::min(minLane, it->second.lane);
			maxLane = std::max(maxLane, it->second.lane);
			found = true;
		}

		for (const auto id : selectedSpeedChanges)
		{
			const auto it = score.speedChanges.find(id);
			if (it == score.speedChanges.end()) continue;
			minLane = std::min(minLane, it->second.lane);
			maxLane = std::max(maxLane, it->second.lane);
			found = true;
		}

		for (const auto id : selectedTimeSkips)
		{
			const auto it = score.timeSkips.find(id);
			if (it == score.timeSkips.end()) continue;
			minLane = std::min(minLane, it->second.lane);
			maxLane = std::max(maxLane, it->second.lane);
			found = true;
		}

		for (const auto id : selectedHiders)
		{
			const auto it = score.hiders.find(id);
			if (it == score.hiders.end()) continue;
			minLane = std::min(minLane, it->second.lane);
			maxLane = std::max(maxLane, it->second.lane);
			found = true;
		}

		if (!found)
		{
			return;
		}

		const auto middleLane = (minLane + maxLane) / 2.0f;

		Score prev = score;
		const float noteMinL = (float)(MIN_LANE - 2 - score.metadata.laneExtension);
		const float noteMaxL = (float)(MAX_LANE + 2 + score.metadata.laneExtension);

		for (const auto id : selectedNotes)
		{
			const auto it = score.notes.find(id);
			if (it == score.notes.end()) continue;
			Note &note = it->second;
			if (note.lane < middleLane)
			{
				note.lane = std::clamp(note.lane - NOTE_TANDEM_MOVE_STEP, noteMinL, noteMaxL - note.width + 1.0f);
			}
			else if (note.lane > middleLane)
			{
				note.lane = std::clamp(note.lane + NOTE_TANDEM_MOVE_STEP, noteMinL, noteMaxL - note.width + 1.0f);
			}
		}

		for (const auto id : selectedSpeedChanges)
		{
			const auto it = score.speedChanges.find(id);
			if (it == score.speedChanges.end()) continue;
			SpeedChange &sc = it->second;
			if (sc.lane < middleLane)
			{
				sc.lane = std::clamp(sc.lane - NOTE_TANDEM_MOVE_STEP, noteMinL, noteMaxL - sc.width + 1.0f);
			}
			else if (sc.lane > middleLane)
			{
				sc.lane = std::clamp(sc.lane + NOTE_TANDEM_MOVE_STEP, noteMinL, noteMaxL - sc.width + 1.0f);
			}
		}

		for (const auto id : selectedTimeSkips)
		{
			const auto it = score.timeSkips.find(id);
			if (it == score.timeSkips.end()) continue;
			TimeSkip &ts = it->second;
			if (ts.lane < middleLane)
			{
				ts.lane = std::clamp(ts.lane - NOTE_TANDEM_MOVE_STEP, noteMinL, noteMaxL - ts.width + 1.0f);
			}
			else if (ts.lane > middleLane)
			{
				ts.lane = std::clamp(ts.lane + NOTE_TANDEM_MOVE_STEP, noteMinL, noteMaxL - ts.width + 1.0f);
			}
		}

		for (const auto id : selectedHiders)
		{
			const auto it = score.hiders.find(id);
			if (it == score.hiders.end()) continue;
			Hider &h = it->second;
			if (h.lane < middleLane)
			{
				h.lane = std::clamp(h.lane - NOTE_TANDEM_MOVE_STEP, noteMinL, noteMaxL - h.width + 1.0f);
			}
			else if (h.lane > middleLane)
			{
				h.lane = std::clamp(h.lane + NOTE_TANDEM_MOVE_STEP, noteMinL, noteMaxL - h.width + 1.0f);
			}
		}

		pushHistory("Spread selection", prev, score);
	}

	void ScoreContext::alignSelection()
	{
		struct TargetEntity
		{
			enum class Type { Note, SpeedChange, TimeSkip, Hider } type;
			int id;
			int tick;
			float lane;
		};

		std::vector<TargetEntity> targets;
		for (int id : selectedNotes)
		{
			const auto it = score.notes.find(id);
			if (it == score.notes.end()) continue;
			const auto &n = it->second;
			targets.push_back({ TargetEntity::Type::Note, id, n.tick, n.lane });
		}
		for (int id : selectedSpeedChanges)
		{
			const auto it = score.speedChanges.find(id);
			if (it == score.speedChanges.end()) continue;
			const auto &sc = it->second;
			targets.push_back({ TargetEntity::Type::SpeedChange, id, sc.tick, sc.lane });
		}
		for (int id : selectedTimeSkips)
		{
			const auto it = score.timeSkips.find(id);
			if (it == score.timeSkips.end()) continue;
			const auto &ts = it->second;
			targets.push_back({ TargetEntity::Type::TimeSkip, id, ts.tick, ts.lane });
		}
		for (int id : selectedHiders)
		{
			const auto it = score.hiders.find(id);
			if (it == score.hiders.end()) continue;
			const auto &h = it->second;
			targets.push_back({ TargetEntity::Type::Hider, id, h.tick, h.lane });
		}

		if (targets.size() < 3)
		{
			return;
		}

		const auto [minIt, maxIt] = std::minmax_element(targets.begin(), targets.end(), [](const auto &a, const auto &b) {
			return a.tick < b.tick;
		});

		float lowestLane = minIt->lane;
		float highestLane = maxIt->lane;
		int lowestTick = minIt->tick;
		int highestTick = maxIt->tick;

		if (lowestTick == highestTick)
		{
			return;
		}

		Score prev = score;
		for (const auto &t : targets)
		{
			if (t.tick == lowestTick || t.tick == highestTick)
			{
				continue;
			}

			float ratio = (float)(t.tick - lowestTick) / (float)(highestTick - lowestTick);
			float newLane = std::lerp(lowestLane, highestLane, ratio);

			if (t.type == TargetEntity::Type::Note)
			{
				score.notes[t.id].lane = newLane;
			}
			else if (t.type == TargetEntity::Type::SpeedChange)
			{
				score.speedChanges[t.id].lane = newLane;
			}
			else if (t.type == TargetEntity::Type::TimeSkip)
			{
				score.timeSkips[t.id].lane = newLane;
			}
			else if (t.type == TargetEntity::Type::Hider)
			{
				score.hiders[t.id].lane = newLane;
			}
		}

		pushHistory("Align selection", prev, score);
	}

	bool ScoreContext::selectionCanAlign() const
	{
		struct TargetEntity
		{
			enum class Type { Note, SpeedChange, TimeSkip, Hider } type;
			int id;
			int tick;
			float lane;
		};

		std::vector<TargetEntity> targets;
		for (int id : selectedNotes)
		{
			const auto it = score.notes.find(id);
			if (it == score.notes.end()) continue;
			const auto &n = it->second;
			targets.push_back({ TargetEntity::Type::Note, id, n.tick, n.lane });
		}
		for (int id : selectedSpeedChanges)
		{
			const auto it = score.speedChanges.find(id);
			if (it == score.speedChanges.end()) continue;
			const auto &sc = it->second;
			targets.push_back({ TargetEntity::Type::SpeedChange, id, sc.tick, sc.lane });
		}
		for (int id : selectedTimeSkips)
		{
			const auto it = score.timeSkips.find(id);
			if (it == score.timeSkips.end()) continue;
			const auto &ts = it->second;
			targets.push_back({ TargetEntity::Type::TimeSkip, id, ts.tick, ts.lane });
		}
		for (int id : selectedHiders)
		{
			const auto it = score.hiders.find(id);
			if (it == score.hiders.end()) continue;
			const auto &h = it->second;
			targets.push_back({ TargetEntity::Type::Hider, id, h.tick, h.lane });
		}

		return targets.size() >= 3;
	}

	void ScoreContext::groupSelection()
	{
		if (!selectionCanGroup())
		{
			return;
		}

		Score prev = score;
		uint8_t newSubID = score.getNextSublayerID();

		for (const auto selectedNoteID : selectedNotes)
		{
			score.notes[selectedNoteID].sublayer_id = newSubID;
		}

		for (const auto selectedSpeedChangeID : selectedSpeedChanges)
		{
			score.speedChanges[selectedSpeedChangeID].sublayer_id = newSubID;
		}

		for (const auto selectedTimeSkipID : selectedTimeSkips)
		{
			score.timeSkips[selectedTimeSkipID].sublayer_id = newSubID;
		}

		for (const auto selectedHiderID : selectedHiders)
		{
			score.hiders[selectedHiderID].sublayer_id = newSubID;
		}

		score.sublayers.emplace_back(newSubID);

		pushHistory("Group notes & speed changes", prev, score);
	}

	void ScoreContext::ungroupSelection()
	{
		Score prev = score;

		std::unordered_set<int> sublayerIDsToErase;
		for (int id : selectedNotes)
		{
			auto it = score.notes.find(id);
			if (it != score.notes.end() && it->second.sublayer_id != 0)
				sublayerIDsToErase.insert(it->second.sublayer_id);
		}
		for (int id : selectedSpeedChanges)
		{
			auto it = score.speedChanges.find(id);
			if (it != score.speedChanges.end() && it->second.sublayer_id != 0)
				sublayerIDsToErase.insert(it->second.sublayer_id);
		}
		for (int id : selectedTimeSkips)
		{
			auto it = score.timeSkips.find(id);
			if (it != score.timeSkips.end() && it->second.sublayer_id != 0)
				sublayerIDsToErase.insert(it->second.sublayer_id);
		}
		for (int id : selectedHiders)
		{
			auto it = score.hiders.find(id);
			if (it != score.hiders.end() && it->second.sublayer_id != 0)
				sublayerIDsToErase.insert(it->second.sublayer_id);
		}

		for (int sublayer_id : sublayerIDsToErase)
		{
			auto sublayer_id_it = std::ranges::find(score.sublayers, sublayer_id);
			if (sublayer_id_it != score.sublayers.end())
			{
				score.sublayers.erase(sublayer_id_it);
			}

			for (auto& [id, n] : score.notes)
				if (n.sublayer_id == sublayer_id) n.sublayer_id = 0;
			for (auto& [id, sc] : score.speedChanges)
				if (sc.sublayer_id == sublayer_id) sc.sublayer_id = 0;
			for (auto& [id, ts] : score.timeSkips)
				if (ts.sublayer_id == sublayer_id) ts.sublayer_id = 0;
			for (auto& [id, h] : score.hiders)
				if (h.sublayer_id == sublayer_id) h.sublayer_id = 0;
		}

		pushHistory("Ungroup notes & speed changes", prev, score);
	}

	void ScoreContext::doubleBPM(const int currentTick)
	{
		Score prev = score;

		// The BPM strictly above the active one
		auto BPMAbove = std::ranges::upper_bound(score.tempoChanges, currentTick, {}, &Tempo::tick);

		// The BPM strictly above or spot on the active one (if the mouse is exactly on top of it)
		auto BPMBelow = std::ranges::lower_bound(score.tempoChanges, currentTick, {}, &Tempo::tick);

		// We take advantage of the fact that the BPMs are sorted ascendingly by tick
		if (BPMAbove == BPMBelow)
		{
			--BPMBelow;
		}

		// First, move all notes and BPMs above the upper BPM, if it exists
		if (BPMAbove != score.tempoChanges.end())
		{
			const int BPMAboveTick = BPMAbove->tick;
			const int BPMBelowTick = BPMBelow->tick;
			const int diff = BPMAboveTick - BPMBelowTick;

			// Move all notes above
			std::ranges::for_each(score.notes, [BPMAboveTick, BPMBelowTick, diff](auto &note)
			{
				if (note.second.tick > BPMAboveTick)
				{
					note.second.tick += diff;
				}
				else if (note.second.tick > BPMBelowTick)
				{
					note.second.tick += note.second.tick - BPMBelowTick;
				}
			});

			// Move all waypoints
			std::ranges::for_each(score.waypoints, [BPMAboveTick, BPMBelowTick, diff](auto &wp)
			{
				if (wp.tick > BPMAboveTick)
				{
					wp.tick += diff;
				}
				else if (wp.tick > BPMBelowTick)
				{
					wp.tick += wp.tick - BPMBelowTick;
				}
			});

			// Move all speed changes
			std::ranges::for_each(score.speedChanges, [BPMAboveTick, BPMBelowTick, diff](auto &sc)
			{
				if (sc.second.tick > BPMAboveTick)
				{
					sc.second.tick += diff;
				}
				else if (sc.second.tick > BPMBelowTick)
				{
					sc.second.tick += sc.second.tick - BPMBelowTick;
				}
			});

			// Move all time skips
			std::ranges::for_each(score.timeSkips, [BPMAboveTick, BPMBelowTick, diff](auto &ts)
			{
				if (ts.second.tick > BPMAboveTick)
				{
					ts.second.tick += diff;
				}
				else if (ts.second.tick > BPMBelowTick)
				{
					ts.second.tick += ts.second.tick - BPMBelowTick;
				}
			});

			// Move all hiders
			std::ranges::for_each(score.hiders, [BPMAboveTick, BPMBelowTick, diff](auto &h)
			{
				if (h.second.tick > BPMAboveTick)
				{
					h.second.tick += diff;
				}
				else if (h.second.tick > BPMBelowTick)
				{
					h.second.tick += h.second.tick - BPMBelowTick;
				}
			});

			// Move all BPMs above
			std::ranges::for_each(score.tempoChanges, [BPMAboveTick, diff](auto &bpm)
			{
				if (bpm.tick >= BPMAboveTick)
				{
					bpm.tick += diff;
				}
			});
		}
		else
		{
			const int BPMBelowTick = BPMBelow->tick;

			std::ranges::for_each(score.notes, [BPMBelowTick](auto &note)
			{
				if (note.second.tick > BPMBelowTick)
				{
					note.second.tick += note.second.tick - BPMBelowTick;
				}
			});

			std::ranges::for_each(score.waypoints, [BPMBelowTick](auto &wp)
			{
				if (wp.tick > BPMBelowTick)
				{
					wp.tick += wp.tick - BPMBelowTick;
				}
			});

			std::ranges::for_each(score.speedChanges, [BPMBelowTick](auto &sc)
			{
				if (sc.second.tick > BPMBelowTick)
				{
					sc.second.tick += sc.second.tick - BPMBelowTick;
				}
			});

			std::ranges::for_each(score.timeSkips, [BPMBelowTick](auto &ts)
			{
				if (ts.second.tick > BPMBelowTick)
				{
					ts.second.tick += ts.second.tick - BPMBelowTick;
				}
			});

			std::ranges::for_each(score.hiders, [BPMBelowTick](auto &h)
			{
				if (h.second.tick > BPMBelowTick)
				{
					h.second.tick += h.second.tick - BPMBelowTick;
				}
			});
		}

		// Update the BPM value, too, for the one below
		(*BPMBelow).bpm *= 2;

		pushHistory("Double BPM", prev, score);
	}

	void ScoreContext::halveBPM(const int currentTick)
	{
		Score prev = score;

		// The BPM strictly above the active one
		auto BPMAbove = std::ranges::upper_bound(score.tempoChanges, currentTick, {}, &Tempo::tick);

		// The BPM strictly above or spot on the active one (if the mouse is exactly on top of it)
		auto BPMBelow = std::ranges::lower_bound(score.tempoChanges, currentTick, {}, &Tempo::tick);

		// We take advantage of the fact that the BPMs are sorted ascendingly by tick
		if (BPMAbove == BPMBelow)
		{
			--BPMBelow;
		}

		// First, move all notes and BPMs above the upper BPM, if it exists
		if (BPMAbove != score.tempoChanges.end())
		{
			const int BPMAboveTick = BPMAbove->tick;
			const int BPMBelowTick = BPMBelow->tick;
			const int diff = (BPMAboveTick - BPMBelowTick) / 2;

			// Move all notes above
			std::ranges::for_each(score.notes, [BPMAboveTick, BPMBelowTick, diff](auto &note)
			{
				if (note.second.tick > BPMAboveTick)
				{
					note.second.tick -= diff;
				}
				else if (note.second.tick > BPMBelowTick)
				{
					note.second.tick -= (note.second.tick - BPMBelowTick) / 2;
				}
			});

			// Move all waypoints
			std::ranges::for_each(score.waypoints, [BPMAboveTick, BPMBelowTick, diff](auto &wp)
			{
				if (wp.tick > BPMAboveTick)
				{
					wp.tick -= diff;
				}
				else if (wp.tick > BPMBelowTick)
				{
					wp.tick -= (wp.tick - BPMBelowTick) / 2;
				}
			});

			// Move all speed changes
			std::ranges::for_each(score.speedChanges, [BPMAboveTick, BPMBelowTick, diff](auto &sc)
			{
				if (sc.second.tick > BPMAboveTick)
				{
					sc.second.tick -= diff;
				}
				else if (sc.second.tick > BPMBelowTick)
				{
					sc.second.tick -= (sc.second.tick - BPMBelowTick) / 2;
				}
			});

			// Move all time skips
			std::ranges::for_each(score.timeSkips, [BPMAboveTick, BPMBelowTick, diff](auto &ts)
			{
				if (ts.second.tick > BPMAboveTick)
				{
					ts.second.tick -= diff;
				}
				else if (ts.second.tick > BPMBelowTick)
				{
					ts.second.tick -= (ts.second.tick - BPMBelowTick) / 2;
				}
			});

			// Move all hiders
			std::ranges::for_each(score.hiders, [BPMAboveTick, BPMBelowTick, diff](auto &h)
			{
				if (h.second.tick > BPMAboveTick)
				{
					h.second.tick -= diff;
				}
				else if (h.second.tick > BPMBelowTick)
				{
					h.second.tick -= (h.second.tick - BPMBelowTick) / 2;
				}
			});

			// Move all BPMs above
			std::ranges::for_each(score.tempoChanges, [BPMAboveTick, diff](auto &bpm)
			{
				if (bpm.tick >= BPMAboveTick)
				{
					bpm.tick -= diff;
				}
			});
		}
		else
		{
			const int BPMBelowTick = BPMBelow->tick;

			std::ranges::for_each(score.notes, [BPMBelowTick](auto &note)
			{
				if (note.second.tick > BPMBelowTick)
				{
					note.second.tick -= (note.second.tick - BPMBelowTick) / 2;
				}
			});

			std::ranges::for_each(score.waypoints, [BPMBelowTick](auto &wp)
			{
				if (wp.tick > BPMBelowTick)
				{
					wp.tick -= (wp.tick - BPMBelowTick) / 2;
				}
			});

			std::ranges::for_each(score.speedChanges, [BPMBelowTick](auto &sc)
			{
				if (sc.second.tick > BPMBelowTick)
				{
					sc.second.tick -= (sc.second.tick - BPMBelowTick) / 2;
				}
			});

			std::ranges::for_each(score.timeSkips, [BPMBelowTick](auto &ts)
			{
				if (ts.second.tick > BPMBelowTick)
				{
					ts.second.tick -= (ts.second.tick - BPMBelowTick) / 2;
				}
			});

			std::ranges::for_each(score.hiders, [BPMBelowTick](auto &h)
			{
				if (h.second.tick > BPMBelowTick)
				{
					h.second.tick -= (h.second.tick - BPMBelowTick) / 2;
				}
			});
		}

		// Update the BPM value, too, for the one below
		(*BPMBelow).bpm /= 2;

		pushHistory("Halve BPM", prev, score);
	}

	void ScoreContext::estimateBPM(int startTick, int endTick, int beats, float newBpm, float originalEndBpm, int division)
	{
		Score prev = score;

		const int T1 = startTick;
		const int T2 = endTick;
		const int T2_prime = T1 + beats * TICKS_PER_BEAT;
		const int diff = T2_prime - T2;
		const float t1 = accumulateDuration(T1, TICKS_PER_BEAT, prev.tempoChanges);

		// Shift / retime notes
		for (auto& [id, note] : score.notes)
		{
			if (note.tick > T1 && note.tick < T2)
			{
				const float itemSec = accumulateDuration(note.tick, TICKS_PER_BEAT, prev.tempoChanges);
				int newTick = T1 + secsToTicks(itemSec - t1, TICKS_PER_BEAT, newBpm);
				newTick = snapTick(newTick, division);
				note.tick = std::clamp(newTick, T1, std::max(T1, T2_prime - 1));
			}
			else if (note.tick >= T2)
			{
				note.tick += diff;
			}
		}

		// Shift / retime waypoints
		for (auto& wp : score.waypoints)
		{
			if (wp.tick > T1 && wp.tick < T2)
			{
				const float itemSec = accumulateDuration(wp.tick, TICKS_PER_BEAT, prev.tempoChanges);
				int newTick = T1 + secsToTicks(itemSec - t1, TICKS_PER_BEAT, newBpm);
				newTick = snapTick(newTick, division);
				wp.tick = std::clamp(newTick, T1, std::max(T1, T2_prime - 1));
			}
			else if (wp.tick >= T2)
			{
				wp.tick += diff;
			}
		}

		// Shift / retime speed changes
		for (auto& [id, sc] : score.speedChanges)
		{
			if (sc.tick > T1 && sc.tick < T2)
			{
				const float itemSec = accumulateDuration(sc.tick, TICKS_PER_BEAT, prev.tempoChanges);
				int newTick = T1 + secsToTicks(itemSec - t1, TICKS_PER_BEAT, newBpm);
				newTick = snapTick(newTick, division);
				sc.tick = std::clamp(newTick, T1, std::max(T1, T2_prime - 1));
			}
			else if (sc.tick >= T2)
			{
				sc.tick += diff;
			}
		}

		// Shift / retime time skips
		for (auto& [id, ts] : score.timeSkips)
		{
			if (ts.tick > T1 && ts.tick < T2)
			{
				const float itemSec = accumulateDuration(ts.tick, TICKS_PER_BEAT, prev.tempoChanges);
				int newTick = T1 + secsToTicks(itemSec - t1, TICKS_PER_BEAT, newBpm);
				newTick = snapTick(newTick, division);
				ts.tick = std::clamp(newTick, T1, std::max(T1, T2_prime - 1));
			}
			else if (ts.tick >= T2)
			{
				ts.tick += diff;
			}
		}

		// Shift / retime hiders
		for (auto& [id, h] : score.hiders)
		{
			if (h.tick > T1 && h.tick < T2)
			{
				const float itemSec = accumulateDuration(h.tick, TICKS_PER_BEAT, prev.tempoChanges);
				int newTick = T1 + secsToTicks(itemSec - t1, TICKS_PER_BEAT, newBpm);
				newTick = snapTick(newTick, division);
				h.tick = std::clamp(newTick, T1, std::max(T1, T2_prime - 1));
			}
			else if (h.tick >= T2)
			{
				h.tick += diff;
			}
		}

		// Normalize holds
		for (const auto& [id, hold] : score.holdNotes)
		{
			normalizeHold(id);
		}

		// Update tempo changes
		std::vector<Tempo> newTempos;
		bool hasT1 = false;
		bool hasT2 = false;

		for (const auto& tempo : prev.tempoChanges)
		{
			if (tempo.tick < T1)
			{
				newTempos.push_back(tempo);
			}
			else if (tempo.tick == T1)
			{
				newTempos.push_back({ T1, newBpm, tempo.lane });
				hasT1 = true;
			}
			else if (tempo.tick > T1 && tempo.tick < T2)
			{
				// Discard tempo changes strictly inside the section
			}
			else if (tempo.tick == T2)
			{
				newTempos.push_back({ T2_prime, originalEndBpm, tempo.lane });
				hasT2 = true;
			}
			else // tempo.tick > T2
			{
				newTempos.push_back({ tempo.tick + diff, tempo.bpm, tempo.lane });
			}
		}

		if (!hasT1)
		{
			newTempos.push_back({ T1, newBpm });
		}
		if (!hasT2)
		{
			newTempos.push_back({ T2_prime, originalEndBpm });
		}

		std::sort(newTempos.begin(), newTempos.end(), [](const Tempo& a, const Tempo& b) {
			return a.tick < b.tick;
		});

		score.tempoChanges = std::move(newTempos);

		pushHistory("Estimate BPM", prev, score);
	}

	void ScoreContext::expandSublayerSelection()
	{
		std::unordered_set<int> sublayerIDs;
		for (const int id : selectedNotes)
		{
			const auto it = score.notes.find(id);
			if (it != score.notes.end() && it->second.sublayer_id != 0)
				sublayerIDs.insert(it->second.sublayer_id);
		}
		for (const int id : selectedSpeedChanges)
		{
			const auto it = score.speedChanges.find(id);
			if (it != score.speedChanges.end() && it->second.sublayer_id != 0)
				sublayerIDs.insert(it->second.sublayer_id);
		}
		for (const int id : selectedTimeSkips)
		{
			const auto it = score.timeSkips.find(id);
			if (it != score.timeSkips.end() && it->second.sublayer_id != 0)
				sublayerIDs.insert(it->second.sublayer_id);
		}
		for (const int id : selectedHiders)
		{
			const auto it = score.hiders.find(id);
			if (it != score.hiders.end() && it->second.sublayer_id != 0)
				sublayerIDs.insert(it->second.sublayer_id);
		}

		if (sublayerIDs.empty())
			return;

		for (const auto& n : score.notes)
			if (sublayerIDs.contains(n.second.sublayer_id)) selectedNotes.insert(n.first);
		for (const auto& sc : score.speedChanges)
			if (sublayerIDs.contains(sc.second.sublayer_id)) selectedSpeedChanges.insert(sc.first);
		for (const auto& ts : score.timeSkips)
			if (sublayerIDs.contains(ts.second.sublayer_id)) selectedTimeSkips.insert(ts.first);
		for (const auto& h : score.hiders)
			if (sublayerIDs.contains(h.second.sublayer_id)) selectedHiders.insert(h.first);
	}

	void ScoreContext::deselectSublayer(int sublayer_id)
	{
		if (sublayer_id == 0)
			return;

		for (auto it = selectedNotes.begin(); it != selectedNotes.end(); )
		{
			const auto nIt = score.notes.find(*it);
			if (nIt != score.notes.end() && nIt->second.sublayer_id == sublayer_id)
				it = selectedNotes.erase(it);
			else
				++it;
		}
		for (auto it = selectedSpeedChanges.begin(); it != selectedSpeedChanges.end(); )
		{
			const auto scIt = score.speedChanges.find(*it);
			if (scIt != score.speedChanges.end() && scIt->second.sublayer_id == sublayer_id)
				it = selectedSpeedChanges.erase(it);
			else
				++it;
		}
		for (auto it = selectedTimeSkips.begin(); it != selectedTimeSkips.end(); )
		{
			const auto tsIt = score.timeSkips.find(*it);
			if (tsIt != score.timeSkips.end() && tsIt->second.sublayer_id == sublayer_id)
				it = selectedTimeSkips.erase(it);
			else
				++it;
		}
		for (auto it = selectedHiders.begin(); it != selectedHiders.end(); )
		{
			const auto hIt = score.hiders.find(*it);
			if (hIt != score.hiders.end() && hIt->second.sublayer_id == sublayer_id)
				it = selectedHiders.erase(it);
			else
				++it;
		}
	}

	std::unordered_set<int> ScoreContext::getNotesActuallyDeleted(const std::unordered_set<int>& noteList) const
	{
		std::unordered_set<int> actuallyDeleted;
		for (const int id : noteList)
		{
			const auto it = score.notes.find(id);
			if (it == score.notes.end())
				continue;

			const Note& note = it->second;
			if (!note.isHoldStart(score.holdNotes) && !note.isHoldEnd(score.holdNotes))
			{
				actuallyDeleted.insert(id);
			}
			else if (note.isHoldStart(score.holdNotes))
			{
				if (score.holdNotes.find(note.ID) != score.holdNotes.end())
				{
					const HoldNote& hold = score.holdNotes.at(note.ID);
					actuallyDeleted.insert(hold.hold_start.ID);
					actuallyDeleted.insert(hold.hold_end.ID);
					for (const auto& step : hold.steps)
					{
						actuallyDeleted.insert(step.ID);
					}
				}
				else
				{
					actuallyDeleted.insert(id);
				}
			}
			else
			{
				actuallyDeleted.insert(note.ID);
				if (score.holdNotes.find(note.parentID) != score.holdNotes.end())
				{
					const HoldNote& hold = score.holdNotes.at(note.parentID);
					if (hold.steps.empty())
					{
						actuallyDeleted.insert(hold.hold_start.ID);
					}
				}
			}
		}
		return actuallyDeleted;
	}

	std::unordered_set<int> ScoreContext::getExpandedNotes(const std::unordered_set<int>& notesToProcess) const
	{
		std::unordered_set<int> expanded = notesToProcess;
		for (const int id : notesToProcess)
		{
			const auto it = score.notes.find(id);
			if (it == score.notes.end()) continue;
			int parentID = (it->second.parentID != -1) ? it->second.parentID : (score.holdNotes.contains(it->second.ID) ? it->second.ID : -1);
			if (parentID != -1 && score.holdNotes.contains(parentID))
			{
				const auto& hold = score.holdNotes.at(parentID);
				expanded.insert(hold.hold_start.ID);
				expanded.insert(hold.hold_end.ID);
				for (const auto& step : hold.steps)
				{
					expanded.insert(step.ID);
				}
			}
		}
		return expanded;
	}

	std::unordered_set<int> ScoreContext::getPartialSublayerIDs(const std::unordered_set<int>& notesToProcess,
	                                                            const std::unordered_set<int>& scToProcess,
	                                                            const std::unordered_set<int>& tsToProcess,
	                                                            const std::unordered_set<int>& hidersToProcess,
	                                                            bool expandHolds)
	{
		const auto& notesToCheck = expandHolds ? getExpandedNotes(notesToProcess) : notesToProcess;
		std::unordered_map<int, int> selectedCounts;
		for (const int id : notesToCheck)
		{
			const auto it = score.notes.find(id);
			if (it != score.notes.end() && it->second.sublayer_id != 0)
				selectedCounts[it->second.sublayer_id]++;
		}
		for (const int id : scToProcess)
		{
			const auto it = score.speedChanges.find(id);
			if (it != score.speedChanges.end() && it->second.sublayer_id != 0)
				selectedCounts[it->second.sublayer_id]++;
		}
		for (const int id : tsToProcess)
		{
			const auto it = score.timeSkips.find(id);
			if (it != score.timeSkips.end() && it->second.sublayer_id != 0)
				selectedCounts[it->second.sublayer_id]++;
		}
		for (const int id : hidersToProcess)
		{
			const auto it = score.hiders.find(id);
			if (it != score.hiders.end() && it->second.sublayer_id != 0)
				selectedCounts[it->second.sublayer_id]++;
		}

		std::unordered_set<int> partialSublayers;
		for (const auto& [sublayerId, selCount] : selectedCounts)
		{
			int totalCount = 0;
			for (const auto& n : score.notes)
				if (n.second.sublayer_id == sublayerId) totalCount++;
			for (const auto& sc : score.speedChanges)
				if (sc.second.sublayer_id == sublayerId) totalCount++;
			for (const auto& ts : score.timeSkips)
				if (ts.second.sublayer_id == sublayerId) totalCount++;
			for (const auto& h : score.hiders)
				if (h.second.sublayer_id == sublayerId) totalCount++;

			if (selCount < totalCount)
			{
				partialSublayers.insert(sublayerId);
			}
		}

		return partialSublayers;
	}

	void ScoreContext::ungroupPartialSublayers(const std::unordered_set<int>& notesToProcess,
	                                           const std::unordered_set<int>& scToProcess,
	                                           const std::unordered_set<int>& tsToProcess,
	                                           const std::unordered_set<int>& hidersToProcess)
	{
		const auto partialSublayers = getPartialSublayerIDs(notesToProcess, scToProcess, tsToProcess, hidersToProcess);
		if (partialSublayers.empty())
			return;

		for (auto& n : score.notes)
		{
			if (partialSublayers.contains(n.second.sublayer_id))
				n.second.sublayer_id = 0;
		}
		for (auto& sc : score.speedChanges)
		{
			if (partialSublayers.contains(sc.second.sublayer_id))
				sc.second.sublayer_id = 0;
		}
		for (auto& ts : score.timeSkips)
		{
			if (partialSublayers.contains(ts.second.sublayer_id))
				ts.second.sublayer_id = 0;
		}
		for (auto& h : score.hiders)
		{
			if (partialSublayers.contains(h.second.sublayer_id))
				h.second.sublayer_id = 0;
		}
		for (const int sublayerId : partialSublayers)
		{
			std::erase(score.sublayers, static_cast<uint8_t>(sublayerId));
		}
	}

	void ScoreContext::cutSelection()
	{
		copySelection();

		cutSelected = true;
		isCutSelectionAlreadyPasted = false;

		deleteSelection(selectedNotes, selectedSpeedChanges, selectedTimeSkips, selectedHiders);
	}

	static void stripPartialSublayersFromJSON(nlohmann::json& data, const std::unordered_set<int>& partialSublayers)
	{
		if (partialSublayers.empty())
			return;

		auto checkAndScrub = [&partialSublayers](nlohmann::json& obj) {
			if (obj.is_object() && obj.contains("sublayer_id")) {
				int subId = obj["sublayer_id"].get<int>();
				if (partialSublayers.contains(subId)) {
					obj["sublayer_id"] = 0;
				}
			}
		};

		if (data.contains("notes") && data["notes"].is_array()) {
			for (auto& n : data["notes"]) checkAndScrub(n);
		}
		if (data.contains("holds") && data["holds"].is_array()) {
			for (auto& h : data["holds"]) {
				if (h.contains("start")) checkAndScrub(h["start"]);
				if (h.contains("end")) checkAndScrub(h["end"]);
				if (h.contains("steps") && h["steps"].is_array()) {
					for (auto& st : h["steps"]) checkAndScrub(st);
				}
			}
		}
		if (data.contains("speedChanges") && data["speedChanges"].is_array()) {
			for (auto& sc : data["speedChanges"]) checkAndScrub(sc);
		}
		if (data.contains("timeSkips") && data["timeSkips"].is_array()) {
			for (auto& ts : data["timeSkips"]) checkAndScrub(ts);
		}
		if (data.contains("hiders") && data["hiders"].is_array()) {
			for (auto& hid : data["hiders"]) checkAndScrub(hid);
		}
	}

	void ScoreContext::copySelection()
	{
		if (selectedNotes.empty() && selectedSpeedChanges.empty() && selectedTimeSkips.empty() && selectedHiders.empty())
		{
			return;
		}

		copyOrCutSelected = true;
		cutSelected = false;

		std::unordered_set<int> copyableSpeedChanges = selectedSpeedChanges;

		auto minTick = INT_MAX;
		if (!selectedNotes.empty())
		{
			minTick = score.notes.at(*std::ranges::min_element(selectedNotes, [this](const int id1, const int id2)
			{
				return score.notes.at(id1).tick < score.notes.at(id2).tick;
			})).tick;
		}
		if (!copyableSpeedChanges.empty())
		{
			minTick = std::min(minTick, score.speedChanges.at(*std::ranges::min_element(copyableSpeedChanges, [this](const int id1, const int id2)
			{
				return score.speedChanges.at(id1).tick < score.speedChanges.at(id2).tick;
			})).tick);
		}
		if (!selectedTimeSkips.empty())
		{
			// Filter to only valid IDs
			std::vector<int> validTSIds;
			for (const int id : selectedTimeSkips)
			{
				if (score.timeSkips.find(id) != score.timeSkips.end())
					validTSIds.push_back(id);
			}
			if (!validTSIds.empty())
			{
				const int minTsId = *std::ranges::min_element(validTSIds, [this](const int id1, const int id2)
				{
					return score.timeSkips.at(id1).tick < score.timeSkips.at(id2).tick;
				});
				minTick = std::min(minTick, score.timeSkips.at(minTsId).tick);
			}
		}

		if (!selectedHiders.empty())
		{
			// Filter to only valid IDs
			std::vector<int> validHiderIds;
			for (const int id : selectedHiders)
			{
				if (score.hiders.find(id) != score.hiders.end())
					validHiderIds.push_back(id);
			}
			if (!validHiderIds.empty())
			{
				const int minHiderId = *std::ranges::min_element(validHiderIds, [this](const int id1, const int id2)
				{
					return score.hiders.at(id1).tick < score.hiders.at(id2).tick;
				});
				minTick = std::min(minTick, score.hiders.at(minHiderId).tick);
			}
		}

		auto data = jsonIO::serializeSelection(score, selectedNotes, copyableSpeedChanges, selectedTimeSkips, selectedHiders, minTick);

		const auto partialSublayers = getPartialSublayerIDs(selectedNotes, copyableSpeedChanges, selectedTimeSkips, selectedHiders, true);
		stripPartialSublayersFromJSON(data, partialSublayers);

		std::string clipboard{CLIPBOARD_SIGNATURE};
		clipboard.append(data.dump());
		if (onClipboardCopy)
		{
			onClipboardCopy(clipboard);
		}
		else
		{
			ImGui::SetClipboardText(clipboard.c_str());
		}
	}

	void ScoreContext::cancelPaste()
	{
		pasteData.pasting = false;
		pasteData.isFlipped = false;
	}

	void ScoreContext::doPasteData(const json &data, const bool flip)
	{
		int baseId = 1;
		pasteData.notes.clear();
		pasteData.holds.clear();
		pasteData.speedChanges.clear();

		std::unordered_set<std::string> layerNamesInData;
		std::unordered_set<int> layersInData;
		auto checkLayer = [&](const json& obj) {
			if (obj.contains("layer_name") && obj["layer_name"].is_string()) {
				layerNamesInData.insert(obj["layer_name"].template get<std::string>());
			}
			if (obj.contains("layer_id")) {
				layersInData.insert(obj["layer_id"].template get<int>());
			}
		};
		if (data.contains("notes")) for (const auto& n : data["notes"]) checkLayer(n);
		if (data.contains("holds")) for (const auto& h : data["holds"]) {
			if (h.contains("start")) checkLayer(h["start"]);
			if (h.contains("end")) checkLayer(h["end"]);
			if (h.contains("steps")) for (const auto& s : h["steps"]) checkLayer(s);
		}
		if (data.contains("speedChanges")) for (const auto& sc : data["speedChanges"]) checkLayer(sc);
		if (data.contains("timeSkips")) for (const auto& ts : data["timeSkips"]) checkLayer(ts);
		if (data.contains("hiders")) for (const auto& hid : data["hiders"]) checkLayer(hid);

		bool preserveOriginalLayers = showAllLayers || (layerNamesInData.size() > 1) || (layersInData.size() > 1);

		auto resolveLayer = [&](const json& obj, int fallbackLayer) -> int {
			if (preserveOriginalLayers) {
				if (obj.contains("layer_name") && obj["layer_name"].is_string()) {
					std::string name = obj["layer_name"].template get<std::string>();
					for (int i = 0; i < static_cast<int>(score.layers.size()); ++i) {
						if (score.layers[i].layer_name == name) {
							return i;
						}
					}
					// Copied layer name no longer exists (e.g. renamed, merged, deleted)
					// Fall back to the currently active layer!
					return fallbackLayer;
				}

				if (obj.contains("layer_id")) {
					int l = obj["layer_id"].template get<int>();
					if (l >= 0 && l < static_cast<int>(score.layers.size())) {
						return l;
					}
				}
			}
			return fallbackLayer;
		};

		if (jsonIO::arrayHasData(data, "notes"))
		{
			for (const auto &entry : data["notes"])
			{
				Note note = jsonIO::jsonToNote(entry, NoteType::Tap, score);
				note.ID = baseId++;
				note.layer_id = resolveLayer(entry, selectedLayer);
				pasteData.notes[note.ID] = note;
			}
		}

		if (jsonIO::arrayHasData(data, "holds"))
		{
			for (const auto &entry : data["holds"])
			{
				if (!entry.contains("start") || !entry.contains("end"))
				{
					continue;
				}

				Note start = jsonIO::jsonToNote(entry["start"], NoteType::HoldStart, score);
				start.ID = baseId++;
				start.layer_id = resolveLayer(entry["start"], selectedLayer);

				Note end = jsonIO::jsonToNote(entry["end"], NoteType::HoldEnd, score);
				end.ID = baseId++;
				end.parentID = start.ID;
				end.layer_id = resolveLayer(entry["end"], selectedLayer);

				HoldNote hold;

				const auto hold_start_type = jsonIO::tryGetValue<HoldStepType>(entry["start"], "hold_type", HoldStepType::Normal);
				hold.hold_start =
				{
					start.ID,
					hold_start_type,
				};
				start.setStepType(hold_start_type);
				pasteData.notes[start.ID] = start;

				const auto hold_end_type = jsonIO::tryGetValue<HoldStepType>(entry["end"], "hold_type", HoldStepType::Normal);

				hold.hold_end =
				{
					end.ID,
					hold_end_type,
				};
				end.setStepType(hold_end_type);
				pasteData.notes[end.ID] = end;

				if (entry.contains("steps"))
				{
					hold.steps.reserve(entry["steps"].size());
					for (const auto &step : entry["steps"])
					{
						Note mid = jsonIO::jsonToNote(step, NoteType::HoldMid, score);
						mid.ID = baseId++;
						mid.parentID = start.ID;
						mid.layer_id = resolveLayer(step, selectedLayer);
						std::string midType = jsonIO::tryGetValue<std::string>(step, "type", "normal");
						int stepTypeIndex = findArrayItem(midType.c_str(), holdMidStepTypes, arrayLength(holdMidStepTypes));
						mid.setStepType((HoldStepType)stepTypeIndex);
						pasteData.notes[mid.ID] = mid;

						hold.steps.push_back({mid.ID, (HoldStepType)stepTypeIndex});
					}
				}

				pasteData.holds[hold.hold_start.ID] = hold;
			}
		}

		int speedChangeID = 0;

		if (jsonIO::arrayHasData(data, "speedChanges"))
		{
			for (const auto &entry : data["speedChanges"])
			{
				SpeedChange sc{};
				sc.ID = speedChangeID++;
				sc.tick = entry["tick"];
				sc.speed = entry["speed"];
				sc.sublayer_id = entry["sublayer_id"];
				sc.lane = jsonIO::tryGetValue<float>(entry, "lane", 0.0f);
				sc.width = jsonIO::tryGetValue<float>(entry, "width", 1.0f);
				sc.interpolation = jsonIO::tryGetValue<bool>(entry, "interpolation", false);
				sc.speedProduct = jsonIO::tryGetValue<bool>(entry, "speed_product", false);
				sc.speedAddition = jsonIO::tryGetValue<bool>(entry, "speed_addition", false);
				sc.marker = jsonIO::tryGetValue<int>(entry, "marker", 0);
				sc.comment = jsonIO::tryGetValue<std::string>(entry, "comment", "");
				sc.layer_id = resolveLayer(entry, selectedLayer);

				pasteData.speedChanges[sc.ID] = sc;
			}
		}

		int timeSkipID = 0;
		pasteData.timeSkips.clear();
		if (jsonIO::arrayHasData(data, "timeSkips"))
		{
			for (const auto &entry : data["timeSkips"])
			{
				TimeSkip ts{};
				ts.ID = timeSkipID++;
				ts.tick = entry["tick"];
				ts.skip = jsonIO::tryGetValue<float>(entry, "skip", 1.0f);
				ts.sublayer_id = jsonIO::tryGetValue<uint8_t>(entry, "sublayer_id", 0);
				ts.lane = jsonIO::tryGetValue<float>(entry, "lane", 0.0f);
				ts.width = jsonIO::tryGetValue<float>(entry, "width", 1.0f);
				ts.speedProduct = jsonIO::tryGetValue<bool>(entry, "speed_product", false);
				ts.late = jsonIO::tryGetValue<bool>(entry, "late", false);
				ts.marker = jsonIO::tryGetValue<int>(entry, "marker", 0);
				ts.comment = jsonIO::tryGetValue<std::string>(entry, "comment", "");
				ts.layer_id = resolveLayer(entry, selectedLayer);

				pasteData.timeSkips[ts.ID] = ts;
			}
		}

		int hiderID = 0;
		pasteData.hiders.clear();
		if (jsonIO::arrayHasData(data, "hiders"))
		{
			for (const auto &entry : data["hiders"])
			{
				Hider h = jsonIO::jsonToHider(entry);
				h.ID = hiderID++;
				h.layer_id = resolveLayer(entry, selectedLayer);
				pasteData.hiders[h.ID] = h;
			}
		}

		if (flip)
		{
			float leftmostItemLane = 1e9f, rightmostItemLane = -1e9f;
			for (const auto &[_, note] : pasteData.notes)
			{
				leftmostItemLane = std::min((float)leftmostItemLane, note.lane);
				rightmostItemLane = std::max((float)rightmostItemLane, note.lane + note.width - 1);
			}
			for (const auto &[_, sc] : pasteData.speedChanges)
			{
				leftmostItemLane = std::min((float)leftmostItemLane, sc.lane);
				rightmostItemLane = std::max((float)rightmostItemLane, sc.lane + sc.width - 1);
			}
			for (const auto &[_, ts] : pasteData.timeSkips)
			{
				leftmostItemLane = std::min((float)leftmostItemLane, ts.lane);
				rightmostItemLane = std::max((float)rightmostItemLane, ts.lane + ts.width - 1);
			}
			for (const auto &[_, h] : pasteData.hiders)
			{
				leftmostItemLane = std::min((float)leftmostItemLane, h.lane);
				rightmostItemLane = std::max((float)rightmostItemLane, h.lane + h.width - 1);
			}

			if (leftmostItemLane != 1e9f)
			{
				float refLane = leftmostItemLane + rightmostItemLane;
				for (auto &[_, note] : pasteData.notes)
				{
					note.lane = refLane - note.lane - note.width + 1;
					note.flip();
				}
				for (auto &[_, sc] : pasteData.speedChanges)
				{
					sc.lane = refLane - sc.lane - sc.width + 1;
				}
				for (auto &[_, ts] : pasteData.timeSkips)
				{
					ts.lane = refLane - ts.lane - ts.width + 1;
				}
				for (auto &[_, h] : pasteData.hiders)
				{
					h.lane = refLane - h.lane - h.width + 1;
				}
			}
		}

		pasteData.pasting = !(pasteData.notes.empty() &&
							  pasteData.holds.empty() &&
							  pasteData.speedChanges.empty() &&
							  pasteData.timeSkips.empty() &&
							  pasteData.hiders.empty()
							  );
		pasteData.isFlipped = pasteData.pasting ? flip : false;
		if (pasteData.pasting)
		{
			// find the lane in which the cursor is in the middle of pasted notes
			float left = 1e9f, right = -1e9f;
			float leftmostNoteLane = 1e9f, rightmostNoteLane = -1e9f;
			float leftmostScLane = 1e9f, rightmostScLane = -1e9f;
			float leftmostTsLane = 1e9f, rightmostTsLane = -1e9f;
			float leftmostHiderLane = 1e9f, rightmostHiderLane = -1e9f;
			bool hasNotes = false, hasSc = false, hasTs = false, hasHider = false;

			for (const auto &[_, note] : pasteData.notes)
			{
				leftmostNoteLane = std::min((float)leftmostNoteLane, note.lane);
				rightmostNoteLane = std::max((float)rightmostNoteLane, note.lane + note.width - 1);
				left = std::min((float)left, note.lane + note.width);
				right = std::max((float)right, note.lane);
				hasNotes = true;
			}

			for (const auto &[_, sc] : pasteData.speedChanges)
			{
				leftmostScLane = std::min((float)leftmostScLane, sc.lane);
				rightmostScLane = std::max((float)rightmostScLane, sc.lane + sc.width - 1);
				left = std::min((float)left, sc.lane + sc.width);
				right = std::max((float)right, sc.lane);
				hasSc = true;
			}

			for (const auto &[_, ts] : pasteData.timeSkips)
			{
				leftmostTsLane = std::min((float)leftmostTsLane, ts.lane);
				rightmostTsLane = std::max((float)rightmostTsLane, ts.lane + ts.width - 1);
				left = std::min((float)left, ts.lane + ts.width);
				right = std::max((float)right, ts.lane);
				hasTs = true;
			}

			for (const auto &[_, h] : pasteData.hiders)
			{
				leftmostHiderLane = std::min((float)leftmostHiderLane, h.lane);
				rightmostHiderLane = std::max((float)rightmostHiderLane, h.lane + h.width - 1);
				left = std::min((float)left, h.lane + h.width);
				right = std::max((float)right, h.lane);
				hasHider = true;
			}

			float minOffset = -1e9f;
			const float minL = MIN_LANE - 2 - score.metadata.laneExtension;
			const float maxL = MAX_LANE + 2 + score.metadata.laneExtension;
			const float minModifierL = MIN_LANE - 2 - score.metadata.laneExtension;
			const float maxModifierL = MAX_LANE + 2 + score.metadata.laneExtension;

			if (hasNotes)
				minOffset = std::max(minOffset, minL - leftmostNoteLane);
			if (hasSc)
				minOffset = std::max(minOffset, minModifierL - leftmostScLane);
			if (hasTs)
				minOffset = std::max(minOffset, minModifierL - leftmostTsLane);
			if (hasHider)
				minOffset = std::max(minOffset, minModifierL - leftmostHiderLane);

			float maxOffset = 1e9f;
			if (hasNotes)
				maxOffset = std::min(maxOffset, maxL - rightmostNoteLane);
			if (hasSc)
				maxOffset = std::min(maxOffset, maxModifierL - rightmostScLane);
			if (hasTs)
				maxOffset = std::min(maxOffset, maxModifierL - rightmostTsLane);
			if (hasHider)
				maxOffset = std::min(maxOffset, maxModifierL - rightmostHiderLane);

			pasteData.minLaneOffset = (minOffset == -1e9f) ? 0 : (int)std::round(minOffset);
			pasteData.maxLaneOffset = (maxOffset == 1e9f) ? 0 : (int)std::round(maxOffset);
			if (pasteData.speedChanges.size() == 1 && pasteData.notes.empty() && pasteData.timeSkips.empty() && pasteData.hiders.empty())
			{
				pasteData.midLane = pasteData.speedChanges.begin()->second.lane;
			}
			else if (pasteData.timeSkips.size() == 1 && pasteData.notes.empty() && pasteData.speedChanges.empty() && pasteData.hiders.empty())
			{
				pasteData.midLane = pasteData.timeSkips.begin()->second.lane;
			}
			else if (pasteData.hiders.size() == 1 && pasteData.notes.empty() && pasteData.speedChanges.empty() && pasteData.timeSkips.empty())
			{
				pasteData.midLane = pasteData.hiders.begin()->second.lane;
			}
			else
			{
				pasteData.midLane = (left + right) / 2;
			}
		}
	}

	void ScoreContext::confirmPaste()
	{
		Score prev = score;

		std::unordered_map<uint8_t, uint8_t> sublayerIDMap;
		const auto getNewSublayerID = [this, &sublayerIDMap](uint8_t oldSublayerID) -> uint8_t
		{
			if (oldSublayerID == 0) return 0;
			if (sublayerIDMap.find(oldSublayerID) != sublayerIDMap.end())
			{
				return sublayerIDMap[oldSublayerID];
			}
			uint8_t newSubID = score.getNextSublayerID();
			sublayerIDMap[oldSublayerID] = newSubID;
			if (std::find(score.sublayers.begin(), score.sublayers.end(), newSubID) == score.sublayers.end())
			{
				score.sublayers.push_back(newSubID);
			}
			return newSubID;
		};

		std::unordered_map<int, int> noteIDMap;

		const auto getNewID = [this, &noteIDMap](int oldID) -> int
		{
			if (noteIDMap.find(oldID) != noteIDMap.end())
			{
				return noteIDMap[oldID];
			}
			const auto id = nextNoteID++;
			noteIDMap[oldID] = id;
			return id;
		};

		// update IDs and copy notes
		for (auto &[_, note] : pasteData.notes)
		{
			note.ID = getNewID(note.ID);
			if (note.parentID != -1)
			{
				note.parentID = getNewID(note.parentID);
			}

			note.lane += pasteData.offsetLane;
			note.tick += pasteData.offsetTicks;
			if (note.layer_id < 0 || note.layer_id >= static_cast<int>(score.layers.size()))
			{
				note.layer_id = selectedLayer;
			}
			note.sublayer_id = getNewSublayerID(note.sublayer_id);
			score.notes[note.ID] = note;
		}

		for (auto &[_, hold] : pasteData.holds)
		{
			hold.hold_start.ID = getNewID(hold.hold_start.ID);
			hold.hold_end.ID = getNewID(hold.hold_end.ID);
			for (auto &step : hold.steps)
			{
				step.ID = getNewID(step.ID);
			}

			score.holdNotes[hold.hold_start.ID] = hold;
		}

		for (auto &[_, sc] : pasteData.speedChanges)
		{
			sc.ID = nextSpeedChangeID++;
			if (sc.layer_id < 0 || sc.layer_id >= static_cast<int>(score.layers.size()))
			{
				sc.layer_id = selectedLayer;
			}
			sc.sublayer_id = getNewSublayerID(sc.sublayer_id);
			sc.lane += pasteData.offsetLane;
			sc.tick += pasteData.offsetTicks;
			score.speedChanges[sc.ID] = sc;
		}

		for (auto &[_, ts] : pasteData.timeSkips)
		{
			ts.ID = nextTimeSkipID++;
			if (ts.layer_id < 0 || ts.layer_id >= static_cast<int>(score.layers.size()))
			{
				ts.layer_id = selectedLayer;
			}
			ts.sublayer_id = getNewSublayerID(ts.sublayer_id);
			ts.lane += pasteData.offsetLane;
			ts.tick += pasteData.offsetTicks;
			score.timeSkips[ts.ID] = ts;
		}

		for (auto &[_, h] : pasteData.hiders)
		{
			h.ID = nextHiderID++;
			if (h.layer_id < 0 || h.layer_id >= static_cast<int>(score.layers.size()))
			{
				h.layer_id = selectedLayer;
			}
			h.sublayer_id = getNewSublayerID(h.sublayer_id);
			h.lane += pasteData.offsetLane;
			h.tick += pasteData.offsetTicks;
			score.hiders[h.ID] = h;
		}

		// Select newly pasted notes / speed changes / time skips / hiders
		selectedNotes.clear();
		selectedSpeedChanges.clear();
		selectedTimeSkips.clear();
		selectedHiders.clear();
		std::ranges::transform(pasteData.notes,
							   std::inserter(selectedNotes, selectedNotes.end()),
							   [this](const auto &it)
		{
			return it.second.ID;
		});

		std::ranges::transform(pasteData.speedChanges,
							   std::inserter(selectedSpeedChanges, selectedSpeedChanges.end()),
							   [this](const auto &it)
		{
			return it.second.ID;
		});

		std::ranges::transform(pasteData.timeSkips,
							   std::inserter(selectedTimeSkips, selectedTimeSkips.end()),
							   [this](const auto &it)
		{
			return it.second.ID;
		});

		std::ranges::transform(pasteData.hiders,
							   std::inserter(selectedHiders, selectedHiders.end()),
							   [this](const auto &it)
		{
			return it.second.ID;
		});

		pasteData.pasting = false;
		pasteData.isFlipped = false;
		pasteData.notes.clear();
		pasteData.holds.clear();
		pasteData.speedChanges.clear();
		pasteData.timeSkips.clear();
		pasteData.hiders.clear();

		if (cutSelected && !isCutSelectionAlreadyPasted)
		{
			isCutSelectionAlreadyPasted = true;
		}

		pushHistory("Paste notes/high-speed changes", prev, score);
	}

	void ScoreContext::paste(const bool flip)
	{
		if (pasteData.pasting)
		{
			if (flip != pasteData.isFlipped)
			{
				flipPasteData();
			}
			return;
		}

		const auto clipboardDataPtr = ImGui::GetClipboardText();
		if (!clipboardDataPtr)
		{
			return;
		}

		const std::string clipboardData(clipboardDataPtr);
		if (!startsWith(clipboardData, CLIPBOARD_SIGNATURE))
		{
			return;
		}

		doPasteData(json::parse(clipboardData.substr(strlen(CLIPBOARD_SIGNATURE))), flip);
	}

	void ScoreContext::flipPasteData()
	{
		if (!pasteData.pasting) return;

		float leftmostItemLane = 1e9f, rightmostItemLane = -1e9f;
		for (const auto &[_, note] : pasteData.notes)
		{
			leftmostItemLane = std::min((float)leftmostItemLane, note.lane);
			rightmostItemLane = std::max((float)rightmostItemLane, note.lane + note.width - 1);
		}
		for (const auto &[_, sc] : pasteData.speedChanges)
		{
			leftmostItemLane = std::min((float)leftmostItemLane, sc.lane);
			rightmostItemLane = std::max((float)rightmostItemLane, sc.lane + sc.width - 1);
		}
		for (const auto &[_, ts] : pasteData.timeSkips)
		{
			leftmostItemLane = std::min((float)leftmostItemLane, ts.lane);
			rightmostItemLane = std::max((float)rightmostItemLane, ts.lane + ts.width - 1);
		}
		for (const auto &[_, h] : pasteData.hiders)
		{
			leftmostItemLane = std::min((float)leftmostItemLane, h.lane);
			rightmostItemLane = std::max((float)rightmostItemLane, h.lane + h.width - 1);
		}

		if (leftmostItemLane != 1e9f)
		{
			float refLane = leftmostItemLane + rightmostItemLane;
			for (auto &[_, note] : pasteData.notes)
			{
				note.lane = refLane - note.lane - note.width + 1;
				note.flip();
			}
			for (auto &[_, sc] : pasteData.speedChanges)
			{
				sc.lane = refLane - sc.lane - sc.width + 1;
			}
			for (auto &[_, ts] : pasteData.timeSkips)
			{
				ts.lane = refLane - ts.lane - ts.width + 1;
			}
			for (auto &[_, h] : pasteData.hiders)
			{
				h.lane = refLane - h.lane - h.width + 1;
			}
		}

		float left = 1e9f, right = -1e9f;
		float leftmostNote = 1e9f, rightmostNote = -1e9f;
		float leftmostSc = 1e9f, rightmostSc = -1e9f;
		float leftmostTs = 1e9f, rightmostTs = -1e9f;
		float leftmostHider = 1e9f, rightmostHider = -1e9f;
		bool hasNotes = false, hasSc = false, hasTs = false, hasHider = false;

		for (const auto &[_, note] : pasteData.notes)
		{
			leftmostNote = std::min((float)leftmostNote, note.lane);
			rightmostNote = std::max((float)rightmostNote, note.lane + note.width - 1);
			left = std::min((float)left, note.lane + note.width);
			right = std::max((float)right, note.lane);
			hasNotes = true;
		}

		for (const auto &[_, sc] : pasteData.speedChanges)
		{
			leftmostSc = std::min((float)leftmostSc, sc.lane);
			rightmostSc = std::max((float)rightmostSc, sc.lane + sc.width - 1);
			left = std::min((float)left, sc.lane + sc.width);
			right = std::max((float)right, sc.lane);
			hasSc = true;
		}

		for (const auto &[_, ts] : pasteData.timeSkips)
		{
			leftmostTs = std::min((float)leftmostTs, ts.lane);
			rightmostTs = std::max((float)rightmostTs, ts.lane + ts.width - 1);
			left = std::min((float)left, ts.lane + ts.width);
			right = std::max((float)right, ts.lane);
			hasTs = true;
		}

		for (const auto &[_, h] : pasteData.hiders)
		{
			leftmostHider = std::min((float)leftmostHider, h.lane);
			rightmostHider = std::max((float)rightmostHider, h.lane + h.width - 1);
			left = std::min((float)left, h.lane + h.width);
			right = std::max((float)right, h.lane);
			hasHider = true;
		}

		float minOffset = -1e9f;
		const float minL = MIN_LANE - 2 - score.metadata.laneExtension;
		const float maxL = MAX_LANE + 2 + score.metadata.laneExtension;
		const float minModifierL = MIN_LANE - 2 - score.metadata.laneExtension;
		const float maxModifierL = MAX_LANE + 2 + score.metadata.laneExtension;

		if (hasNotes) minOffset = std::max(minOffset, minL - leftmostNote);
		if (hasSc) minOffset = std::max(minOffset, minModifierL - leftmostSc);
		if (hasTs) minOffset = std::max(minOffset, minModifierL - leftmostTs);
		if (hasHider) minOffset = std::max(minOffset, minModifierL - leftmostHider);

		float maxOffset = 1e9f;
		if (hasNotes) maxOffset = std::min(maxOffset, maxL - rightmostNote);
		if (hasSc) maxOffset = std::min(maxOffset, maxModifierL - rightmostSc);
		if (hasTs) maxOffset = std::min(maxOffset, maxModifierL - rightmostTs);
		if (hasHider) maxOffset = std::min(maxOffset, maxModifierL - rightmostHider);

		pasteData.minLaneOffset = (minOffset == -1e9f) ? 0 : (int)std::round(minOffset);
		pasteData.maxLaneOffset = (maxOffset == 1e9f) ? 0 : (int)std::round(maxOffset);
		if (pasteData.speedChanges.size() == 1 && pasteData.notes.empty() && pasteData.timeSkips.empty() && pasteData.hiders.empty())
		{
			pasteData.midLane = pasteData.speedChanges.begin()->second.lane;
		}
		else if (pasteData.timeSkips.size() == 1 && pasteData.notes.empty() && pasteData.speedChanges.empty() && pasteData.hiders.empty())
		{
			pasteData.midLane = pasteData.timeSkips.begin()->second.lane;
		}
		else if (pasteData.hiders.size() == 1 && pasteData.notes.empty() && pasteData.speedChanges.empty() && pasteData.timeSkips.empty())
		{
			pasteData.midLane = pasteData.hiders.begin()->second.lane;
		}
		else
		{
			pasteData.midLane = (left + right) / 2;
		}

		pasteData.isFlipped = !pasteData.isFlipped;
	}

	void ScoreContext::mirrorPasteData()
	{
		if (!pasteData.pasting) return;

		for (auto &[_, note] : pasteData.notes)
		{
			note.lane = MAX_LANE - note.lane - note.width + 1;
			note.flip();
		}
		for (auto &[_, sc] : pasteData.speedChanges)
		{
			sc.lane = MAX_LANE - sc.lane - sc.width + 1;
		}
		for (auto &[_, ts] : pasteData.timeSkips)
		{
			ts.lane = MAX_LANE - ts.lane - ts.width + 1;
		}
		for (auto &[_, h] : pasteData.hiders)
		{
			h.lane = MAX_LANE - h.lane - h.width + 1;
		}

		float left = 1e9f, right = -1e9f;
		float leftmostNote = 1e9f, rightmostNote = -1e9f;
		float leftmostSc = 1e9f, rightmostSc = -1e9f;
		float leftmostTs = 1e9f, rightmostTs = -1e9f;
		float leftmostHider = 1e9f, rightmostHider = -1e9f;
		bool hasNotes = false, hasSc = false, hasTs = false, hasHider = false;

		for (const auto &[_, note] : pasteData.notes)
		{
			leftmostNote = std::min((float)leftmostNote, note.lane);
			rightmostNote = std::max((float)rightmostNote, note.lane + note.width - 1);
			left = std::min((float)left, note.lane + note.width);
			right = std::max((float)right, note.lane);
			hasNotes = true;
		}

		for (const auto &[_, sc] : pasteData.speedChanges)
		{
			leftmostSc = std::min((float)leftmostSc, sc.lane);
			rightmostSc = std::max((float)rightmostSc, sc.lane + sc.width - 1);
			left = std::min((float)left, sc.lane + sc.width);
			right = std::max((float)right, sc.lane);
			hasSc = true;
		}

		for (const auto &[_, ts] : pasteData.timeSkips)
		{
			leftmostTs = std::min((float)leftmostTs, ts.lane);
			rightmostTs = std::max((float)rightmostTs, ts.lane + ts.width - 1);
			left = std::min((float)left, ts.lane + ts.width);
			right = std::max((float)right, ts.lane);
			hasTs = true;
		}

		for (const auto &[_, h] : pasteData.hiders)
		{
			leftmostHider = std::min((float)leftmostHider, h.lane);
			rightmostHider = std::max((float)rightmostHider, h.lane + h.width - 1);
			left = std::min((float)left, h.lane + h.width);
			right = std::max((float)right, h.lane);
			hasHider = true;
		}

		float minOffset = -1e9f;
		const float minL = MIN_LANE - 2 - score.metadata.laneExtension;
		const float maxL = MAX_LANE + 2 + score.metadata.laneExtension;
		const float minModifierL = MIN_LANE - 2 - score.metadata.laneExtension;
		const float maxModifierL = MAX_LANE + 2 + score.metadata.laneExtension;

		if (hasNotes) minOffset = std::max(minOffset, minL - leftmostNote);
		if (hasSc) minOffset = std::max(minOffset, minModifierL - leftmostSc);
		if (hasTs) minOffset = std::max(minOffset, minModifierL - leftmostTs);
		if (hasHider) minOffset = std::max(minOffset, minModifierL - leftmostHider);

		float maxOffset = 1e9f;
		if (hasNotes) maxOffset = std::min(maxOffset, maxL - rightmostNote);
		if (hasSc) maxOffset = std::min(maxOffset, maxModifierL - rightmostSc);
		if (hasTs) maxOffset = std::min(maxOffset, maxModifierL - rightmostTs);
		if (hasHider) maxOffset = std::min(maxOffset, maxModifierL - rightmostHider);

		pasteData.minLaneOffset = (minOffset == -1e9f) ? 0 : (int)std::round(minOffset);
		pasteData.maxLaneOffset = (maxOffset == 1e9f) ? 0 : (int)std::round(maxOffset);
		if (pasteData.speedChanges.size() == 1 && pasteData.notes.empty() && pasteData.timeSkips.empty() && pasteData.hiders.empty())
		{
			pasteData.midLane = pasteData.speedChanges.begin()->second.lane;
		}
		else if (pasteData.timeSkips.size() == 1 && pasteData.notes.empty() && pasteData.speedChanges.empty() && pasteData.hiders.empty())
		{
			pasteData.midLane = pasteData.timeSkips.begin()->second.lane;
		}
		else if (pasteData.hiders.size() == 1 && pasteData.notes.empty() && pasteData.speedChanges.empty() && pasteData.timeSkips.empty())
		{
			pasteData.midLane = pasteData.hiders.begin()->second.lane;
		}
		else
		{
			pasteData.midLane = (left + right) / 2;
		}
	}

	void ScoreContext::duplicateSelection(const bool flip)
	{
		copySelection();
		paste(flip);
	}

	void ScoreContext::shrinkSelection(Direction direction)
	{
		if ((selectedNotes.size() + selectedSpeedChanges.size() + selectedTimeSkips.size()) < 2)
		{
			return;
		}

		enum class Type
		{
			Note,
			SpeedChange,
			TimeSkip
		};

		Score prev = score;

		std::vector<std::pair<Type, int>> sortedSelection;
		for (auto noteID : selectedNotes)
		{
			const auto it = score.notes.find(noteID);
			if (it != score.notes.end() && it->second.sublayer_id == 0)
				sortedSelection.push_back({Type::Note, noteID});
		}
		for (auto scID : selectedSpeedChanges)
		{
			const auto it = score.speedChanges.find(scID);
			if (it != score.speedChanges.end() && it->second.sublayer_id == 0)
				sortedSelection.push_back({Type::SpeedChange, scID});
		}
		for (auto tsID : selectedTimeSkips)
		{
			const auto it = score.timeSkips.find(tsID);
			if (it != score.timeSkips.end() && it->second.sublayer_id == 0)
				sortedSelection.push_back({Type::TimeSkip, tsID});
		}

		if (sortedSelection.size() < 2)
		{
			return;
		}
		std::sort(sortedSelection.begin(),
				  sortedSelection.end(),
				  [this](auto a, auto b)
		{
			auto [aType, aId] = a;
			auto [bType, bId] = b;

			const int n1 = aType == Type::Note ? score.notes.at(aId).tick
				: aType == Type::SpeedChange ? score.speedChanges.at(aId).tick
				: score.timeSkips.at(aId).tick;
			const int n2 = bType == Type::Note ? score.notes.at(bId).tick
				: bType == Type::SpeedChange ? score.speedChanges.at(bId).tick
				: score.timeSkips.at(bId).tick;
			return n1 < n2;
		});

		int factor = 1; // tick increment/decrement amount
		if (direction == Direction::Up)
		{
			// start from the last note
			std::reverse(sortedSelection.begin(), sortedSelection.end());
			factor = -1;
		}

		const auto first = *sortedSelection.begin();

		const auto firstTick = first.first == Type::Note ? score.notes.at(first.second).tick
			: first.first == Type::SpeedChange ? score.speedChanges.at(first.second).tick
			: score.timeSkips.at(first.second).tick;
		for (int i = 0; i < sortedSelection.size(); ++i)
		{

			if (sortedSelection[i].first == Type::Note)
			{
				Note &note = score.notes.at(sortedSelection[i].second);
				note.tick = firstTick + (i * factor);
			}
			else if (sortedSelection[i].first == Type::SpeedChange)
			{
				SpeedChange &sc = score.speedChanges.at(sortedSelection[i].second);
				sc.tick = firstTick + (i * factor);
			}
			else
			{
				TimeSkip &ts = score.timeSkips.at(sortedSelection[i].second);
				ts.tick = firstTick + (i * factor);
			}
		}

		const std::unordered_set<int> holds = getHoldsFromSelection();
		for (const auto &hold : holds)
		{
			score.holdNotes.at(hold).sortHoldSteps(score);
		}

		pushHistory("Shrink notes", prev, score);
	}

	void ScoreContext::connectHoldsInSelection()
	{
		if (!selectionCanConnect())
		{
			return;
		}

		Score prev = score;
		Note &note1 = score.notes[*selectedNotes.begin()];
		Note &note2 = score.notes[*std::next(selectedNotes.begin())];

		// Determine correct order of notes
		Note &earlierNote = note1.getType() == NoteType::HoldEnd ? note1 : note2;
		Note &laterNote = note1.getType() == NoteType::HoldEnd ? note2 : note1;

		HoldNote &earlierHold = score.holdNotes[earlierNote.parentID];
		HoldNote &laterHold = score.holdNotes[laterNote.ID];

		// Connect both ends
		earlierHold.hold_end = laterHold.hold_end;
		laterNote.parentID = earlierHold.hold_start.ID;

		// We need to determine whether the new end will be critical
		Note &earlierHoldStart = score.notes.at(earlierHold.hold_start.ID);
		Note &laterHoldEnd = score.notes.at(score.holdNotes.at(laterNote.ID).hold_end.ID);

		// Update later note's end parent ID
		laterHoldEnd.parentID = earlierHold.hold_start.ID;

		// Copy over later note's steps
		for (auto &step : laterHold.steps)
		{
			earlierHold.steps.push_back(step);

			Note &note = score.notes.at(step.ID);
			note.parentID = earlierHold.hold_start.ID;
		}

		// Create new steps to connect both ends
		Note earlierNoteAsMid = Note(NoteType::HoldMid, earlierNote.tick, earlierNote.lane, earlierNote.width);
		earlierNoteAsMid.ID = nextNoteID++;
		earlierNoteAsMid.parentID = earlierHold.hold_start.ID;
		earlierNoteAsMid.layer_id = earlierHoldStart.layer_id;

		Note laterNoteAsMid = Note(NoteType::HoldMid, laterNote.tick, laterNote.lane, laterNote.width);
		laterNoteAsMid.ID = nextNoteID++;
		laterNoteAsMid.parentID = earlierHold.hold_start.ID;
		laterNoteAsMid.layer_id = earlierHoldStart.layer_id;

		// Insert new steps to their appropriate containers
		score.notes[earlierNoteAsMid.ID] = earlierNoteAsMid;
		score.notes[laterNoteAsMid.ID] = laterNoteAsMid;
		earlierHold.steps.push_back(
			{
				earlierNoteAsMid.ID,
				HoldStepType::Normal,
			});
		earlierHold.steps.push_back(
			{
				laterNoteAsMid.ID,
				laterHold.hold_start.step_type,
			});

		// Remove old notes
		score.notes.erase(earlierNote.ID);
		score.notes.erase(laterNote.ID);
		score.holdNotes.erase(laterHold.hold_start.ID);

		earlierHold.sortHoldSteps(score);

		selectedNotes.clear();
		selectedSpeedChanges.clear();
		selectedNotes.insert(earlierNoteAsMid.ID);
		selectedNotes.insert(laterNoteAsMid.ID);

		pushHistory("Connect holds", prev, score);
	}

	void ScoreContext::splitHoldInSelection()
	{
		if (selectedNotes.size() != 1)
		{

			return;
		}

		Score prev = score;

		Note &note = score.notes[*selectedNotes.begin()];
		if (note.getType() != NoteType::HoldMid)
		{
			return;
		}

		HoldNote &hold = score.holdNotes[note.parentID];

		int pos = hold.getHoldStepIndex(note.ID);
		if (pos == -1)
		{
			return;
		}

		Note holdStart = score.notes.at(hold.hold_start.ID);

		Note newSlideEnd = Note(NoteType::HoldEnd, note.tick, note.lane, note.width);
		newSlideEnd.ID = nextNoteID++;
		newSlideEnd.parentID = hold.hold_start.ID;
		newSlideEnd.layer_id = holdStart.layer_id;

		Note newSlideStart = Note(NoteType::HoldStart, note.tick, note.lane, note.width);
		newSlideStart.ID = nextNoteID++;
		newSlideStart.layer_id = holdStart.layer_id;

		HoldNote newHold;
		newHold.hold_end = hold.hold_end;

		Note &slideEnd = score.notes.at(hold.hold_end.ID);
		slideEnd.parentID = newSlideStart.ID;

		hold.hold_end.ID = newSlideEnd.ID;
		newHold.hold_start = {newSlideStart.ID, HoldStepType::Normal};

		// Backwards loop to avoid incorrect indices after removal
		for (int i = hold.steps.size() - 1; i > pos; i--)
		{
			HoldStep &step = hold.steps[i];
			Note &stepNote = score.notes.at(step.ID);
			stepNote.parentID = newSlideStart.ID;
			newHold.steps.push_back(step);
			hold.steps.erase(hold.steps.begin() + i);
		}

		hold.steps.pop_back();
		score.notes.erase(note.ID);

		hold.sortHoldSteps(score);
		newHold.sortHoldSteps(score);
		selectedNotes.clear();
		selectedSpeedChanges.clear();
		selectedNotes.insert(newSlideStart.ID);
		selectedNotes.insert(newSlideEnd.ID);

		score.notes[newSlideEnd.ID] = newSlideEnd;
		score.notes[newSlideStart.ID] = newSlideStart;
		score.holdNotes[newSlideStart.ID] = newHold;
		pushHistory("Split hold", prev, score);
	}

	void ScoreContext::repeatMidsInSelection(ScoreContext &context)
	{
		int selectedTickNum = 0;
		for (const auto &noteId : context.selectedNotes)
		{
			auto &note = context.score.notes.at(noteId);
			if (note.hasEase())
			{
				selectedTickNum += 1;
			}
		}
		if (selectedTickNum < 3)
		{
			return;
		}

		Score prev = score;

		Note &note = score.notes[*selectedNotes.begin()];
		if (!note.isHold(score.holdNotes) ||
			note.isHoldEnd(score.holdNotes))
		{
			return;
		}

		int holdIndex;

		if (note.getType() == NoteType::HoldMid)
		{
			holdIndex = note.parentID;
		}
		else
		{
			holdIndex = *selectedNotes.begin();
		}

		HoldNote &hold = score.holdNotes[holdIndex];

		std::vector<int> sortedSelection;

		for (const auto &noteId : context.selectedNotes)
		{
			auto &note = context.score.notes.at(noteId);
			if (note.hasEase())
			{
				sortedSelection.push_back(noteId);
			}
		}
		std::ranges::sort(sortedSelection, [this](const int a, const int b)
		{
			return score.notes[a].tick < score.notes[b].tick;
		});

		const auto &patternStart = score.notes.at(sortedSelection.front());
		const auto &patternEnd = score.notes.at(sortedSelection.back());

		const auto &holdStart = score.notes.at(hold.hold_start.ID);
		Note &holdEnd = score.notes.at(hold.hold_end.ID);

		const auto patternHeight = patternEnd.tick - patternStart.tick;

		const auto iterations = std::floor((holdEnd.tick - holdStart.tick) / patternHeight);

		float minLane = MIN_LANE - 2 - context.score.metadata.laneExtension;
		float maxLane = MAX_LANE + 2 + context.score.metadata.laneExtension + 1;

		for (int j = 1; j < sortedSelection.size(); j++)
		{
			Note &currentRep = score.notes.at(sortedSelection[j]);
			auto jPos = hold.getHoldStepIndex(currentRep.ID);

			for (int i = 1; i < iterations; i++)
			{
				const auto lane = std::clamp(currentRep.lane + i * (patternEnd.lane - patternStart.lane),
											 minLane,
											 maxLane - currentRep.width);

				if (j == sortedSelection.size() - 1 &&
					i == iterations - 1)
				{
					holdEnd.tick = currentRep.tick + patternHeight * i;
					holdEnd.lane = lane;
					holdEnd.width = currentRep.width;
					continue;
				}

				auto nextMid = Note(NoteType::HoldMid,
									currentRep.tick + patternHeight * i,
									lane,
									currentRep.width);

				nextMid.parentID = hold.hold_start.ID;
				nextMid.layer_id = currentRep.layer_id;

				nextMid.ID = nextNoteID++;
				score.notes[nextMid.ID] = nextMid;

				HoldStepType type = jPos == -1 ? hold.steps[0].step_type : hold.steps[jPos].step_type;

				const auto temp = jPos;

				if (j == sortedSelection.size() - 1)
				{
					jPos = hold.getHoldStepIndex(score.notes.at(sortedSelection[0]).ID);
				}

				jPos = temp;

				hold.steps.push_back({nextMid.ID, type});
			}
		}

		hold.sortHoldSteps(score);

		pushHistory("Repeat hold mids", prev, score);
	}

	void ScoreContext::lerpSpeedChanges(const int division)
	{
		if (selectedSpeedChanges.size() < 2)
		{
			return;
		}

		Score prev = score;

		std::vector<int> sortedSelection;
		sortedSelection.insert(sortedSelection.end(),
							   selectedSpeedChanges.begin(),
							   selectedSpeedChanges.end());
		std::sort(sortedSelection.begin(), sortedSelection.end(), [this](const int a, const int b)
		{
			return score.speedChanges[a].tick < score.speedChanges[b].tick;
		});

		float firstLane = score.speedChanges[sortedSelection[0]].lane;
		for (int i = 0; i < sortedSelection.size() - 1; i++)
		{
			const auto &first = score.speedChanges[sortedSelection[i]];
			const auto &second = score.speedChanges[sortedSelection[i + 1]];

			int currentDivision = TICKS_PER_BEAT / (division / 4);

			const auto firstDivisionTick = first.tick - first.tick % currentDivision + currentDivision;
			for (auto tick = firstDivisionTick; tick < second.tick; tick += currentDivision)
			{
				const auto t = ((float)tick - (float)first.tick) /
					((float)second.tick - (float)first.tick); // inverse lerp
				const auto speed = (float)first.speed + t * ((float)second.speed - (float)first.speed); // lerp

				// Remapping the current tick to the speed
				const auto id = nextSpeedChangeID++;
				score.speedChanges[id] = SpeedChange{
					id,
					tick,
					speed,
					selectedLayer,
					0,
					firstLane
				};
			}
		}

		pushHistory("Lerp speed changes", prev, score);
	}

	void ScoreContext::updateLaneExtension()
	{
		float reach = 0.f;
		const auto measure = [&reach](const auto &objects)
		{
			for (const auto &[_, object] : objects)
			{
				reach = std::max(reach, std::abs(object.lane - NUM_LANES / 2) / 2.f);
			}
		};
		measure(score.notes);
		measure(score.speedChanges);
		measure(score.timeSkips);
		measure(score.hiders);

		constexpr float furthestLane = BASE_OUTERMOST_LANE + MAX_LANE_EXTENSION;
		const int outermostLane = std::max(BASE_OUTERMOST_LANE + config.laneExtension,
										   static_cast<int>(std::ceil(std::min(reach, furthestLane))));

		// The timeline always shows up to lane 5, and every lane is two half lanes wide
		score.metadata.laneExtension = static_cast<uint8_t>(2 * (outermostLane - BASE_OUTERMOST_LANE - 1));
		appliedLaneExtension = config.laneExtension;
	}

	void ScoreContext::clampSelectedLayer()
	{
		const int lastLayer = std::max(0, static_cast<int>(score.layers.size()) - 1);
		selectedLayer = std::clamp(selectedLayer, 0, lastLayer);
	}

	void ScoreContext::replaceScore(Score next, const int life, const float musicOffset)
	{
		const std::string layerKey = selectedLayer >= 0 && selectedLayer < static_cast<int>(score.layers.size())
			? score.layers[selectedLayer].key : "";
		score = std::move(next);

		const auto layer = std::ranges::find(score.layers, layerKey, &Layer::key);
		if (layer != score.layers.end())
		{
			selectedLayer = static_cast<int>(layer - score.layers.begin());
		}
		clampSelectedLayer();

		const auto prune = [](std::unordered_set<int> &selection, const auto &elements)
		{
			std::erase_if(selection, [&elements](const int id) { return !elements.contains(id); });
		};
		prune(selectedNotes, score.notes);
		prune(selectedSpeedChanges, score.speedChanges);
		prune(selectedTimeSkips, score.timeSkips);
		prune(selectedHiders, score.hiders);

		updateLaneExtension();
		workingData.life = life;
		if (workingData.musicOffset != musicOffset)
		{
			workingData.musicOffset = musicOffset;
			audio.setMusicOffset(getTimeAtCurrentTick(), musicOffset);
		}
		scoreStats.calculateStats(score, cursorTick);

		UI::setWindowTitle((workingData.filename.size() ? File::getFilename(workingData.filename)
							: windowUntitled) + "*");
		upToDate = false;
	}

	void ScoreContext::afterStep()
	{
		updateLaneExtension();
		clampSelectedLayer();
		clearSelection();

		UI::setWindowTitle((workingData.filename.size()
							? File::getFilename(workingData.filename)
							: windowUntitled) +
						   "*");
		upToDate = false;

		scoreStats.calculateStats(score, cursorTick);
	}

	void ScoreContext::undo()
	{
		if (!history.hasUndo())
		{
			return;
		}

		if (takeStep)
		{
			const Score from = history.nextUndo().curr;
			takeStep(from, history.undo());
		}
		else
		{
			score = history.undo();
		}
		afterStep();
	}

	void ScoreContext::redo()
	{
		if (!history.hasRedo())
		{
			return;
		}

		if (takeStep)
		{
			const Score from = history.nextRedo().prev;
			takeStep(from, history.redo());
		}
		else
		{
			score = history.redo();
		}
		afterStep();
	}

	void ScoreContext::pushHistory(std::string_view description, const Score &prev, const Score &curr)
	{
		history.pushHistory(description, prev, curr);
		updateLaneExtension();

		UI::setWindowTitle((workingData.filename.size() ? File::getFilename(workingData.filename)
							: windowUntitled) + "*");
		scoreStats.calculateStats(score, cursorTick);

		upToDate = false;
	}

	std::string_view ScoreContext::getLastUserChange() const
	{
		return history.peekUndo();
	}

	bool ScoreContext::hasSelection() const
	{
		return selectedNotes.size() > 0 || selectedSpeedChanges.size() > 0 || selectedTimeSkips.size() > 0 || selectedHiders.size() > 0;
	}

	bool ScoreContext::hasHoldInSelection() const
	{
		for (const auto id : selectedNotes)
		{
			const Note &n = score.notes.at(id);
			if (n.isHold(score.holdNotes))
			{
				return true;
			}
		}
		return false;
	}

	std::unordered_set<int> ScoreContext::getHoldsFromSelection() const
	{
		std::unordered_set<int> holds;
		for (const auto id : selectedNotes)
		{
			const auto it = score.notes.find(id);
			if (it == score.notes.end())
				continue;
			const auto &note = it->second;
			if (note.isHoldStart(score.holdNotes))
			{
				holds.insert(note.ID);
			}
			else if (note.parentID != -1)
			{
				holds.insert(note.parentID);
			}
		}

		return holds;
	}

	ScoreContext::SelectionStats ScoreContext::getSelectionStats() const
	{
		SelectionStats stats;
		stats.modifiers = static_cast<int>(selectedSpeedChanges.size() + selectedTimeSkips.size() + selectedHiders.size());
		stats.total = static_cast<int>(selectedNotes.size()) + stats.modifiers;

		int hiddenNotes = 0;
		for (int id : selectedNotes)
		{
			auto it = score.notes.find(id);
			if (it == score.notes.end())
				continue;

			const Note& note = it->second;
			if (note.getType() == NoteType::Tap)
			{
				stats.taps++;
			}
			else if (note.getType() == NoteType::HoldEnd)
			{
				stats.ticks++;
			}
			else if (note.getType() == NoteType::HoldMid)
			{
				if (note.getStepType() == HoldStepType::Normal)
					stats.ticks++;
			}

			if (note.getStepType() == HoldStepType::Hidden)
			{
				hiddenNotes++;
			}

			if (note.isFlick())
			{
				stats.flicks++;
			}
		}

		stats.holds = static_cast<int>(getHoldsFromSelection().size());
		stats.combo = static_cast<int>(selectedNotes.size()) - hiddenNotes;
		if (stats.combo < 0) stats.combo = 0;

		stats.formattedText = IO::formatString(
			"Total: %d Combo: %d Modifiers: %d\nTaps: %d Holds: %d Ticks: %d Flicks: %d\nMikuMikuWorld for Aurora clipboard",
			stats.total, stats.combo, stats.modifiers,
			stats.taps, stats.holds, stats.ticks, stats.flicks
		);

		return stats;
	}

	void ScoreContext::normalizeHold(int holdID)
	{
		auto holdIt = score.holdNotes.find(holdID);
		if (holdIt == score.holdNotes.end())
		{
			return;
		}

		HoldNote hold = holdIt->second;
		std::vector<int> allNoteIDs;
		allNoteIDs.push_back(hold.hold_start.ID);
		for (const auto& step : hold.steps)
		{
			allNoteIDs.push_back(step.ID);
		}
		allNoteIDs.push_back(hold.hold_end.ID);

		std::vector<Note*> notesList;
		for (int nid : allNoteIDs)
		{
			auto nIt = score.notes.find(nid);
			if (nIt != score.notes.end())
			{
				if (std::find(notesList.begin(), notesList.end(), &nIt->second) == notesList.end())
				{
					notesList.push_back(&nIt->second);
				}
			}
		}

		if (notesList.size() < 2)
		{
			return;
		}

		// Separate non-skip notes from skip notes
		std::vector<Note*> nonSkipNotes;
		std::vector<Note*> skipNotes;
		for (Note* n : notesList)
		{
			if (n->getStepType() == HoldStepType::Skip)
			{
				skipNotes.push_back(n);
			}
			else
			{
				nonSkipNotes.push_back(n);
			}
		}

		if (nonSkipNotes.size() < 2)
		{
			std::stable_sort(notesList.begin(), notesList.end(), [](const Note* a, const Note* b) {
				return a->tick == b->tick ? a->lane < b->lane : a->tick < b->tick;
			});
			notesList.front()->setStepType(HoldStepType::Normal);
			notesList.back()->setStepType(HoldStepType::Normal);
			nonSkipNotes.clear();
			skipNotes.clear();
			for (Note* n : notesList)
			{
				if (n->getStepType() == HoldStepType::Skip)
					skipNotes.push_back(n);
				else
					nonSkipNotes.push_back(n);
			}
		}

		std::stable_sort(nonSkipNotes.begin(), nonSkipNotes.end(), [](const Note* a, const Note* b) {
			return a->tick == b->tick ? a->lane < b->lane : a->tick < b->tick;
		});

		Note* startNotePtr = nonSkipNotes.front();
		Note* endNotePtr = nonSkipNotes.back();

		for (Note* s : skipNotes)
		{
			s->tick = std::clamp(s->tick, startNotePtr->tick, endNotePtr->tick);
		}

		std::stable_sort(notesList.begin(), notesList.end(), [](const Note* a, const Note* b) {
			return a->tick == b->tick ? a->lane < b->lane : a->tick < b->tick;
		});

		int oldStartID = holdID;
		int newStartID = startNotePtr->ID;

		if (newStartID != oldStartID)
		{
			score.holdNotes.erase(oldStartID);
			score.holdNotes[newStartID] = hold;
			holdIt = score.holdNotes.find(newStartID);
		}

		HoldNote& curHold = holdIt->second;

		// 1. Hold Start
		Note& newStart = *startNotePtr;
		newStart.parentID = -1;
		if (!newStart.isFlick())
		{
			newStart.setType(NoteType::HoldStart);
		}
		if (newStart.getStepType() == HoldStepType::Skip)
		{
			newStart.setStepType(HoldStepType::Normal);
		}
		curHold.hold_start.ID = newStart.ID;
		curHold.hold_start.step_type = newStart.getStepType();

		// 2. Hold End
		Note& newEnd = *endNotePtr;
		newEnd.parentID = newStartID;
		if (!newEnd.isFlick())
		{
			newEnd.setType(NoteType::HoldEnd);
		}
		if (newEnd.getStepType() == HoldStepType::Skip)
		{
			newEnd.setStepType(HoldStepType::Normal);
		}
		curHold.hold_end.ID = newEnd.ID;
		curHold.hold_end.step_type = newEnd.getStepType();

		// 3. Hold Mids
		curHold.steps.clear();
		for (Note* mid : notesList)
		{
			if (mid->ID == newStart.ID || mid->ID == newEnd.ID)
				continue;

			mid->parentID = newStartID;
			if (!mid->isFlick())
			{
				mid->setType(NoteType::HoldMid);
			}
			curHold.steps.push_back({ mid->ID, mid->getStepType() });
		}
	}

	double ScoreContext::getTimeAtCurrentTick() const
	{
		return accumulateDuration(cursorTick, TICKS_PER_BEAT, score.tempoChanges);
	}

	bool ScoreContext::selectionHasStep() const
	{
		return std::any_of(selectedNotes.begin(), selectedNotes.end(), [this](const auto id)
		{
			return score.notes.at(id).getType() == NoteType::HoldMid;
		});
	}

	bool ScoreContext::selectionCanConnect() const
	{
		if (selectedNotes.size() != 2)
		{
			return false;
		}

		const auto &note1 = score.notes.at(*selectedNotes.begin());
		const auto &note2 = score.notes.at(*std::next(selectedNotes.begin()));
		if (note1.tick == note2.tick)
		{
			return (note1.isHoldStart(score.holdNotes) && note2.isHoldEnd(score.holdNotes)) ||
				(note1.isHoldEnd(score.holdNotes) && note2.isHoldStart(score.holdNotes));
		}

		const auto noteTickCompareFunc = [](const Note &n1, const Note &n2)
		{
			return n1.tick < n2.tick;
		};

		const auto earlierNote = std::min(note1, note2, noteTickCompareFunc);
		const auto laterNote = std::max(note1, note2, noteTickCompareFunc);

		return earlierNote.isHoldEnd(score.holdNotes) &&
			laterNote.isHoldStart(score.holdNotes);
	}



	bool ScoreContext::selectionCanGroup() const
	{
		if (showAllLayers)
		{
			return false;
		}

		if (selectedNotes.size() < 1 || (selectedSpeedChanges.size() + selectedTimeSkips.size() + selectedHiders.size()) < 1)
		{
			return false;
		}

		int firstLayer = -1;
		for (const auto id : selectedNotes)
		{
			const auto it = score.notes.find(id);
			if (it == score.notes.end()) return false;
			const auto& note = it->second;
			if (note.sublayer_id != 0) return false;
			if (firstLayer == -1) firstLayer = note.layer_id;
			else if (firstLayer != note.layer_id) return false;
		}

		for (const auto id : selectedSpeedChanges)
		{
			const auto it = score.speedChanges.find(id);
			if (it == score.speedChanges.end()) return false;
			const auto& sc = it->second;
			if (sc.sublayer_id != 0) return false;
			if (firstLayer == -1) firstLayer = sc.layer_id;
			else if (firstLayer != sc.layer_id) return false;
		}

		for (const auto id : selectedTimeSkips)
		{
			const auto it = score.timeSkips.find(id);
			if (it == score.timeSkips.end()) return false;
			const auto& ts = it->second;
			if (ts.sublayer_id != 0) return false;
			if (firstLayer == -1) firstLayer = ts.layer_id;
			else if (firstLayer != ts.layer_id) return false;
		}

		for (const auto id : selectedHiders)
		{
			const auto it = score.hiders.find(id);
			if (it == score.hiders.end()) return false;
			const auto& h = it->second;
			if (h.sublayer_id != 0) return false;
			if (firstLayer == -1) firstLayer = h.layer_id;
			else if (firstLayer != h.layer_id) return false;
		}

		return true;
	}

	bool ScoreContext::selectionCanUngroup() const
	{
		return std::ranges::any_of(selectedNotes,
								   [](const auto &note)
		{
			return note.sublayer_id;
		},
								   noteIDToNoteProjection)
			||
			std::ranges::any_of(selectedSpeedChanges,
								[](const auto &speed_change)
		{
			return speed_change.sublayer_id;
		},
								speedChangeIDToSpeedChangeProjection)
			||
			std::ranges::any_of(selectedTimeSkips,
								[](const auto &time_skip)
		{
			return time_skip.sublayer_id;
		},
								[this](const int id) {
									const auto it = score.timeSkips.find(id);
									return it != score.timeSkips.end() ? it->second : TimeSkip{};
								})
			||
			std::ranges::any_of(selectedHiders,
								[](const auto &hider)
		{
			return hider.sublayer_id;
		},
								[this](const int id) {
									const auto it = score.hiders.find(id);
									return it != score.hiders.end() ? it->second : Hider{};
								})
			;
	}

	bool ScoreContext::isNoteSelected(const Note &note) const
	{
		return selectedNotes.find(note.ID) != selectedNotes.end();
	}

	void ScoreContext::selectAll()
	{
		selectedNotes.clear();
		for (auto &it : score.notes)
		{
			selectedNotes.insert(it.first);
		}
		selectedSpeedChanges.clear();
		for (auto &it : score.speedChanges)
		{
			selectedSpeedChanges.insert(it.first);
		}
		selectedTimeSkips.clear();
		for (auto &it : score.timeSkips)
		{
			selectedTimeSkips.insert(it.first);
		}
		selectedHiders.clear();
		for (auto &it : score.hiders)
		{
			selectedHiders.insert(it.first);
		}
	}

	void ScoreContext::clearSelection()
	{
		selectedNotes.clear();
		selectedSpeedChanges.clear();
		selectedTimeSkips.clear();
		selectedHiders.clear();
	}

	ScoreMetadata EditorScoreData::toScoreMetadata() const
	{
		return
		{
			musicFilename,
			musicOffset,
			0, // The lane extension is handled separately
			life
		};
	}
}
