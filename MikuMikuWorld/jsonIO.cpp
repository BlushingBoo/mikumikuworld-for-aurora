#include "JsonIO.h"

using namespace nlohmann;

namespace jsonIO
{
	size_t getIndexOfElemFromSonolusDataArray(const nlohmann::json &sonolusDataArray, std::string_view key)
	{
		if (!sonolusDataArray.is_array())
		{
			throw std::runtime_error("Error: Expected a Sonolus JSON data array but got something else instead");
		}

		for (size_t i = 0; i < sonolusDataArray.size(); i++)
		{
			if (sonolusDataArray[i].contains("name") &&
				sonolusDataArray[i]["name"].template get<decltype(key)>() == key)
			{
				return i;
			}
		}

		return -1;
	}

	mmw::Note jsonToNote(const json &data, mmw::NoteType type, mmw::Score &score)
	{
		mmw::Note note(type);

		note.tick = tryGetValue<int>(data, "tick", 0);
		note.lane = tryGetValue<float>(data, "lane", 0);
		note.width = tryGetValue<float>(data, "width", 1);
		note.earlyWindowShortenType = tryGetValue<mmw::ShortenToWindowType>(data, "earlyWindowShortenType", mmw::ShortenToWindowType::None);
		note.sublayer_id = tryGetValue<uint8_t>(data, "sublayer_id", 0);
		note.customSoundEffect = tryGetValue<mmw::CustomSoundEffect>(data, "customSoundEffect", mmw::CustomSoundEffect::Default);
		note.connectorSfx = tryGetValue<mmw::CustomSoundEffect>(data, "connectorSfx", mmw::CustomSoundEffect::Default);
		note.marker = tryGetValue<int>(data, "marker", 0);
		note.comment = tryGetValue<std::string>(data, "comment", "");

		auto flickString = tryGetValue<std::string>(data, "flick", "none");
		if (flickString != "none")
		{
			std::ranges::transform(flickString, flickString.begin(), ::tolower);

			if (flickString == "up")
			{
				note.setType(mmw::NoteType::FlickUp);
			}
			else if (flickString == "down")
			{
				note.setType(mmw::NoteType::FlickDown);
			}
			else if (flickString == "left")
			{
				note.setType(mmw::NoteType::FlickLeft);
			}
			else if (flickString == "right")
			{
				note.setType(mmw::NoteType::FlickRight);
			}
		}

		return note;
	}

	static json noteToJson(const mmw::Note &note, const mmw::Score &score)
	{
		json data;
		data["tick"] = note.tick;
		data["lane"] = note.lane;
		data["width"] = note.width;
		data["earlyWindowShortenType"] = note.earlyWindowShortenType;
		data["sublayer_id"] = note.sublayer_id;
		data["hold_type"] = note.getStepType();
		data["customSoundEffect"] = note.customSoundEffect;
		data["connectorSfx"] = note.connectorSfx;
		if (note.marker > 0)
		{
			data["marker"] = note.marker;
			data["comment"] = note.comment;
		}

		if (!note.hasEase())
		{
			data["flick"] = mmw::flickTypes[(int)note.flick];
		}

		return data;
	}

	json serializeSelection(const mmw::Score &score,
							const std::unordered_set<int> &noteSelection,
							const std::unordered_set<int> &speedChangeSelection,
							const int baseTick)
	{
		json data, notes, holds, speedChanges;
		std::unordered_set<int> selectedNotes;
		std::unordered_set<int> selectedHolds;

		for (const int id : noteSelection)
		{
			if (score.notes.find(id) == score.notes.end())
			{
				continue;
			}

			const mmw::Note &note = score.notes.at(id);
			switch (note.getType())
			{
				case mmw::NoteType::Tap:
					selectedNotes.insert(note.ID);
					break;

				case mmw::NoteType::HoldStart:
					selectedHolds.insert(note.ID);
					break;

				case mmw::NoteType::HoldMid:
				case mmw::NoteType::HoldEnd:
					selectedHolds.insert(note.parentID);
					break;

				default:
					break;
			}

			// Manage flicks
			if (note.isFlick())
			{
				if (note.parentID == -1)
				{
					if (note.isHoldStart(score.holdNotes))
					{
						// Flick start
						selectedHolds.insert(note.ID);
					}
					else
					{
						// Standalone flick
						selectedNotes.insert(note.ID);
					}
				}
				else
				{
					// Non-start hold note
					selectedHolds.insert(note.parentID);
				}
			}
		}

		for (const int id : selectedNotes)
		{
			const mmw::Note &note = score.notes.at(id);
			json data = noteToJson(note, score);
			data["tick"] = note.tick - baseTick;

			notes.push_back(data);
		}

		for (const int id : speedChangeSelection)
		{
			const mmw::SpeedChange &sc = score.speedChanges.at(id);
			json scData;
			scData["tick"] = sc.tick - baseTick;
			scData["speed"] = sc.speed;
			scData["sublayer_id"] = sc.sublayer_id;
			scData["lane"] = sc.lane;
			scData["width"] = sc.width;
			scData["interpolation"] = sc.interpolation;
			if (sc.marker > 0)
			{
				scData["marker"] = sc.marker;
			}
			if (!sc.comment.empty())
			{
				scData["comment"] = sc.comment;
			}

			speedChanges.push_back(scData);
		}

		for (const int id : selectedHolds)
		{
			const mmw::HoldNote &hold = score.holdNotes.at(id);
			const mmw::Note &start = score.notes.at(hold.hold_start.ID);
			const mmw::Note &end = score.notes.at(hold.hold_end.ID);

			json holdData, stepsArray;

			json holdStart = noteToJson(start, score);
			holdStart["tick"] = start.tick - baseTick;

			for (const auto &step : hold.steps)
			{
				const mmw::Note &mid = score.notes.at(step.ID);
				json stepData = noteToJson(mid, score);
				stepData["tick"] = mid.tick - baseTick;
				stepData["type"] = mmw::holdMidStepTypes[(int)step.step_type];

				stepsArray.push_back(stepData);
			}

			json holdEnd = noteToJson(end, score);
			holdEnd["tick"] = end.tick - baseTick;

			holdData["start"] = holdStart;
			holdData["steps"] = stepsArray;
			holdData["end"] = holdEnd;
			holds.push_back(holdData);
		}

		data["notes"] = notes;
		data["holds"] = holds;
		data["speedChanges"] = speedChanges;

		return data;
	}
}
