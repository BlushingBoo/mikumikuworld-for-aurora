#include "LiveModel.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>

namespace MikuMikuWorld::Live
{
	using json = nlohmann::json;

	namespace
	{
		/// @brief How many of the latest messages are kept
		constexpr size_t CHAT_LINES = 200;
		constexpr size_t MAX_BEFORE = 30;
		/// @brief Numbers this far beyond the last one are left to edits that others are just making
		constexpr Id ROOM_FOR_OTHERS = 4096;

		using Objs = OrderedMap<Obj>;
		using Holds = OrderedMap<Hold>;

		const json* find(const json& o, const char* key)
		{
			const auto it = o.find(key);
			return it == o.end() ? nullptr : &*it;
		}

		bool same(const json* a, const json* b)
		{
			return a == b || (a && b && *a == *b);
		}

		/// @brief The items of an optional list in a change
		const json& list(const json& c, const char* key)
		{
			static const json none = json::array();
			const json* found = find(c, key);
			return !found || found->is_null() ? none : *found;
		}

		const json& objectOf(const json& value)
		{
			if (!value.is_object())
				throw std::runtime_error("Not an object");
			return value;
		}

		Id toId(const json& value)
		{
			if (!value.is_number())
				throw std::runtime_error("Not an id");
			const double id = value.get<double>();
			if (!(std::abs(id) < 9e15) || id != std::floor(id))
				throw std::runtime_error("Not an id");
			return static_cast<Id>(id);
		}

		Id idOf(const json& o) { return toId(o.at("id")); }
		bool is(const json& o, const char* key, const char* value)
		{
			const json* found = find(o, key);
			return found && found->is_string() && found->get_ref<const std::string&>() == value;
		}
		bool isNote(const json& o) { return is(o, "kind", "note"); }
		bool isSkip(const json& o) { return is(o, "step", "skip"); }
		Id holdOf(const json& o) { return static_cast<Id>(number(o, "hold")); }

		Obj make(json o) { return std::make_shared<const json>(std::move(o)); }
		Obj with(const json& o, std::initializer_list<std::pair<const char*, json>> fields)
		{
			json next = o;
			for (const auto& [key, value] : fields)
				next[key] = value;
			return make(std::move(next));
		}

		/// @brief Order by tick, then by lane
		double byTickLane(const json& a, const json& b)
		{
			const double ticks = number(a, "tick") - number(b, "tick");
			return ticks != 0 ? ticks : number(a, "lane") - number(b, "lane");
		}

		/// @brief The layer as its key, since numbers shift when layers come and go
		json loosen(const Score& s, const json& o)
		{
			json out = o;
			if (isGrouped(o))
			{
				const double layer = number(o, "layer", -1);
				out["layer"] = layer >= 0 && layer < s.layers.size() ? s.layers[static_cast<size_t>(layer)].key : "";
			}
			return out;
		}

		bool sameKeys(const std::vector<Layer>& a, const std::vector<Layer>& b)
		{
			return std::ranges::equal(a, b, {}, &Layer::key, &Layer::key);
		}

		const Layer* byKey(const std::vector<Layer>& layers, const std::string& key)
		{
			const auto it = std::ranges::find(layers, key, &Layer::key);
			return it == layers.end() ? nullptr : &*it;
		}

		json diffLayers(const std::vector<Layer>& from, const std::vector<Layer>& to, const std::vector<Layer>& now)
		{
			json add = json::array(), del = json::array(), set = json::array(), order = json::array();
			std::vector<std::string> expected;
			for (const auto& l : from)
			{
				if (byKey(to, l.key))
					expected.push_back(l.key);
				else if (byKey(now, l.key))
					del.push_back(l.key);
			}
			for (const auto& l : to)
			{
				order.push_back(l.key);
				const Layer* a = byKey(from, l.key);
				const Layer* n = byKey(now, l.key);
				if (!a)
					expected.push_back(l.key);
				if (!a && !n)
					add.push_back({ { "key", l.key }, { "name", l.name }, { "speed", l.speed } });
				if (!a || !n)
					continue;
				json fields = json::object();
				if (a->name != l.name && a->name == n->name)
					fields["name"] = l.name;
				if (a->speed != l.speed && a->speed == n->speed)
					fields["speed"] = l.speed;
				if (!fields.empty())
					set.push_back(json::array({ l.key, fields }));
			}
			json out = json::object();
			if (!add.empty())
				out["add"] = std::move(add);
			if (!del.empty())
				out["del"] = std::move(del);
			if (!set.empty())
				out["set"] = std::move(set);
			// Where a new layer goes, or that some have traded places
			if (!std::ranges::equal(to, expected, {}, &Layer::key))
				out["order"] = std::move(order);
			return out;
		}

