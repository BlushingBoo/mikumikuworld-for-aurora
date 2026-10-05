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
		if (data.contains("invert_simline_behaviour"))
		{
			note.hasLine = !tryGetValue<bool>(data, "invert_simline_behaviour", false);
		}
		else
		{
			note.hasLine = tryGetValue<bool>(data, "has_line", true);
		}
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
		data["layer_id"] = note.layer_id;
		if (note.layer_id >= 0 && note.layer_id < static_cast<int>(score.layers.size()))
		{
			data["layer_name"] = score.layers[note.layer_id].layer_name;
		}
		data["hold_type"] = note.getStepType();
		data["customSoundEffect"] = note.customSoundEffect;
		data["connectorSfx"] = note.connectorSfx;
		if (!note.hasLine)
		{
			data["invert_simline_behaviour"] = true;
		}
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
		return serializeSelection(score, noteSelection, speedChangeSelection, {}, {}, baseTick);
	}

	json serializeSelection(const mmw::Score &score,
							const std::unordered_set<int> &noteSelection,
							const std::unordered_set<int> &speedChangeSelection,
							const std::unordered_set<int> &timeSkipSelection,
							const std::unordered_set<int> &hiderSelection,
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
			scData["layer_id"] = sc.layer_id;
			if (sc.layer_id >= 0 && sc.layer_id < static_cast<int>(score.layers.size()))
			{
				scData["layer_name"] = score.layers[sc.layer_id].layer_name;
			}
			scData["sublayer_id"] = sc.sublayer_id;
			scData["lane"] = sc.lane;
			scData["width"] = sc.width;
			scData["interpolation"] = sc.interpolation;
			scData["speed_product"] = sc.speedProduct;
			scData["speed_addition"] = sc.speedAddition;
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

		json timeSkips;
		for (const int id : timeSkipSelection)
		{
			const mmw::TimeSkip &ts = score.timeSkips.at(id);
			json tsData;
			tsData["tick"] = ts.tick - baseTick;
			tsData["skip"] = ts.skip;
			tsData["layer_id"] = ts.layer_id;
			if (ts.layer_id >= 0 && ts.layer_id < static_cast<int>(score.layers.size()))
			{
				tsData["layer_name"] = score.layers[ts.layer_id].layer_name;
			}
			tsData["sublayer_id"] = ts.sublayer_id;
			tsData["lane"] = ts.lane;
			tsData["width"] = ts.width;
			tsData["speed_product"] = ts.speedProduct;
			tsData["late"] = ts.late;
			if (ts.marker > 0)
			{
				tsData["marker"] = ts.marker;
			}
			if (!ts.comment.empty())
			{
				tsData["comment"] = ts.comment;
			}
			timeSkips.push_back(tsData);
		}

		data["notes"] = notes;
		data["holds"] = holds;
		data["speedChanges"] = speedChanges;
		data["timeSkips"] = timeSkips;

		json hiders = json::array();
		for (const int id : hiderSelection)
		{
			if (score.hiders.find(id) != score.hiders.end())
			{
				const mmw::Hider &hider = score.hiders.at(id);
				json hData = hiderToJson(hider);
				hData["tick"] = hider.tick - baseTick;
				if (hider.layer_id >= 0 && hider.layer_id < static_cast<int>(score.layers.size()))
				{
					hData["layer_name"] = score.layers[hider.layer_id].layer_name;
				}
				hiders.push_back(hData);
			}
		}
		data["hiders"] = hiders;

		return data;
	}

	json timeSkipToJson(const mmw::TimeSkip &timeSkip)
	{
		json data;
		data["tick"] = timeSkip.tick;
		data["skip"] = timeSkip.skip;
		data["layer_id"] = timeSkip.layer_id;
		data["sublayer_id"] = timeSkip.sublayer_id;
		data["lane"] = timeSkip.lane;
		data["width"] = timeSkip.width;
		data["speed_product"] = timeSkip.speedProduct;
		data["late"] = timeSkip.late;
		if (timeSkip.marker > 0)
		{
			data["marker"] = timeSkip.marker;
		}
		if (!timeSkip.comment.empty())
		{
			data["comment"] = timeSkip.comment;
		}
		return data;
	}

	mmw::TimeSkip jsonToTimeSkip(const json &data)
	{
		mmw::TimeSkip ts;
		ts.tick = tryGetValue<int>(data, "tick", 0);
		ts.skip = tryGetValue<float>(data, "skip", 1.0f);
		ts.layer_id = tryGetValue<int>(data, "layer_id", 0);
		ts.sublayer_id = tryGetValue<uint8_t>(data, "sublayer_id", 0);
		ts.lane = tryGetValue<float>(data, "lane", 0.0f);
		ts.width = tryGetValue<float>(data, "width", 1.0f);
		ts.speedProduct = tryGetValue<bool>(data, "speed_product", false);
		ts.late = tryGetValue<bool>(data, "late", false);
		ts.marker = tryGetValue<int>(data, "marker", 0);
		ts.comment = tryGetValue<std::string>(data, "comment", "");
		return ts;
	}

	json hiderToJson(const mmw::Hider &hider)
	{
		json data;
		data["tick"] = hider.tick;
		data["opacity"] = hider.opacity;
		data["layer_id"] = hider.layer_id;
		data["sublayer_id"] = hider.sublayer_id;
		data["lane"] = hider.lane;
		data["width"] = hider.width;
		data["interpolation"] = hider.interpolation;
		data["connector"] = hider.isConnector;
		data["opacity_multiplication"] = hider.opacityMultiplication;
		if (hider.marker > 0)
		{
			data["marker"] = hider.marker;
		}
		if (!hider.comment.empty())
		{
			data["comment"] = hider.comment;
		}
		return data;
	}

	mmw::Hider jsonToHider(const json &data)
	{
		mmw::Hider h;
		h.tick = tryGetValue<int>(data, "tick", 0);
		h.opacity = tryGetValue<int>(data, "opacity", 100);
		h.layer_id = tryGetValue<int>(data, "layer_id", 0);
		h.sublayer_id = tryGetValue<uint8_t>(data, "sublayer_id", 0);
		h.lane = tryGetValue<float>(data, "lane", 0.0f);
		h.width = tryGetValue<float>(data, "width", 1.0f);
		h.interpolation = tryGetValue<bool>(data, "interpolation", false);
		h.isConnector = tryGetValue<bool>(data, "connector", false);
		h.opacityMultiplication = tryGetValue<bool>(data, "opacity_multiplication", false);
		h.marker = tryGetValue<int>(data, "marker", 0);
		h.comment = tryGetValue<std::string>(data, "comment", "");
		return h;
	}

	json serializeTimeSkips(const std::unordered_map<int, mmw::TimeSkip> &timeSkips)
	{
		json data = json::array();
		for (const auto &[id, ts] : timeSkips)
		{
			data.push_back(timeSkipToJson(ts));
		}
		return data;
	}

	json serializeHiders(const std::unordered_map<int, mmw::Hider> &hiders)
	{
		json data = json::array();
		for (const auto &[id, h] : hiders)
		{
			data.push_back(hiderToJson(h));
		}
		return data;
	}
}
