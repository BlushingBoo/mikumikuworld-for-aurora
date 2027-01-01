#include "LiveConvert.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <set>

namespace MikuMikuWorld::Live
{
	using json = nlohmann::json;
	using EditorScore = Converter::EditorScore;

	double exact(float value)
	{
		if (!std::isfinite(value))
			return 0;
		char buffer[32];
		const auto end = std::to_chars(buffer, buffer + sizeof(buffer), value).ptr;
		double out{};
		std::from_chars(buffer, end, out);
		return out;
	}

	namespace
	{
		constexpr const char* FLICKS[]{ "none", "left", "right", "up", "down" };
		constexpr const char* STEPS[]{ "normal", "hidden", "skip" };
		/// @brief Farther than any song, but still safe to calculate with
		constexpr double LAST_TICK = 50'000'000;
		constexpr double LANE_LIMIT = 1000;

		json toLane(float lane) { return toJson((exact(lane) - NUM_LANES / 2) / 2); }
		float fromLane(const json& o)
		{
			return static_cast<float>(std::clamp(number(o, "lane"), -LANE_LIMIT, LANE_LIMIT) * 2 + NUM_LANES / 2);
		}
		int whole(const json& o, const char* key, double min, double max)
		{
			return static_cast<int>(std::lround(std::clamp(number(o, key), min, max)));
		}
		float real(const json& o, const char* key, double otherwise, double limit = 1e6)
		{
			return static_cast<float>(std::clamp(number(o, key, otherwise), -limit, limit));
		}

		template <typename T>
		std::vector<const T*> sorted(const std::unordered_map<int, T>& elements)
		{
			std::vector<const T*> out;
			out.reserve(elements.size());
			for (const auto& [_, element] : elements)
				out.push_back(&element);
			std::ranges::sort(out, {}, [](const T* element) { return element->ID; });
			return out;
		}

		/// @brief What an object that lies on a layer has in common with the others
		template <typename T>
		json grouped(const T& element, const char* kind, Id id, int layers)
		{
			return { { "id", id },
				     { "kind", kind },
				     { "tick", element.tick },
				     { "lane", toLane(element.lane) },
				     { "layer", std::clamp(element.layer_id, 0, std::max(0, layers - 1)) },
				     { "sub", element.sublayer_id },
				     { "marker", element.marker },
				     { "comment", element.comment } };
		}
		template <typename T>
		void setGrouped(T& element, const json& o, int id, int layers)
		{
			element.ID = id;
			element.tick = whole(o, "tick", 0, LAST_TICK);
			element.lane = fromLane(o);
			element.layer_id = whole(o, "layer", 0, std::max(0, layers - 1));
			element.sublayer_id = static_cast<uint8_t>(whole(o, "sub", 0, 255));
			element.marker = whole(o, "marker", 0, 3);
			element.comment = text(o, "comment");
		}

		/// @brief The element as it is now, for what only this editor knows about it
		template <typename T>
		T existing(const std::unordered_map<int, T>& elements, int id)
		{
			const auto it = elements.find(id);
			return it == elements.end() ? T{} : it->second;
		}
	}

	Id Converter::liveOf(Numbers& numbers, int local, bool isNote)
	{
		const auto it = numbers.live.find(local);
		if (it != numbers.live.end())
			return it->second;
		const Id id = newId(isNote);
		numbers.live[local] = id;
		numbers.local[id] = local;
		numbers.highest = std::max(numbers.highest, local);
		return id;
	}

	int Converter::localOf(Numbers& numbers, Id live, int& next)
	{
		const auto it = numbers.local.find(live);
		if (it != numbers.local.end())
			return it->second;
		next = std::max(next, numbers.highest + 1);
		const int local = next++;
		numbers.local[live] = local;
		numbers.live[local] = live;
		numbers.highest = std::max(numbers.highest, local);
		return local;
	}

	void Converter::raiseCounters() const
	{
		nextNoteID = std::max(nextNoteID, notes.highest + 1);
		nextSpeedChangeID = std::max(nextSpeedChangeID, speedChanges.highest + 1);
		nextTimeSkipID = std::max(nextTimeSkipID, timeSkips.highest + 1);
		nextHiderID = std::max(nextHiderID, hiders.highest + 1);
	}