		std::string asText(const json* value, const std::string& otherwise)
		{
			return !value || value->is_null() ? otherwise : value->is_string() ? value->get<std::string>() : value->dump();
		}

		std::vector<Layer> changeLayers(const std::vector<Layer>& old, const json& c)
		{
			std::vector<Layer> out = old;
			const auto free = [&out](const std::string& name, const std::string& key)
			{
				std::string n = name;
				for (int i = 1; std::ranges::any_of(out, [&](const Layer& l) { return l.key != key && l.name == n; }); ++i)
					n = name + " (" + std::to_string(i) + ")";
				return n;
			};
			for (const auto& l : list(c, "add"))
			{
				const std::string key = objectOf(l).at("key").get<std::string>();
				if (!byKey(out, key))
					out.push_back({ key, free(asText(find(l, "name"), ""), key), asText(find(l, "speed"), "") });
			}
			for (const auto& entry : list(c, "set"))
			{
				const std::string key = entry.at(0).get<std::string>();
				const json& fields = objectOf(entry.at(1));
				for (auto& l : out)
				{
					if (l.key != key)
						continue;
					l.speed = asText(find(fields, "speed"), l.speed);
					l.name = free(asText(find(fields, "name"), l.name), key);
				}
			}
			if (!list(c, "order").empty())
			{
				// Those that the author did not know of stay where they are
				std::vector<Layer> known;
				for (const auto& key : list(c, "order"))
					if (const Layer* l = byKey(out, key.get<std::string>()))
						known.push_back(*l);
				size_t i = 0;
				for (auto& l : out)
					if (byKey(known, l.key) && i < known.size())
						l = known[i++];
			}
			std::vector<Layer> left;
			for (const auto& l : out)
				if (std::ranges::find(list(c, "del"), json(l.key)) == list(c, "del").end())
					left.push_back(l);
			// Two people can delete different layers at the same time, but one has to stay
			if (left.empty())
				left.push_back(out.at(0));
			return left;
		}

		int layerIndex(const std::vector<Layer>& layers, const std::string& key)
		{
			const auto it = std::ranges::find(layers, key, &Layer::key);
			return it == layers.end() ? -1 : static_cast<int>(it - layers.begin());
		}

		/// @brief Objects keep their layer. What was left on a deleted one goes to the layer before it.
		void followLayers(Objs& objs, const std::vector<Layer>& old, const std::vector<Layer>& now)
		{
			std::vector<int> to(old.size());
			bool moved = false;
			for (int i = 0; i < static_cast<int>(old.size()); ++i)
			{
				for (int j = i; j >= 0; --j)
				{
					const int at = layerIndex(now, old[j].key);
					if (at < 0)
						continue;
					to[i] = at;
					break;
				}
				moved |= to[i] != i;
			}
			if (!moved)
				return;
			for (const Id id : objs.ids())
			{
				const Obj o = *objs.get(id);
				if (!isGrouped(*o))
					continue;
				const double layer = number(*o, "layer", -1);
				const int target = layer >= 0 && layer < to.size() ? to[static_cast<size_t>(layer)] : 0;
				if (target != layer)
					objs.set(id, with(*o, { { "layer", target } }));
			}
		}

		/// @brief As everywhere in the editors, skips stay between the first and the last piece of the outline
		std::vector<Obj> keepSkipsInside(Objs& objs, std::vector<Obj> all)
		{
			double min = std::numeric_limits<double>::infinity(), max = -min;
			int solid = 0;
			for (const auto& n : all)
			{
				if (isSkip(*n))
					continue;
				++solid;
				min = std::min(min, number(*n, "tick"));
				max = std::max(max, number(*n, "tick"));
			}
			if (solid < 2)
				return all;
			for (auto& n : all)
			{
				const double tick = std::min(max, std::max(min, number(*n, "tick")));
				if (tick == number(*n, "tick"))
					continue;
				n = with(*n, { { "tick", toJson(tick) } });
				objs.set(idOf(*n), n);
			}
			return all;
		}

		Obj withRole(const json& n, const char* role)
		{
			const bool isMid = role == std::string_view("mid");
			json next = n;
			next["role"] = role;
			if (!isMid && isSkip(n))
				next["step"] = "normal";
			if (role == std::string_view("start"))
				next["connSfx"] = 0;
			return make(std::move(next));
		}

