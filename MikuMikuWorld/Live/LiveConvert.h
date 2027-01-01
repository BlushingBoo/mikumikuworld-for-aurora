#pragma once

#include <functional>

#include "../Score.h"
#include "LiveModel.h"

namespace MikuMikuWorld::Live
{
	/// @brief The number as it would be written down, so that 1.1 stays 1.1
	double exact(float value);

	/// @brief Translates between this editor's chart and the one that travels between people.
	///
	/// Here every kind of object has its own little numbers, and tempos, time signatures and waypoints have none
	/// at all. This remembers which number belongs to which for as long as a session lasts.
	class Converter
	{
	  public:
		using EditorScore = MikuMikuWorld::Score;

		/// @param newId Gives a number to an object that is new. Gets whether it is a note.
		explicit Converter(std::function<Id(bool)> newId) : newId{ std::move(newId) } {}

		void setNewId(std::function<Id(bool)> next) { newId = std::move(next); }

		/// @param known Charts in which tempos, time signatures and waypoints are looked up, as they have no numbers
		/// here. Objects that are the same as in the first one are taken over from it.
		Score toLive(const EditorScore& score, double life, double musicOffset, const std::vector<const Score*>& known);

		/// @param current What the editor shows now. Keeps its view settings and everything only this editor knows.
		EditorScore toEditor(const Score& live, const EditorScore& current);

		/// @brief The numbers of selected objects, for the others to see
		std::vector<Id> selection(const std::unordered_set<int>& notes, const std::unordered_set<int>& speedChanges,
		                          const std::unordered_set<int>& timeSkips, const std::unordered_set<int>& hiders,
		                          size_t limit) const;

		enum class Kind
		{
			None,
			Note,
			SpeedChange,
			TimeSkip,
			Hider
		};
		/// @brief Find what a number of the others means here
		std::pair<Kind, int> find(Id id) const;

		/// @brief Make sure that the editor never uses a number twice
		void raiseCounters() const;

		static int toLife(double life);
		/// @brief Every layer needs a key of its own
		static void mendLayerKeys(EditorScore& score);

	  private:
		struct Numbers
		{
			std::unordered_map<int, Id> live;
			std::unordered_map<Id, int> local;
			int highest{};
		};
		Numbers notes, speedChanges, timeSkips, hiders;
		std::function<Id(bool)> newId;

		Id liveOf(Numbers& numbers, int local, bool isNote);
		static int localOf(Numbers& numbers, Id live, int& next);
	};
}
