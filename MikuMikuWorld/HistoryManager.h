#pragma once

#include <stack>

#include "Score.h"

namespace MikuMikuWorld
{
	struct History
	{
		std::string_view description;
		Score prev;
		Score curr;
	};

	class HistoryManager
	{
	  private:
		std::stack<History> undoHistory;
		std::stack<History> redoHistory;

	  public:
		Score undo();
		Score redo();

		int undoCount() const;
		int redoCount() const;
		std::string_view peekUndo() const;
		std::string_view peekRedo() const;

		void pushHistory(const History &history);
		void pushHistory(const std::string_view description, const Score &prev, const Score &curr);
		void clear();
		bool hasUndo() const;
		bool hasRedo() const;
	};
}