		/// @brief Link the pieces of a hold in order of time: the first and the last of the outline are its start and end
		void arrangeHold(Objs& objs, Holds& holds, Id id, const std::vector<Obj>& all)
		{
			std::vector<Obj> solid;
			std::ranges::copy_if(all, std::back_inserter(solid), [](const Obj& n) { return !isSkip(*n); });
			if (solid.size() < 2)
				solid = { all.front(), all.back() };
			Hold next{ idOf(*solid.front()), {}, idOf(*solid.back()) };
			for (const auto& n : all)
				if (n != solid.front() && n != solid.back())
					next.mids.push_back(idOf(*n));
			if (const Hold* h = holds.get(id); h && *h == next)
				return;
			holds.erase(id);
			holds.set(next.start, next);
			for (const auto& n : all)
			{
				const Obj made = withRole(*n, n == solid.front() ? "start" : n == solid.back() ? "end" : "mid");
				objs.set(idOf(*n), with(*made, { { "hold", next.start } }));
			}
		}

		bool inOrder(const Objs& objs, const Hold& h)
		{
			const Obj* a = objs.get(h.start);
			const Obj* b = objs.get(h.end);
			return a && b && byTickLane(**a, **b) <= 0 &&
			       std::ranges::all_of(h.mids,
			                           [&](Id id)
			                           {
				                           const Obj* m = objs.get(id);
				                           return !m || isSkip(**m) ||
				                                  (byTickLane(**a, **m) <= 0 && byTickLane(**m, **b) <= 0);
			                           });
		}

		/// @brief A set that remembers the order of insertion
		struct IdSet
		{
			std::vector<Id> order;
			std::unordered_set<Id> known;

			bool has(Id id) const { return known.contains(id); }
			void add(Id id)
			{
				if (known.insert(id).second)
					order.push_back(id);
			}
		};

		/// @brief The notes say which hold they belong to; the list of holds only follows them
		void mendHolds(const Score& before, Objs& objs, Holds& holds, const IdSet& loose)
		{
			// The hold got another start meanwhile, and with it another number
			const auto homeOf = [&](Id id)
			{
				for (int i = 0; i < 8 && !holds.has(id); ++i)
				{
					const Obj* o = objs.get(id);
					if (!o || !isNote(**o) || !holdOf(**o) || holdOf(**o) == id)
						break;
					id = holdOf(**o);
				}
				return id;
			};
			OrderedMap<std::vector<Obj>> pieces;
			for (const Id id : loose.order)
				pieces.set(id, {});
			const auto pushTo = [&pieces](Id id, const Obj& o)
			{
				std::vector<Obj> found = *pieces.get(id);
				found.push_back(o);
				pieces.set(id, std::move(found));
			};
			std::vector<Obj> strays;
			for (const auto& [_, o] : objs)
			{
				if (!isNote(*o) || !loose.has(holdOf(*o)))
					continue;
				const Id home = homeOf(holdOf(*o));
				if (home != holdOf(*o))
					strays.push_back(with(*o, { { "hold", home } }));
				else
					pushTo(home, o);
			}
			for (const auto& n : strays)
			{
				const Id home = holdOf(*n);
				objs.set(idOf(*n), n);
				if (!pieces.has(home))
				{
					std::vector<Obj> found;
					for (const auto& [_, o] : objs)
						if (isNote(*o) && holdOf(*o) == home)
							found.push_back(o);
					pieces.set(home, std::move(found));
				}
				else if (std::ranges::none_of(*pieces.get(home), [&](const Obj& o) { return idOf(*o) == idOf(*n); }))
				{
					pushTo(home, n);
				}
			}
			// All of them go first: a hold can get the number that another one had until now
			std::unordered_map<Id, Hold> listedAs;
			for (const auto& [id, _] : pieces)
				if (const Hold* h = holds.get(id))
					listedAs[id] = *h;
			for (const auto& [id, _] : pieces)
				holds.erase(id);
			for (const auto& [id, found] : pieces)
			{
				std::vector<Obj> all = keepSkipsInside(objs, found);
				std::ranges::stable_sort(all,
				                         [](const Obj& a, const Obj& b)
				                         {
					                         const double order = byTickLane(*a, *b);
					                         return order != 0 ? order < 0 : idOf(*a) < idOf(*b);
				                         });
				if (all.size() < 2)
				{
					// A piece alone is what is left of a hold that someone else deleted
					for (const auto& n : all)
						objs.erase(idOf(*n));
					continue;
				}
				const auto listed = listedAs.find(id);
				bool complete = listed != listedAs.end() && listed->second.start == id &&
				                listed->second.mids.size() + 2 == all.size();
				if (complete)
				{
					const Hold& h = listed->second;
					const std::unordered_set<Id> mids(h.mids.begin(), h.mids.end());
					complete = std::ranges::all_of(all,
					                               [&](const Obj& n)
					                               {
						                               const Id nid = idOf(*n);
						                               return nid == h.start || nid == h.end || mids.contains(nid);
					                               });
				}
				const Hold* old = before.holds.get(id);
				// Some charts have holds that run backwards on purpose. Those are never the result of an edit.
				if (complete && (inOrder(objs, listed->second) || !old || !inOrder(before.objs, *old)))
				{
					const Hold& h = listed->second;
					holds.set(id, h);
					for (const auto& n : all)
					{
						const char* role = idOf(*n) == h.start ? "start" : idOf(*n) == h.end ? "end" : "mid";
						if (!is(*n, "role", role))
							objs.set(idOf(*n), withRole(*n, role));
					}
				}
				else
				{
					arrangeHold(objs, holds, id, all);
				}
			}
		}