	int Converter::toLife(double life) { return static_cast<int>(std::lround(std::clamp(life, 0.0, 1e6))); }

	void Converter::mendLayerKeys(EditorScore& score)
	{
		std::set<std::string> keys;
		for (auto& layer : score.layers)
			while (layer.key.empty() || !keys.insert(layer.key).second)
				layer.key = MikuMikuWorld::Layer::makeKey();
	}

	Score Converter::toLive(const EditorScore& score, double life, double musicOffset,
	                        const std::vector<const Score*>& known)
	{
		Score out;
		out.life = life;
		out.musicOffset = musicOffset;
		for (const auto& layer : score.layers)
			out.layers.push_back({ layer.key, layer.layer_name, layer.note_speed });
		const int layers = static_cast<int>(score.layers.size());

		const Score* last = known.empty() ? nullptr : known.front();
		const auto add = [&out, last](json o)
		{
			const Id id = o["id"].get<Id>();
			const Obj* old = last ? last->objs.get(id) : nullptr;
			out.objs.set(id, old && **old == o ? *old : std::make_shared<const json>(std::move(o)));
		};

		struct Piece
		{
			Id hold;
			const char* role;
			HoldStepType step;
		};
		std::unordered_map<int, Piece> pieces;
		std::vector<const HoldNote*> holds;
		for (const auto& [_, hold] : score.holdNotes)
			if (score.notes.contains(hold.hold_start.ID) && score.notes.contains(hold.hold_end.ID))
				holds.push_back(&hold);
		std::ranges::sort(holds, {}, [](const HoldNote* hold) { return hold->hold_start.ID; });
		for (const HoldNote* hold : holds)
		{
			Hold made{ liveOf(notes, hold->hold_start.ID, true), {}, 0 };
			const auto edge = [&](int id, const char* role)
			{
				const auto step = score.notes.at(id).getStepType();
				pieces[id] = { made.start, role, step == HoldStepType::Skip ? HoldStepType::Normal : step };
			};
			edge(hold->hold_start.ID, "start");
			for (const auto& step : hold->steps)
			{
				if (!score.notes.contains(step.ID))
					continue;
				made.mids.push_back(liveOf(notes, step.ID, true));
				pieces[step.ID] = { made.start, "mid", step.step_type };
			}
			made.end = liveOf(notes, hold->hold_end.ID, true);
			edge(hold->hold_end.ID, "end");
			out.holds.set(made.start, std::move(made));
		}

		for (const auto* note : sorted(score.notes))
		{
			json o = grouped(*note, "note", liveOf(notes, note->ID, true), layers);
			const auto piece = pieces.find(note->ID);
			const bool inHold = piece != pieces.end();
			o["role"] = inHold ? piece->second.role : "tap";
			o["hold"] = inHold ? piece->second.hold : 0;
			o["step"] = inHold ? STEPS[static_cast<int>(piece->second.step) % 3] : "normal";
			o["flick"] = FLICKS[static_cast<int>(note->flick) % 5];
			o["shorten"] = static_cast<int>(note->earlyWindowShortenType);
			o["sfx"] = toSfxInt(note->customSoundEffect);
			o["connSfx"] = toSfxInt(note->connectorSfx);
			o["invertSim"] = !note->hasLine;
			add(std::move(o));
		}
		for (const auto* sc : sorted(score.speedChanges))
		{
			json o = grouped(*sc, "speed", liveOf(speedChanges, sc->ID, false), layers);
			o["speed"] = toJson(exact(sc->speed));
			o["ease"] = sc->interpolation;
			o["add"] = sc->speedAddition;
			o["width"] = toJson(exact(sc->width));
			add(std::move(o));
		}
		for (const auto* ts : sorted(score.timeSkips))
		{
			json o = grouped(*ts, "skip", liveOf(timeSkips, ts->ID, false), layers);
			o["skip"] = toJson(exact(ts->skip));
			o["product"] = ts->speedProduct;
			o["late"] = ts->late;
			o["width"] = toJson(exact(ts->width));
			add(std::move(o));
		}
		for (const auto* h : sorted(score.hiders))
		{
			json o = grouped(*h, "hider", liveOf(hiders, h->ID, false), layers);
			o["connector"] = h->isConnector;
			o["opacity"] = h->opacity;
			o["ease"] = h->interpolation;
			o["mult"] = h->opacityMultiplication;
			o["width"] = toJson(exact(h->width));
			add(std::move(o));
		}

		// The rest has no numbers here, so it is recognized by where it is
		std::vector<json> places;
		for (const auto& tempo : score.tempoChanges)
			places.push_back({ { "kind", "bpm" }, { "tick", tempo.tick }, { "lane", toJson(tempo.lane) }, { "bpm", toJson(exact(tempo.bpm)) } });
		std::vector<std::pair<double, double>> sigs;
		for (const auto& [measure, ts] : score.timeSignatures)
			sigs.emplace_back(measure, double(ts.numerator) / std::max(1, ts.denominator) * 4 * TICKS_PER_BEAT);
		for (const auto& [measure, ts] : score.timeSignatures)
			places.push_back({ { "kind", "sig" }, { "tick", toJson(measureToTick(sigs, measure)) }, { "lane", toJson(ts.lane) },
			                   { "measure", measure }, { "num", ts.numerator }, { "den", ts.denominator } });
		for (const auto& waypoint : score.waypoints)
			places.push_back({ { "kind", "wp" }, { "tick", waypoint.tick }, { "lane", toJson(waypoint.lane) }, { "name", waypoint.waypoint_name } });

		std::unordered_set<Id> taken;
		const auto match = [&](const Score& chart, auto&& alike)
		{
			for (auto& place : places)
			{
				if (place.contains("id"))
					continue;
				for (const auto& [id, o] : chart.objs)
				{
					if (id < OTHER_ID_BASE || taken.contains(id) || text(*o, "kind") != place["kind"].get_ref<const std::string&>() ||
					    !alike(place, *o))
						continue;
					place["id"] = id;
					taken.insert(id);
					break;
				}
			}
		};
		const auto same = [](const json& a, const json& b, const char* key) { return a.contains(key) && b.contains(key) && a[key] == b[key]; };
		for (const Score* chart : known)
		{
			// Only tempos, time signatures and waypoints, as the others would make this slow
			Score few;
			for (const auto& [id, o] : chart->objs)
				if (!isGrouped(*o))
					few.objs.set(id, o);
			match(few, [&](const json& a, const json& b) { return a["kind"] == "sig" ? same(a, b, "measure") : same(a, b, "tick") && (a["kind"] == "bpm" || same(a, b, "name")); });
			match(few, [&](const json& a, const json& b) { return a["kind"] == "wp" && same(a, b, "tick"); });
			match(few, [&](const json& a, const json& b) { return a["kind"] == "wp" && same(a, b, "name"); });
		}
		for (auto& place : places)
		{
			if (!place.contains("id"))
				place["id"] = newId(false);
			add(std::move(place));
		}
		return out;
	}

