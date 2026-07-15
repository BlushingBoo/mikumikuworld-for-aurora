#include <algorithm>
#include <ctime>
#include <vector>

#ifdef _WIN32
#include <Windows.h>
#else
#include <cstdlib>
#endif

#include "IO.h"
#include "Localization.h"
#include "Utilities.h"

namespace MikuMikuWorld
{
	std::string Utilities::getCurrentDateTime()
	{
		std::time_t now = std::time(0);
		std::tm localTime = *std::localtime(&now);

		char buf[128];
		strftime(buf, 128, "%Y-%m-%d-%H-%M-%S", &localTime);

		return buf;
	}

	std::string Utilities::getSystemLocale()
	{
#ifdef _WIN32
		LPWSTR lpLocalName = new WCHAR[LOCALE_NAME_MAX_LENGTH];
		int result = GetUserDefaultLocaleName(lpLocalName, LOCALE_NAME_MAX_LENGTH);

		std::wstring wL = lpLocalName;
		wL = wL.substr(0, wL.find_first_of(L"-"));

		delete[] lpLocalName;
		return IO::wideStringToMb(wL);
#else
		const char* envLang = std::getenv("LANG");
		if (envLang)
		{
			std::string loc(envLang);
			size_t underscore = loc.find('_');
			if (underscore != std::string::npos)
			{
				return loc.substr(0, underscore);
			}
			size_t dot = loc.find('.');
			if (dot != std::string::npos)
			{
				return loc.substr(0, dot);
			}
			return loc;
		}
		return "en";
#endif
	}

	std::vector<std::string> Utilities::splitString(const std::string& base, const char delimiter)
	{
		std::vector<std::string> result;
		std::string buffer;

		for (const auto& character : base)
		{
			if (character == delimiter)
			{
				result.push_back(buffer);
				buffer.clear();
			}
			else
			{
				buffer += character;
			}
		}

		result.push_back(buffer);

		return result;
	}

	std::string Utilities::getDivisionString(const int div)
	{
		return IO::formatString(getString("division"), div);
	}

	float Utilities::centerImGuiItem(const float width)
	{
		return (ImGui::GetContentRegionAvail().x * 0.5f) - (width * 0.5f);
	}

	void Utilities::ImGuiCenteredText(const std::string& str)
	{
		Utilities::ImGuiCenteredText(str.c_str());
	}

	void Utilities::ImGuiCenteredText(const char * const str)
	{
		ImGui::SetCursorPosX((ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(str).x) * 0.5f);
		ImGui::Text(str);
	}

	bool Utilities::fp_eq(const double left, const double right, const double absoluteTolerance, const double relativeTolerance)
	{
		const auto pos_diff = std::abs(left - right);
		return pos_diff <= absoluteTolerance ? true : pos_diff <= std::ranges::max(std::abs(left), std::abs(right)) * relativeTolerance;
	}

	void drawShadedText(ImDrawList* const drawList, const ImVec2 textPos, const float fontSize, const ImU32 fontColor, const char * const text)
	{
		if (!drawList)
		{
			return;
		}

		drawList->AddText(ImGui::GetFont(), fontSize, textPos + ImVec2{ 0.75f, 1.0f }, 0xff111111, text);
		drawList->AddText(ImGui::GetFont(), fontSize, textPos, fontColor, text);
	}

	ResultStatus Result::getStatus() const
	{
		return status;
	}

	std::string Result::getMessage() const
	{
		return message;
	}
	
	bool Result::isOk() const
	{
		return status == ResultStatus::Success;
	}
	
	Result Result::Ok()
	{
		return Result(ResultStatus::Success);
	}
}