		/// @brief A group lies on one layer
		void mendGroups(Objs& objs, const std::unordered_set<Id>& subs)
		{
			std::unordered_map<Id, Obj> first;
			std::vector<Obj> members;
			for (const auto& [_, o] : objs)
			{
				const Id sub = static_cast<Id>(number(*o, "sub"));
				if (!isGrouped(*o) || !subs.contains(sub))
					continue;
				members.push_back(o);
				const auto f = first.find(sub);
				if (f == first.end() || idOf(*o) < idOf(*f->second))
					first[sub] = o;
			}
			for (const auto& o : members)
			{
				const json& layer = first[static_cast<Id>(number(*o, "sub"))]->at("layer");
				if (o->at("layer") != layer)
					objs.set(idOf(*o), with(*o, { { "layer", layer } }));
			}
		}

		/// @brief One tempo per tick, one time signature per measure, and the song begins with both
		void mendTiming(const Score& before, Objs& objs, const IdSet& touched, bool deleted)
		{
			const auto isBpm = [](const json& o) { return is(o, "kind", "bpm"); };
			const auto isSig = [](const json& o) { return is(o, "kind", "sig"); };
			const auto placeOf = [&](const json& o) { return number(o, isBpm(o) ? "tick" : "measure"); };
			if (!deleted && std::ranges::none_of(touched.order,
			                                     [&](Id id)
			                                     {
				                                     const Obj* o = objs.get(id);
				                                     return o && (isBpm(**o) || isSig(**o));
			                                     }))
				return;
			std::map<std::pair<bool, double>, Obj> at;
			for (const Id key : objs.ids())
			{
				const Obj* found = objs.get(key);
				if (!found || (!isBpm(**found) && !isSig(**found)))
					continue;
				const Obj o = *found;
				const std::pair<bool, double> place{ isBpm(*o), placeOf(*o) };
				const auto other = at.find(place);
				bool wins = true;
				if (other != at.end())
				{
					const Id mine = idOf(*o), theirs = idOf(*other->second);
					wins = touched.has(mine) != touched.has(theirs) ? touched.has(mine) : mine > theirs;
					objs.erase(wins ? theirs : mine);
				}
				if (wins)
					at[place] = o;
			}
			for (const bool bpm : { true, false })
			{
				if (at.contains({ bpm, 0.0 }))
					continue;
				for (const auto& [_, o] : before.objs)
					if ((bpm ? isBpm(*o) : isSig(*o)) && placeOf(*o) == 0)
						objs.set(idOf(*o), o);
			}
			std::vector<std::pair<double, double>> sigs;
			for (const auto& [_, o] : objs)
				if (isSig(*o))
					sigs.emplace_back(number(*o, "measure"), number(*o, "num", 4) / number(*o, "den", 4) * 4 * 480);
			std::ranges::stable_sort(sigs, {}, &std::pair<double, double>::first);
			for (const Id id : objs.ids())
			{
				const Obj o = *objs.get(id);
				if (!isSig(*o))
					continue;
				const double tick = measureToTick(sigs, number(*o, "measure"));
				if (tick != number(*o, "tick"))
					objs.set(id, with(*o, { { "tick", toJson(tick) } }));
			}
		}