	EditorScore Converter::toEditor(const Score& live, const EditorScore& current)
	{
		EditorScore out{ false };
		out.metadata = current.metadata;
		out.metadata.life = toLife(live.life);
		out.metadata.musicOffset = static_cast<float>(live.musicOffset);

		for (const auto& l : live.layers)
		{
			const auto old = std::ranges::find(current.layers, l.key, &MikuMikuWorld::Layer::key);
			out.layers.push_back({ l.name, l.speed, old != current.layers.end() && old->hidden, l.key });
		}
		const int layers = static_cast<int>(out.layers.size());

		struct Piece
		{
			int hold;
			NoteType type;
		};
		std::unordered_map<Id, Piece> pieces;
		const auto noteStep = [&live](Id id)
		{
			const Obj* o = live.objs.get(id);
			const std::string step = o ? text(**o, "step") : "";
			return step == "hidden" ? HoldStepType::Hidden : step == "skip" ? HoldStepType::Skip : HoldStepType::Normal;
		};
		const auto isFreeNote = [&](Id id)
		{
			const Obj* o = live.objs.get(id);
			return o && text(**o, "kind") == "note" && !pieces.contains(id);
		};
		for (const auto& [_, h] : live.holds)
		{
			if (h.start == h.end || !isFreeNote(h.start) || !isFreeNote(h.end))
				continue;
			const auto edge = [&noteStep](Id id) { return noteStep(id) == HoldStepType::Hidden ? HoldStepType::Hidden : HoldStepType::Normal; };
			HoldNote hold;
			hold.hold_start = { localOf(notes, h.start, nextNoteID), edge(h.start) };
			const int start = hold.hold_start.ID;
			pieces[h.start] = { start, NoteType::HoldStart };
			pieces[h.end] = { start, NoteType::HoldEnd };
			for (const Id mid : h.mids)
			{
				if (!isFreeNote(mid))
					continue;
				hold.steps.push_back({ localOf(notes, mid, nextNoteID), noteStep(mid) });
				pieces[mid] = { start, NoteType::HoldMid };
			}
			hold.hold_end = { localOf(notes, h.end, nextNoteID), edge(h.end) };
			out.holdNotes[start] = std::move(hold);
		}

		std::set<uint8_t> sublayers;
		for (const auto& [id, found] : live.objs)
		{
			const json& o = *found;
			const std::string kind = text(o, "kind");
			if (isGrouped(o))
				sublayers.insert(static_cast<uint8_t>(whole(o, "sub", 0, 255)));
			if (kind == "note")
			{
				const auto piece = pieces.find(id);
				// A piece of a hold that isn't there can't be shown
				if (piece == pieces.end() && number(o, "hold") != 0)
					continue;
				const int local = localOf(notes, id, nextNoteID);
				Note note = existing(current.notes, local);
				setGrouped(note, o, local, layers);
				const std::string flick = text(o, "flick");
				const auto direction = std::ranges::find(FLICKS, flick);
				const int flickIndex = direction == std::end(FLICKS) ? 0 : static_cast<int>(direction - std::begin(FLICKS));
				HoldStepType step = piece == pieces.end() ? HoldStepType::Normal : noteStep(id);
				const NoteType type = piece == pieces.end() ? NoteType::Tap : piece->second.type;
				if (type != NoteType::HoldMid && step == HoldStepType::Skip)
					step = HoldStepType::Normal;
				// What is hidden can't be a flick in this editor
				const bool isFlick = flickIndex && step != HoldStepType::Hidden;
				note.setStepType(HoldStepType::Normal);
				note.setType(isFlick ? static_cast<NoteType>(static_cast<int>(NoteType::FlickLeft) + flickIndex - 1) : type);
				note.setStepType(step);
				note.parentID = type == NoteType::HoldMid || type == NoteType::HoldEnd ? piece->second.hold : -1;
				note.earlyWindowShortenType = static_cast<ShortenToWindowType>(whole(o, "shorten", 0, 3));
				note.customSoundEffect = fromSfxInt(whole(o, "sfx", 0, 4));
				note.connectorSfx = fromSfxInt(whole(o, "connSfx", 0, 4));
				note.hasLine = !truth(o, "invertSim");
				out.notes[local] = std::move(note);
			}
			else if (kind == "speed")
			{
				const int local = localOf(speedChanges, id, nextSpeedChangeID);
				SpeedChange sc = existing(current.speedChanges, local);
				setGrouped(sc, o, local, layers);
				sc.speed = real(o, "speed", 1);
				sc.interpolation = truth(o, "ease");
				sc.speedAddition = truth(o, "add");
				sc.width = real(o, "width", 1, LANE_LIMIT);
				out.speedChanges[local] = std::move(sc);
			}
			else if (kind == "skip")
			{
				const int local = localOf(timeSkips, id, nextTimeSkipID);
				TimeSkip ts = existing(current.timeSkips, local);
				setGrouped(ts, o, local, layers);
				ts.skip = real(o, "skip", 1);
				ts.speedProduct = truth(o, "product");
				ts.late = truth(o, "late");
				ts.width = real(o, "width", 1, LANE_LIMIT);
				out.timeSkips[local] = std::move(ts);
			}
			else if (kind == "hider")
			{
				const int local = localOf(hiders, id, nextHiderID);
				Hider h = existing(current.hiders, local);
				setGrouped(h, o, local, layers);
				h.opacity = whole(o, "opacity", -1e6, 1e6);
				h.interpolation = truth(o, "ease");
				h.isConnector = truth(o, "connector");
				h.opacityMultiplication = truth(o, "mult");
				h.width = real(o, "width", 1, LANE_LIMIT);
				out.hiders[local] = std::move(h);
			}
			else if (kind == "bpm")
			{
				out.tempoChanges.emplace_back(whole(o, "tick", 0, LAST_TICK),
				                              static_cast<float>(std::clamp(number(o, "bpm", 160), 0.01, 1e6)),
				                              number(o, "lane", Tempo::DEFAULT_LANE));
			}
			else if (kind == "sig")
			{
				const int measure = whole(o, "measure", 0, 1e6);
				out.timeSignatures[measure] = { measure, whole(o, "num", 1, 1000), whole(o, "den", 1, 1000),
					                            number(o, "lane", TimeSignature::DEFAULT_LANE) };
			}
			else if (kind == "wp")
			{
				Waypoint waypoint;
				waypoint.waypoint_name = text(o, "name");
				waypoint.tick = whole(o, "tick", 0, LAST_TICK);
				waypoint.lane = number(o, "lane", waypoint.lane);
				const auto old = std::ranges::find_if(current.waypoints, [&](const Waypoint& w)
				                                      { return w.tick == waypoint.tick && w.waypoint_name == waypoint.waypoint_name; });
				if (old != current.waypoints.end())
					waypoint.waypoint_control_position = old->waypoint_control_position;
				out.waypoints.push_back(std::move(waypoint));
			}
		}
		sublayers.erase(0);
		out.sublayers.assign(sublayers.begin(), sublayers.end());
		std::ranges::stable_sort(out.tempoChanges, {}, &Tempo::tick);
		std::ranges::stable_sort(out.waypoints, {}, &Waypoint::tick);
		// The rest of the editor counts on both being there
		if (out.tempoChanges.empty())
			out.tempoChanges.emplace_back();
		if (!out.timeSignatures.contains(0))
			out.timeSignatures[0] = { 0, 4, 4 };
		raiseCounters();
		return out;
	}

