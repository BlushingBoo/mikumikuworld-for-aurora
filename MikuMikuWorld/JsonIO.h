#pragma once

#include <optional>
#include <unordered_set>

#include <json.hpp>

#include "Note.h"
#include "Score.h"

namespace mmw = MikuMikuWorld;

namespace jsonIO
{
	static bool arrayHasData(const nlohmann::json &js, const char *const key)
	{
		return js.contains(key) && js[key].is_array() && js[key].size();
	}

	template <typename T>
	T tryGetValue(const nlohmann::json &js, const char *const key, const T def = {})
	{
		return js.contains(key) ? (T)js[key] : def;
	}

	/// @brief Get the index of an element stored in a Sonolus entity data array.
	/// @param sonolusDataArray The data array of a Sonolus entity
	/// @param key The variable's name; it is not a key in the traditional JSON sense
	/// @return The index of the element in the data array or -1 if not found
	/// @throw std::runtime_error - When the provided JSON is not an array
	size_t getIndexOfElemFromSonolusDataArray(const nlohmann::json &sonolusDataArray, std::string_view key);

	/// @brief Get the value of an element stored in a Sonolus entity data array.
	/// @brief Sonolus stores entity data in an array where each element is composed of a 
	/// @brief "name" key that stores the variable's name, and a "value" or "ref" key that
	/// @brief stores the variable's value.
	/// @tparam T The data type of the variable's value
	/// @param sonolusDataArray The data array of a Sonolus entity
	/// @param key The variable's name; it is not a key in the traditional JSON sense
	/// @param def The value we want to return if the variable is not present in the data array
	/// @return The variable's value or its default value, if that's the case
	/// @throw std::runtime_error - When no default value is given and the required data is not found or properly structured
	template <typename T>
	T tryGetValueFromSonolusDataArray(const nlohmann::json &sonolusDataArray, std::string_view key, const std::optional<const T> def = std::nullopt)
	{
		if (!sonolusDataArray.is_array())
		{
			throw std::runtime_error("Error: Expected a Sonolus JSON data array but got something else instead");
		}

		if (!sonolusDataArray.size())
		{
			if (def)
			{
				return *def;
			}
			else
			{
				throw std::runtime_error("Error: The Sonolus JSON data array is empty");
			}
		}

		for (const auto &element : sonolusDataArray)
		{
			if (!element.contains("name") ||
				element["name"].template get<decltype(key)>() != key)
			{
				continue;
			}

			if (element.contains("value"))
			{
				return element["value"].template get<T>();
			}
			else if (element.contains("ref"))
			{
				return element["ref"].template get<T>();
			}
			else if (def)
			{
				return *def;
			}
			else
			{
				throw std::runtime_error("Error: The Sonolus entity name was found but its value is not present in the data array");
			}
		}

		if (def)
		{
			return *def;
		}
		else
		{
			throw std::runtime_error("Error: The JSON data array is not a Sonolus entity data array");
		}
	}

	static mmw::Vector2 tryGetValue(const nlohmann::json &js, const char *const key, const mmw::Vector2 def)
	{
		mmw::Vector2 v = def;
		if (js.contains(key))
		{
			v.x = tryGetValue<float>(js[key], "x", def.x);
			v.y = tryGetValue<float>(js[key], "y", def.y);
		}

		return v;
	}

	static mmw::Color tryGetValue(const nlohmann::json &js, const char *const key, const mmw::Color def)
	{
		mmw::Color c = def;
		if (js.contains(key))
		{
			c.r = tryGetValue<float>(js[key], "r", def.r);
			c.g = tryGetValue<float>(js[key], "g", def.g);
			c.b = tryGetValue<float>(js[key], "b", def.b);
			c.a = tryGetValue<float>(js[key], "a", def.a);
		}

		return c;
	}

	/// @brief Deserialize note
	/// @param data - The note in JSON format
	/// @param type - The note type
	/// @return The note in binary format
	mmw::Note jsonToNote(const nlohmann::json &data, mmw::NoteType type, mmw::Score &score);

	/// @brief Serialize note
	/// @param note - The note to serialize
	/// @return The note in JSON format
	nlohmann::json noteToJson(const mmw::Note &note, const mmw::Score &score);

	nlohmann::json serializeTimeSkips(const std::unordered_map<int, mmw::TimeSkip> &timeSkips);
	nlohmann::json timeSkipToJson(const mmw::TimeSkip &timeSkip);
	mmw::TimeSkip jsonToTimeSkip(const nlohmann::json &data);

	nlohmann::json serializeHiders(const std::unordered_map<int, mmw::Hider> &hiders);
	nlohmann::json hiderToJson(const mmw::Hider &hider);
	mmw::Hider jsonToHider(const nlohmann::json &data);

	nlohmann::json serializeSelection(const mmw::Score &score,
									  const std::unordered_set<int> &selection,
									  const std::unordered_set<int> &speedChangeSelection,
									  int baseTick = 0);

	nlohmann::json serializeSelection(const mmw::Score &score,
									  const std::unordered_set<int> &noteSelection,
									  const std::unordered_set<int> &speedChangeSelection,
									  const std::unordered_set<int> &timeSkipSelection,
									  const std::unordered_set<int> &hiderSelection,
									  const int baseTick = 0);
}
