#pragma once

/// The chart as it travels between the people who edit it together, and the rules by which everybody
/// applies the same edits to it. Translated from src/live/change.ts, src/live/doc.ts and parts of
/// src/editor/draft.ts of Aurora Eclipse Editor (AGPL-3.0, https://github.com/BlushingBoo/aurora-eclipse-editor).
///
/// Every participant applies the same changes in the same order, whether in this editor or in Aurora Eclipse
/// Editor, so `applyChange` has to give the same result as its counterpart there. Change both or none.

#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <json.hpp>

namespace MikuMikuWorld::Live
{
	using Id = int64_t;
	/// @brief A chart object with the fields Aurora Eclipse Editor gives it. Never modified, only replaced.
	using Obj = std::shared_ptr<const nlohmann::json>;
	/// @brief What one edit changed. See `Change` in Aurora Eclipse Editor for its fields.
	using Change = nlohmann::json;

	/// @brief How many people fit into a session
	constexpr int SLOTS = 8;
	/// @brief Notes are numbered below this, everything else from here on
	constexpr Id OTHER_ID_BASE = 1'000'000;

	/// @brief A map that remembers the order of insertion, like the one of JavaScript
	template <typename V>
	class OrderedMap
	{
	  public:
		struct Item
		{
			Id id;
			std::optional<V> value;
		};

		class Iterator
		{
			const std::vector<Item>* items;
			size_t at;

			void skip()
			{
				while (at < items->size() && !(*items)[at].value)
					++at;
			}

		  public:
			Iterator(const std::vector<Item>* items, size_t at) : items{ items }, at{ at } { skip(); }
			std::pair<Id, const V&> operator*() const { return { (*items)[at].id, *(*items)[at].value }; }
			Iterator& operator++()
			{
				++at;
				skip();
				return *this;
			}
			bool operator!=(const Iterator& other) const { return at != other.at; }
		};

		Iterator begin() const { return { &items, 0 }; }
		Iterator end() const { return { &items, items.size() }; }

		const V* get(Id id) const
		{
			const auto it = index.find(id);
			return it == index.end() ? nullptr : &*items[it->second].value;
		}
		bool has(Id id) const { return index.contains(id); }
		size_t size() const { return index.size(); }

		void set(Id id, V value)
		{
			const auto [it, isNew] = index.try_emplace(id, items.size());
			if (isNew)
				items.push_back({ id, std::move(value) });
			else
				items[it->second].value = std::move(value);
		}

		void erase(Id id)
		{
			const auto it = index.find(id);
			if (it == index.end())
				return;
			items[it->second].value.reset();
			index.erase(it);
			if (items.size() > 64 && items.size() > index.size() * 2)
				compact();
		}

		/// @brief The ids at this moment, for loops that change the map
		std::vector<Id> ids() const
		{
			std::vector<Id> out;
			out.reserve(index.size());
			for (const auto& item : items)
				if (item.value)
					out.push_back(item.id);
			return out;
		}

	  private:
		std::vector<Item> items;
		std::unordered_map<Id, size_t> index;

		void compact()
		{
			std::erase_if(items, [](const Item& item) { return !item.value; });
			for (size_t i = 0; i < items.size(); ++i)
				index[items[i].id] = i;
		}
	};

	struct Hold
	{
		Id start{};
		std::vector<Id> mids;
		Id end{};

		bool operator==(const Hold&) const = default;
	};

	struct Layer
	{
		/// @brief Tells layers apart while others rename or move them
		std::string key;
		std::string name;
		std::string speed;

		bool operator==(const Layer&) const = default;
	};

	struct Score
	{
		double life{};
		/// @brief Milliseconds
		double musicOffset{};
		std::vector<Layer> layers;
		OrderedMap<Obj> objs;
		OrderedMap<Hold> holds;
	};

	/// @brief Which song belongs to the chart. The id tells its contents apart.
	struct Song
	{
		std::string id;
		std::string name;

		bool operator==(const Song&) const = default;
	};

	/// @brief Read a field of an object
	/// @return The number, or `otherwise` if there is none
	double number(const nlohmann::json& o, const char* key, double otherwise = 0);
	std::string text(const nlohmann::json& o, const char* key);
	bool truth(const nlohmann::json& o, const char* key);
	/// @brief Cut a UTF-8 text after so many UTF-16 units, as the other editor counts them
	std::string shorten(const std::string& s, size_t units);
	/// @brief A whole number stays one in the JSON text
	nlohmann::json toJson(double value);

	bool isGrouped(const nlohmann::json& o);
	/// @brief Calculate the tick where each time signature starts
	/// @param sigs The measures with their length in ticks, sorted by measure
	double measureToTick(const std::vector<std::pair<double, double>>& sigs, double measure);

	/// @brief Find the change that leads from one chart to another
	/// @param now A later state of `from`. Whatever is no longer as it was in `from` is left alone.
	/// @return The change, or null if there is none
	Change diff(const Score& from, const Score& to, const Score& now);
	Change diff(const Score& from, const Score& to);

	Score applyChange(const Score& s, const Change& c);
	/// @brief Like applyChange, but an edit that makes no sense is left out. That goes for everybody, so all still have the same chart.
	Score attemptChange(const Score& s, const Change& c);

	/// @brief Go from `from` back to `to` in a chart that others have changed since. Whatever they touched stays as it is.
	Score takeBack(const Score& now, const Score& from, const Score& to);

	nlohmann::json pack(const Score& s, const std::optional<Song>& song);
	Score unpack(const nlohmann::json& packed);
	std::optional<Song> songFrom(const nlohmann::json& o);

	struct Entry
	{
		std::string id;
		Change change;
	};

	struct ChatLine
	{
		std::string id;
		std::string name;
		std::string text;
		int slot{};
		/// @brief When it was sent, by the sender's clock. Milliseconds since 1970.
		double at{};
		bool mine{};
		/// @brief Not at the server yet
		bool waiting{};
	};

	/// @brief One person's view of a shared chart.
	/// @brief `agreed` is what everybody has got, in the order the server gave the edits. One's own edits
	/// that are still on their way lie on top, so nobody waits for the server.
	class Doc
	{
	  public:
		Doc(Score agreed, std::optional<Song> song, int slot, std::string me);

		Score agreed;
		std::optional<Song> agreedSong;
		std::deque<Entry> waiting;
		int getSlot() const { return slot; }
		/// @brief Number a new object from one's own share, so that the numbers of different people never clash
		Id newId(bool isNote);
		/// @brief Make sure that new numbers come after those of a chart
		void raiseIds(const Score& s);

		void send(Change change);
		void setSong(const Song& song);
		void say(const std::string& name, const std::string& text, double at);

		struct News
		{
			bool chart{};
			bool chat{};
		};
		/// @brief Take in what the server sent
		News receive(const std::vector<Entry>& entries);

		Score view() const;
		std::optional<Song> song() const;
		/// @brief All messages, one's own right away
		std::vector<ChatLine> lines() const;
		/// @brief Take over from an earlier connection to the same chart: edits the server may not have, and messages it has forgotten
		void takeOver(const Doc& earlier);

	  private:
		int slot;
		std::string me;
		int count{};
		Id nextNote{ 1 };
		Id nextOther{ OTHER_ID_BASE };
		std::unordered_set<std::string> seen;
		std::deque<ChatLine> chat;
	};
}
