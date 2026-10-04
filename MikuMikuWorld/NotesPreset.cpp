#include <execution>
#include <filesystem>
#include <fstream>

#include "Application.h"
#include "File.h"
#include "IO.h"
#include "JsonIO.h"
#include "NotesPreset.h"
#include "Utilities.h"

using nlohmann::json;

namespace MikuMikuWorld
{
	NotesPreset::NotesPreset(const int _id, const std::string _name)
		: ID{_id}
		, name{_name}
	{
	}

	NotesPreset::NotesPreset() : ID{-1}, name{""}, description{""}
	{
	}

	std::string NotesPreset::getName() const
	{
		return name;
	}

	std::string NotesPreset::getFilename() const
	{
		return filename;
	}

	int NotesPreset::getID() const
	{
		return ID;
	}

	Result NotesPreset::read(const std::string &filepath)
	{
		std::wstring wFilename = IO::mbToWideStr(filepath);
		if (!std::filesystem::exists(wFilename))
			return Result(ResultStatus::Error, "The preset file " + filepath + " does not exist.");

		std::ifstream file(wFilename);

		file >> data;
		file.close();

		filename = IO::File::getFilenameWithoutExtension(filepath);
		if (data.find("name") != data.end())
			name = data["name"];

		if (data.find("description") != data.end())
			description = data["description"];

		if (data.find("notes") == data.end() &&
			data.find("holds") == data.end() &&
			data.find("speedChanges") == data.end() &&
			data.find("timeSkips") == data.end() &&
			data.find("hiders") == data.end())
			return Result(ResultStatus::Warning,
						  "The preset " + name + " does not contain any notes, speed changes, time skips, or hiders data. Skipping...");

		return Result::Ok();
	}

	void NotesPreset::write(const std::string filepath, const bool overwrite)
	{
		std::wstring wFilename = IO::mbToWideStr(filepath);
		if (!overwrite)
		{
			int count = 1;
			std::wstring suffix = L".json";

			while (std::filesystem::exists(wFilename + suffix))
				suffix = L"(" + std::to_wstring(count++) + L").json";

			wFilename += suffix;
		}

		data["name"] = name;
		data["description"] = description;

		std::ofstream file(wFilename);

		file << std::setw(2) << data;
		file.flush();
		file.close();
	}

	void PresetManager::loadPresets(const std::string &path)
	{
		std::wstring wPath = IO::mbToWideStr(path);
		if (!std::filesystem::exists(wPath))
			return;

		std::vector<std::string> filenames;
		for (const auto &file : std::filesystem::directory_iterator(wPath))
		{
			// look only for json files and ignore any dot files present
			std::wstring wFilename = file.path().filename().wstring();
			if (file.path().extension().wstring() == L".json" && wFilename[0] != L'.')
				filenames.push_back(IO::wideStringToMb(file.path().wstring()));
		}

		std::mutex m2;
		presets.reserve(filenames.size());

		std::vector<Result> warnings;
		std::vector<Result> errors;

		std::for_each(std::execution::par, filenames.begin(), filenames.end(),
					  [this, &warnings, &errors, &m2](const auto &filename)
		{
			int id = nextPresetID++;

			NotesPreset preset(id, "");
			Result result = preset.read(filename);
			{
				std::lock_guard<std::mutex> lock{m2};

				if (result.getStatus() == ResultStatus::Success)
					presets.emplace(id, std::move(preset));
				else if (result.getStatus() == ResultStatus::Warning)
					warnings.push_back(result);
				else if (result.getStatus() == ResultStatus::Error)
					errors.push_back(result);
			}
		});

		if (errors.size())
		{
			std::string message;
			for (auto &error : errors)
				message += "- " + error.getMessage() + "\n";

			IO::messageBox(APP_NAME,
						   message,
						   IO::MessageBoxButtons::Ok,
						   IO::MessageBoxIcon::Error);
		}

		if (warnings.size())
		{
			std::string message;
			for (auto &warning : warnings)
				message += "- " + warning.getMessage() + "\n";

			IO::messageBox(APP_NAME,
						   message,
						   IO::MessageBoxButtons::Ok,
						   IO::MessageBoxIcon::Warning);
		}
	}

