#include "CopyHistory.h"
#include <ctime>
#include <algorithm>

namespace MikuMikuWorld
{
	void CopyHistoryManager::addEntry(const ScoreContext::SelectionStats& stats, const nlohmann::json& data, const uint8_t* rgbaPixels, int width, int height, int maxEntries, int firstTick)
	{
		std::shared_ptr<Texture> thumb = nullptr;
		if (rgbaPixels && width > 0 && height > 0)
		{
			thumb = std::make_shared<Texture>("copy_thumb_" + std::to_string(nextId), rgbaPixels, width, height);
		}

		auto now = std::chrono::system_clock::now();
		auto in_time_t = std::chrono::system_clock::to_time_t(now);
		std::tm buf{};
#if defined(_WIN32)
		localtime_s(&buf, &in_time_t);
#else
		localtime_r(&in_time_t, &buf);
#endif
		char timeStr[32];
		std::strftime(timeStr, sizeof(timeStr), "%H:%M:%S", &buf);

		CopyHistoryEntry entry;
		entry.id = nextId++;
		entry.firstTick = firstTick;
		entry.stats = stats;
		entry.data = data;
		entry.thumbnail = thumb;
		entry.timestamp = timeStr;
		entry.pinned = false;

		// Insert immediately after all pinned entries (below pinned entries, top of unpinned)
		auto insertPos = std::find_if(history.begin(), history.end(), [](const CopyHistoryEntry& e) { return !e.pinned; });
		history.insert(insertPos, entry);

		size_t limit = maxEntries > 0 ? static_cast<size_t>(maxEntries) : 25;
		while (history.size() > limit)
		{
			// Evict the oldest unpinned entry first
			auto it = std::find_if(history.rbegin(), history.rend(), [](const CopyHistoryEntry& e) { return !e.pinned; });
			if (it != history.rend())
			{
				if (it->thumbnail)
				{
					it->thumbnail->dispose();
				}
				history.erase(std::next(it).base());
			}
			else
			{
				if (history.back().thumbnail)
				{
					history.back().thumbnail->dispose();
				}
				history.pop_back();
			}
		}
	}

	void CopyHistoryManager::togglePin(int id)
	{
		auto it = std::find_if(history.begin(), history.end(), [id](const CopyHistoryEntry& e) { return e.id == id; });
		if (it == history.end())
			return;

		CopyHistoryEntry entry = std::move(*it);
		history.erase(it);

		if (!entry.pinned)
		{
			// Pinning: move to the bottom of the pinned list (below all other pinned entries)
			entry.pinned = true;
			auto insertPos = std::find_if(history.begin(), history.end(), [](const CopyHistoryEntry& e) { return !e.pinned; });
			history.insert(insertPos, std::move(entry));
		}
		else
		{
			// Unpinning: move to the top of unpinned entries
			entry.pinned = false;
			auto insertPos = std::find_if(history.begin(), history.end(), [](const CopyHistoryEntry& e) { return !e.pinned; });
			history.insert(insertPos, std::move(entry));
		}
	}

	void CopyHistoryManager::removeEntry(int id)
	{
		auto it = std::find_if(history.begin(), history.end(), [id](const CopyHistoryEntry& e) { return e.id == id; });
		if (it != history.end())
		{
			if (it->thumbnail)
			{
				it->thumbnail->dispose();
			}
			history.erase(it);
		}
	}

	void CopyHistoryManager::clear()
	{
		for (auto& entry : history)
		{
			if (entry.thumbnail)
			{
				entry.thumbnail->dispose();
			}
		}
		history.clear();
	}
}