		/// @brief Others send what they like, so nothing about it is taken for granted
		ChatLine toLine(const std::string& id, const json& said, bool mine)
		{
			const double slot = said.is_object() ? number(said, "slot", -1) : -1;
			ChatLine line;
			line.id = id;
			line.mine = mine;
			if (!said.is_object())
				return line;
			line.name = shorten(asText(find(said, "name"), ""), 40);
			line.text = shorten(asText(find(said, "text"), ""), 500);
			line.slot = slot >= 0 && slot < SLOTS && slot == std::floor(slot) ? static_cast<int>(slot) : 0;
			line.at = number(said, "at");
			return line;
		}

		bool isChat(const json& change)
		{
			const json* chat = change.is_object() ? find(change, "chat") : nullptr;
			return chat && !chat->is_null();
		}

		/// @brief Whether the host opened another chart with it
		bool isNewChart(const json& change)
		{
			const json* chart = change.is_object() ? find(change, "chart") : nullptr;
			return chart && chart->is_object();
		}

		double timeNow()
		{
			using namespace std::chrono;
			return static_cast<double>(duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
		}
	}

	std::string shorten(const std::string& s, size_t units)
	{
		size_t used = 0;
		for (size_t i = 0; i < s.size();)
		{
			const auto lead = static_cast<unsigned char>(s[i]);
			const size_t length = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
			used += length == 4 ? 2 : 1;
			if (used > units)
				return s.substr(0, i);
			i += length;
		}
		return s;
	}

	double number(const json& o, const char* key, double otherwise)
	{
		const json* found = find(o, key);
		if (!found || !found->is_number())
			return otherwise;
		const double value = found->get<double>();
		return std::isfinite(value) ? value : otherwise;
	}

	std::string text(const json& o, const char* key)
	{
		const json* found = find(o, key);
		return found && found->is_string() ? found->get<std::string>() : "";
	}

	bool truth(const json& o, const char* key)
	{
		const json* found = find(o, key);
		return found && (found->is_boolean() ? found->get<bool>() : number(o, key) != 0);
	}

	json toJson(double value)
	{
		if (value == std::floor(value) && std::abs(value) < 9e15)
			return static_cast<int64_t>(value);
		return value;
	}

	bool isGrouped(const json& o)
	{
		return isNote(o) || is(o, "kind", "speed") || is(o, "kind", "skip") || is(o, "kind", "hider");
	}

	double measureToTick(const std::vector<std::pair<double, double>>& sigs, double measure)
	{
		double tick = 0, from = 0, length = 4 * 480;
		for (const auto& [start, ticks] : sigs)
		{
			if (start > measure)
				break;
			tick += (start - from) * length;
			from = start;
			length = ticks;
		}
		return tick + (measure - from) * length;
	}

	Change diff(const Score& from, const Score& to) { return diff(from, to, from); }

	Change diff(const Score& from, const Score& to, const Score& now)
	{
		const bool layersMoved = !sameKeys(from.layers, to.layers);
		json add = json::array(), set = json::array(), del = json::array(), holds = json::array();
		for (const auto& [id, o] : to.objs)
		{
			const Obj* old = from.objs.get(id);
			if (!old)
			{
				if (!now.objs.has(id))
					add.push_back(loosen(to, *o));
				continue;
			}
			if (*old == o && !layersMoved)
				continue;
			const Obj* cur = now.objs.get(id);
			if (!cur)
				continue;
			const json a = loosen(from, **old), b = loosen(to, *o);
			const json n = *cur == *old && &now == &from ? json() : loosen(now, **cur);
			json fields = json::object();
			for (const auto& [key, value] : b.items())
				if (!same(find(a, key.c_str()), &value) &&
				    (n.is_null() || same(find(n, key.c_str()), find(a, key.c_str()))))
					fields[key] = value;
			if (!fields.empty())
				set.push_back(json::array({ id, std::move(fields) }));
		}
		for (const auto& [id, _] : from.objs)
			if (!to.objs.has(id) && now.objs.has(id))
				del.push_back(id);
		for (const auto& [id, h] : to.holds)
			if (const Hold* old = from.holds.get(id); !old || *old != h)
				holds.push_back(json::array({ id, { { "start", h.start }, { "mids", h.mids }, { "end", h.end } } }));
		for (const auto& [id, _] : from.holds)
			if (!to.holds.has(id))
				holds.push_back(json::array({ id, nullptr }));

		json c = json::object();
		if (!add.empty())
			c["add"] = std::move(add);
		if (!set.empty())
			c["set"] = std::move(set);
		if (!del.empty())
			c["del"] = std::move(del);
		if (!holds.empty())
			c["holds"] = std::move(holds);
		if (from.life != to.life && now.life == from.life)
			c["life"] = toJson(to.life);
		if (from.musicOffset != to.musicOffset && now.musicOffset == from.musicOffset)
			c["offset"] = toJson(to.musicOffset);
		if (json layers = diffLayers(from.layers, to.layers, now.layers); !layers.empty())
			c["layers"] = std::move(layers);
		return c.empty() ? json() : c;
	}