	void PresetManager::savePresets(const std::string &path)
	{
		std::wstring wPath = IO::mbToWideStr(path);
		std::filesystem::path libPath{wPath};
		if (!std::filesystem::exists(wPath))
			std::filesystem::create_directory(wPath);

		for (const std::string &filename : deletePresets)
		{
			std::wstring wFullPath = IO::mbToWideStr((libPath / filename).string()) + L".json";
			if (std::filesystem::exists(wFullPath))
				std::filesystem::remove(wFullPath);
		}

		std::for_each(std::execution::par, createPresets.begin(), createPresets.end(),
					  [this, &libPath](int id)
		{
			if (presets.find(id) != presets.end())
			{
				NotesPreset &preset = presets.at(id);

				// filename without extension
				// we will add the extension later after determining what the final
				// filename should be
				const auto filename = (libPath / fixFilename(preset.getName())).string();
				preset.write(filename, false);
			}
		});
	}

	void PresetManager::createPreset(const Score &score,
									 const std::unordered_set<int> &selectedNotes,
									 const std::unordered_set<int> &selectedSpeedChanges,
									 const std::unordered_set<int> &selectedTimeSkips,
									 const std::unordered_set<int> &selectedHiders,
									 const std::string &name,
									 const std::string &desc)
	{
		if (!(selectedNotes.size() + selectedSpeedChanges.size() + selectedTimeSkips.size() + selectedHiders.size()) || !name.size())
			return;

		NotesPreset preset(nextPresetID++, name);
		preset.name = name;
		preset.description = desc;

		int baseTick = INT_MAX;
		if (!selectedNotes.empty())
		{
			int earliestNoteID = *std::min_element(selectedNotes.begin(), selectedNotes.end(),
				[&score](int id1, int id2)
				{
					return score.notes.at(id1).tick < score.notes.at(id2).tick;
				});
			baseTick = std::min(baseTick, score.notes.at(earliestNoteID).tick);
		}

		if (!selectedSpeedChanges.empty())
		{
			int earliestSCID = *std::min_element(selectedSpeedChanges.begin(), selectedSpeedChanges.end(),
				[&score](int id1, int id2)
				{
					return score.speedChanges.at(id1).tick < score.speedChanges.at(id2).tick;
				});
			baseTick = std::min(baseTick, score.speedChanges.at(earliestSCID).tick);
		}

		if (!selectedTimeSkips.empty())
		{
			int earliestTSID = *std::min_element(selectedTimeSkips.begin(), selectedTimeSkips.end(),
				[&score](int id1, int id2)
				{
					return score.timeSkips.at(id1).tick < score.timeSkips.at(id2).tick;
				});
			baseTick = std::min(baseTick, score.timeSkips.at(earliestTSID).tick);
		}

		if (!selectedHiders.empty())
		{
			int earliestHiderID = *std::min_element(selectedHiders.begin(), selectedHiders.end(),
				[&score](int id1, int id2)
				{
					return score.hiders.at(id1).tick < score.hiders.at(id2).tick;
				});
			baseTick = std::min(baseTick, score.hiders.at(earliestHiderID).tick);
		}

		if (baseTick == INT_MAX)
		{
			baseTick = 0;
		}
		preset.data = jsonIO::serializeSelection(score,
												 selectedNotes,
												 selectedSpeedChanges,
												 selectedTimeSkips,
												 selectedHiders,
												 baseTick);

		presets[preset.getID()] = preset;
		createPresets.push_back(preset.getID());
	}

	void PresetManager::createPresetFromData(const nlohmann::json &data,
											 const std::string &name,
											 const std::string &desc)
	{
		if (data.empty() || !name.size())
			return;

		NotesPreset preset(nextPresetID++, name);
		preset.name = name;
		preset.description = desc;
		preset.data = data;

		presets[preset.getID()] = preset;
		createPresets.push_back(preset.getID());
	}

	void PresetManager::removePreset(const int id)
	{
		if (presets.find(id) == presets.end())
			return;

		const auto &preset = presets.at(id);
		if (preset.getFilename().size())
			deletePresets.push_back(preset.getFilename());

		presets.erase(id);
	}

	std::string PresetManager::fixFilename(const std::string &name) const
	{
		std::string result = name;
		constexpr std::array invalidFilenameChars{'\\', '/', '\"', '|', '<',
															'>',  '?', '*',  ':'};
		for (char c : invalidFilenameChars)
		{
			std::replace(result.begin(), result.end(), c, '_');
		}

		return result;
	}

	void PresetManager::applyPreset(const int presetId, ScoreContext &context) const
	{
		if (presets.find(presetId) == presets.end())
			return;

		const json data = presets.at(presetId).data;
		if (jsonIO::arrayHasData(data, "notes") ||
			jsonIO::arrayHasData(data, "holds") ||
			jsonIO::arrayHasData(data, "speedChanges") ||
			jsonIO::arrayHasData(data, "timeSkips") ||
			jsonIO::arrayHasData(data, "hiders"))
		{
			context.doPasteData(data, false);
		}
	}
}
