#pragma once

#include <string>
#include <vector>
#include <memory>
#include <chrono>
#include "ScoreContext.h"
#include "Rendering/Texture.h"
#include <json.hpp>

namespace MikuMikuWorld
{
	struct CopyHistoryEntry
	{
		int id{ 0 };
		int firstTick{ 0 };
		ScoreContext::SelectionStats stats;
		nlohmann::json data;
		std::shared_ptr<Texture> thumbnail;
		std::string timestamp;
		bool pinned{ false };
	};

	class CopyHistoryManager
	{
		int nextId{ 1 };
		std::vector<CopyHistoryEntry> history;

	public:
		void addEntry(const ScoreContext::SelectionStats& stats, const nlohmann::json& data, const uint8_t* rgbaPixels, int width, int height, int maxEntries = 25, int firstTick = 0);
		void removeEntry(int id);
		void togglePin(int id);
		void clear();
		const std::vector<CopyHistoryEntry>& getEntries() const { return history; }
		size_t count() const { return history.size(); }
	};
}