	Score applyChange(const Score& s, const Change& c)
	{
		objectOf(c);
		Score out = s;
		Objs& objs = out.objs;
		if (const json* layers = find(c, "layers"); layers && !layers->is_null())
		{
			out.layers = changeLayers(s.layers, objectOf(*layers));
			followLayers(objs, s.layers, out.layers);
		}
		const auto tighten = [&out](json fields)
		{
			if (const auto layer = fields.find("layer"); layer != fields.end())
				*layer = layer->is_string() ? std::max(0, layerIndex(out.layers, layer->get<std::string>())) : 0;
			return fields;
		};

		IdSet touched, loose;
		std::unordered_set<Id> subs;
		const auto note = [&](const Obj* o)
		{
			if (!o)
				return;
			if (isNote(**o) && holdOf(**o))
				loose.add(holdOf(**o));
			if (isGrouped(**o) && number(**o, "sub") != 0)
				subs.insert(static_cast<Id>(number(**o, "sub")));
		};
		for (const auto& entry : list(c, "del"))
		{
			const Id id = toId(entry);
			note(objs.get(id));
			objs.erase(id);
		}
		for (const auto& o : list(c, "add"))
		{
			const Id id = idOf(objectOf(o));
			if (objs.has(id))
				continue;
			const Obj made = make(tighten(o));
			objs.set(id, made);
			touched.add(id);
			note(&made);
		}
		for (const auto& entry : list(c, "set"))
		{
			const Id id = toId(entry.at(0));
			const Obj* found = objs.get(id);
			if (!found)
				continue;
			const Obj old = *found;
			json next = *old;
			next.update(tighten(objectOf(entry.at(1))));
			const Obj made = make(std::move(next));
			objs.set(id, made);
			touched.add(id);
			note(&old);
			note(&made);
		}
		for (const auto& entry : list(c, "holds"))
		{
			const Id id = toId(entry.at(0));
			loose.add(id);
			const json& h = entry.at(1);
			if (h.is_null())
			{
				out.holds.erase(id);
				continue;
			}
			Hold hold{ toId(h.at("start")), {}, toId(h.at("end")) };
			for (const auto& mid : h.at("mids"))
				hold.mids.push_back(toId(mid));
			out.holds.set(id, std::move(hold));
		}
		if (!loose.order.empty())
			mendHolds(s, objs, out.holds, loose);
		if (!subs.empty())
			mendGroups(objs, subs);
		const json* del = find(c, "del");
		mendTiming(s, objs, touched, del && !del->is_null());
		out.life = number(c, "life", s.life);
		out.musicOffset = number(c, "offset", s.musicOffset);
		return out;
	}

	Score attemptChange(const Score& s, const Change& c)
	{
		try
		{
			return applyChange(s, c);
		}
		catch (const std::exception&)
		{
			return s;
		}
	}

	Score takeBack(const Score& now, const Score& from, const Score& to)
	{
		const Change c = diff(from, to, now);
		return c.is_null() ? now : applyChange(now, c);
	}

