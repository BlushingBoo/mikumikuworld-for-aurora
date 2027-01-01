#include "Language.h"
#include "IO.h"
#include "File.h"

using namespace IO;

namespace MikuMikuWorld
{
	static std::string empty;

	Language::Language(const char* code, const std::string& filename)
	{
		this->code = code;
		read(filename);
	}

	Language::Language(const char* code,
	                   const std::unordered_map<std::string, std::string>& strings)
	{
		this->code = code;
		this->strings = strings;
	}

	void Language::read(const std::string& filename)
	{
		if (!File::exists(filename))
			return;

		File f(filename, "r, ccs=UNICODE");
		std::vector<std::string> lines = f.readAllLines();

		f.close();
		strings.reserve(lines.size());

		for (auto& line : lines)
		{
			line = trim(line);
			if (!line.size() || startsWith(line, "#") || startsWith(line, ","))
				continue;

			// Only the first comma separates, so that texts can have commas of their own
			const size_t comma = line.find(',');
			if (comma == std::string::npos)
				continue;
			std::string text = trim(line.substr(comma + 1));
			// Spreadsheet programs leave a comma behind for an empty third column
			while (!text.empty() && text.back() == ',')
				text.pop_back();
			strings[trim(line.substr(0, comma))] = trim(text);
		}
	}

	const char* Language::getCode() const { return code.c_str(); }

	const bool Language::containsString(const std::string& key)
	{
		return strings.find(key) != strings.end();
	}

	const char* Language::getString(const std::string& key) const
	{
		const auto& it = strings.find(key);

		// imgui dies if the window/header title is empty
		return it != strings.end() ? it->second.c_str() : key.c_str();
	}
}