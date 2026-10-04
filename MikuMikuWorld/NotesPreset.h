#pragma once

#include <atomic>
#include <unordered_set>

#include "ScoreContext.h"

namespace MikuMikuWorld
{
	class NotesPreset
	{
		int ID;
		std::string filename;

		public:
		NotesPreset(const int id, const std::string name);
		NotesPreset();

		std::string name;
		std::string description;

		nlohmann::json data;

		inline std::string getName() const;
		inline std::string getFilename() const;
		inline int getID() const;

		Result read(const std::string &filepath);
		void write(const std::string filepath, const bool overwrite);
	};

	enum class UpdateMode
	{
		Create,
		Delete
	};

	class PresetManager
	{
		std::atomic<int> nextPresetID;
		std::vector<int> createPresets;
		std::vector<std::string> deletePresets;

		public:
		std::unordered_map<int, NotesPreset> presets;

		void loadPresets(const std::string &path);
		void savePresets(const std::string &path);
		void createPreset(const Score &score,
						  const std::unordered_set<int> &selectedNotes,
						  const std::unordered_set<int> &selectedSpeedChanges,
						  const std::unordered_set<int> &selectedTimeSkips,
						  const std::unordered_set<int> &selectedHiders,
						  const std::string &name,
						  const std::string &desc);
		void createPresetFromData(const nlohmann::json &data,
								  const std::string &name,
								  const std::string &desc);
		void removePreset(const int id);

		// Replaces illegal filesystem characters with '_'
		std::string fixFilename(const std::string &name) const;

		void applyPreset(const int presetId, ScoreContext &context) const;
	};
}