	Change replaceAll(const Score& now, const Score& then)
	{
		Id note = 0, other = OTHER_ID_BASE;
		for (const auto& [id, _] : now.objs)
		{
			Id& highest = id < OTHER_ID_BASE ? note : other;
			highest = std::max(highest, id);
		}
		note += ROOM_FOR_OTHERS;
		other += ROOM_FOR_OTHERS;
		std::vector<Id> old = then.objs.ids();
		std::ranges::sort(old);
		std::unordered_map<Id, Id> numbers;
		for (const Id id : old)
			numbers[id] = id < OTHER_ID_BASE ? note++ : other++;

		Score to;
		to.life = then.life;
		to.musicOffset = then.musicOffset;
		// Layers of the same name go on, as two of that name cannot be there for a moment
		std::unordered_set<std::string> keys, used;
		for (const auto& layer : now.layers)
			keys.insert(layer.key);
		int n = 0;
		for (const auto& layer : then.layers)
		{
			const auto same = std::ranges::find(now.layers, layer.name, &Layer::name);
			std::string key = same == now.layers.end() ? "" : same->key;
			while (key.empty() || used.contains(key))
				if (key = "n" + std::to_string(n++); !keys.insert(key).second)
					key.clear();
			used.insert(key);
			to.layers.push_back({ std::move(key), layer.name, layer.speed });
		}
		for (const auto& [id, o] : then.objs)
		{
			json next = *o;
			next["id"] = numbers.at(id);
			if (isNote(next) && holdOf(next))
				next["hold"] = numbers.at(holdOf(next));
			to.objs.set(numbers.at(id), make(std::move(next)));
		}
		for (const auto& [id, h] : then.holds)
		{
			Hold hold{ numbers.at(h.start), {}, numbers.at(h.end) };
			for (const Id mid : h.mids)
				hold.mids.push_back(numbers.at(mid));
			to.holds.set(numbers.at(id), std::move(hold));
		}
		Change change = diff(now, to);
		return change.is_null() ? json::object() : change;
	}

	json pack(const Score& s, const std::optional<Song>& song)
	{
		json layers = json::array(), objs = json::array(), holds = json::array();
		for (const auto& l : s.layers)
			layers.push_back({ { "key", l.key }, { "name", l.name }, { "speed", l.speed } });
		for (const auto& [_, o] : s.objs)
			objs.push_back(*o);
		for (const auto& [id, h] : s.holds)
			holds.push_back(json::array({ id, { { "start", h.start }, { "mids", h.mids }, { "end", h.end } } }));
		json out{ { "life", toJson(s.life) }, { "offset", toJson(s.musicOffset) } };
		if (song)
			out["song"] = { { "id", song->id }, { "name", song->name } };
		out["layers"] = std::move(layers);
		out["objs"] = std::move(objs);
		out["holds"] = std::move(holds);
		return out;
	}

	Score unpack(const json& p)
	{
		Score s;
		s.life = number(p, "life", 20);
		s.musicOffset = number(p, "offset");
		for (const auto& l : p.at("layers"))
			s.layers.push_back({ text(l, "key"), text(l, "name"), asText(find(l, "speed"), "") });
		for (const auto& o : p.at("objs"))
			s.objs.set(idOf(objectOf(o)), make(o));
		for (const auto& entry : p.at("holds"))
		{
			const json& h = entry.at(1);
			Hold hold{ toId(h.at("start")), {}, toId(h.at("end")) };
			for (const auto& mid : h.at("mids"))
				hold.mids.push_back(toId(mid));
			s.holds.set(toId(entry.at(0)), std::move(hold));
		}
		if (s.layers.empty())
			throw std::runtime_error("No layers");
		return s;
	}

	std::optional<Song> songFrom(const json& o)
	{
		const json* song = o.is_object() ? find(o, "song") : nullptr;
		if (!song || !song->is_object() || text(*song, "id").empty())
			return std::nullopt;
		return Song{ text(*song, "id"), text(*song, "name") };
	}

	Doc::Doc(Score score, std::optional<Song> song, int slot, std::string me)
	    : agreed{ std::move(score) }, agreedSong{ std::move(song) }, slot{ slot }, me{ std::move(me) }
	{
		raiseIds(agreed);
	}

	void Doc::raiseIds(const Score& s)
	{
		for (const auto& [id, _] : s.objs)
		{
			Id& next = id >= OTHER_ID_BASE ? nextOther : nextNote;
			next = std::max(next, id + 1);
		}
	}

	Id Doc::newId(bool isNote)
	{
		Id& next = isNote ? nextNote : nextOther;
		const Id id = next + ((slot - next) % SLOTS + SLOTS) % SLOTS;
		next = id + 1;
		return id;
	}

	void Doc::send(Change change)
	{
		waiting.push_back({ me + ":" + std::to_string(++count), std::move(change) });
	}

	void Doc::setSong(const Song& song)
	{
		send({ { "song", { { "id", song.id }, { "name", song.name } } } });
	}

	void Doc::replace(const Score& next, const std::string& name, const std::optional<Song>& song)
	{
		Change change = replaceAll(view(), next);
		if (song)
			change["song"] = { { "id", song->id }, { "name", song->name } };
		change["chart"] = { { "name", name } };
		send(std::move(change));
	}