	std::vector<Id> Converter::selection(const std::unordered_set<int>& notes, const std::unordered_set<int>& speedChanges,
	                                     const std::unordered_set<int>& timeSkips, const std::unordered_set<int>& hiders,
	                                     size_t limit) const
	{
		std::vector<Id> out;
		const auto add = [&out](const Numbers& numbers, const std::unordered_set<int>& selected)
		{
			for (const int local : selected)
				if (const auto it = numbers.live.find(local); it != numbers.live.end())
					out.push_back(it->second);
		};
		add(this->notes, notes);
		add(this->speedChanges, speedChanges);
		add(this->timeSkips, timeSkips);
		add(this->hiders, hiders);
		// Always in the same order, so that a selection that stays the same looks the same
		std::ranges::sort(out);
		if (out.size() > limit)
			out.resize(limit);
		return out;
	}

	std::pair<Converter::Kind, int> Converter::find(Id id) const
	{
		const auto in = [id](const Numbers& numbers, Kind kind) -> std::pair<Kind, int>
		{
			const auto it = numbers.local.find(id);
			return it == numbers.local.end() ? std::pair{ Kind::None, 0 } : std::pair{ kind, it->second };
		};
		for (const auto& found : { in(notes, Kind::Note), in(speedChanges, Kind::SpeedChange),
		                           in(timeSkips, Kind::TimeSkip), in(hiders, Kind::Hider) })
			if (found.first != Kind::None)
				return found;
		return { Kind::None, 0 };
	}
}