	std::string Doc::chartId() const
	{
		for (auto it = waiting.rbegin(); it != waiting.rend(); ++it)
			if (isNewChart(it->change))
				return it->id;
		return agreedChart;
	}

	void Doc::dropWaiting()
	{
		std::erase_if(waiting, [](const Entry& w) { return !isChat(w.change); });
	}

	void Doc::noteBefore(const Entry& entry)
	{
		const size_t at = entry.id.rfind(':');
		if (at == std::string::npos)
			return;
		const std::string who = entry.id.substr(0, at);
		if (who == me || std::ranges::find(before, who, &BeforeList::value_type::first) != before.end())
			return;
		if (entry.id.substr(at + 1) != "1" && !talked.contains(who) && !allNew)
			before.push_back({ who, std::nullopt });
		// Words change nothing, so the first edit is still to come
		else if (isChat(entry.change))
			talked.insert(who);
		else
			before.push_back({ who, Before{ agreed, replaying ? 0.0 : timeNow() } });
		if (before.size() > MAX_BEFORE)
			before.erase(before.begin());
	}

	void Doc::say(const std::string& name, const std::string& text, double at)
	{
		send({ { "chat",
		         { { "name", shorten(name, 40) }, { "slot", slot }, { "text", shorten(text, 500) }, { "at", toJson(at) } } } });
	}

	Doc::News Doc::receive(const std::vector<Entry>& entries, bool onlyChat)
	{
		News news;
		for (const auto& e : entries)
		{
			const bool isMessage = isChat(e.change);
			if (onlyChat && !isMessage)
				continue;
			// A message may have been shown before the edits that came ahead of it
			if (isMessage && !onlyChat)
				noteBefore(e);
			// Sent again after a lost answer
			if (!seen.insert(e.id).second)
				continue;
			const auto mine = std::ranges::find(waiting, e.id, &Entry::id);
			const bool isMine = mine != waiting.end();
			if (isMine)
				waiting.erase(mine);
			if (isMessage)
			{
				news.chat = true;
				chat.push_back(toLine(e.id, e.change["chat"], isMine));
				if (chat.size() > CHAT_LINES)
					chat.pop_front();
				continue;
			}
			const bool isOther = isNewChart(e.change);
			if (!isOther)
				noteBefore(e);
			agreed = attemptChange(agreed, e.change);
			if (const auto song = songFrom(e.change); song || isOther)
				agreedSong = song;
			if (isOther)
			{
				agreedChart = e.id;
				before.clear();
				allNew = true;
				// While replaying it may be one that was here already
				if (!isMine && !replaying)
				{
					dropWaiting();
					news.newChart = shorten(text(e.change["chart"], "name"), 200);
				}
			}
			news.chart |= !isMine;
		}
		return news;
	}

	bool Doc::takeOver(const Doc& earlier)
	{
		for (const auto& entry : earlier.waiting)
			if (!seen.contains(entry.id))
				waiting.push_back(entry);
		std::unordered_set<std::string> ids;
		for (const auto& line : earlier.chat)
			ids.insert(line.id);
		std::deque<ChatLine> all = earlier.chat;
		std::ranges::copy_if(chat, std::back_inserter(all), [&ids](const ChatLine& line) { return !ids.contains(line.id); });
		while (all.size() > CHAT_LINES)
			all.pop_front();
		chat = std::move(all);
		nextNote = std::max(nextNote, earlier.nextNote);
		nextOther = std::max(nextOther, earlier.nextOther);
		const std::string now = chartId();
		const bool isOther = !now.empty() && now != earlier.chartId();
		if (isOther)
			dropWaiting();
		return isOther;
	}

	Score Doc::view() const
	{
		Score s = agreed;
		for (const auto& w : waiting)
			s = attemptChange(s, w.change);
		return s;
	}

	std::optional<Song> Doc::song() const
	{
		for (auto it = waiting.rbegin(); it != waiting.rend(); ++it)
			if (const auto song = songFrom(it->change); song || isNewChart(it->change))
				return song;
		return agreedSong;
	}

	std::vector<ChatLine> Doc::lines() const
	{
		std::vector<ChatLine> out(chat.begin(), chat.end());
		for (const auto& w : waiting)
		{
			if (!isChat(w.change))
				continue;
			out.push_back(toLine(w.id, w.change["chat"], true));
			out.back().waiting = true;
		}
		return out;
	}
}
