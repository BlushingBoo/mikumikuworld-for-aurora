#pragma once

#include "Math.h"

namespace MikuMikuWorld
{
	const ImU32 measureTxtColor = ImGui::ColorConvertFloat4ToU32(ImVec4(1.00f, 1.00f, 1.00f, 1.00f));
	const ImU32 cursorColor = ImGui::ColorConvertFloat4ToU32(ImVec4(0.87f, 0.23f, 0.23f, 1.00f));
	const ImU32 tempoColor = ImGui::ColorConvertFloat4ToU32(ImVec4(0.52f, 0.87f, 0.35f, 1.00f));
	const ImU32 timeColor = ImGui::ColorConvertFloat4ToU32(ImVec4(0.85f, 0.71f, 0.05f, 1.00f));
	const ImU32 speedColor = ImGui::ColorConvertFloat4ToU32(ImVec4(0.84f, 0.25f, 0.16f, 1.00f));
	const ImU32 inactiveSpeedColor = ImGui::ColorConvertFloat4ToU32(ImVec4(0.99f, 0.35f, 0.25f, 0.50f));
	const ImU32 waypointColor = ImGui::ColorConvertFloat4ToU32(ImVec4(0.90f, 0.90f, 0.90f, 1.00f));
	const ImU32 selectionColor = ImGui::ColorConvertFloat4ToU32(ImVec4(0.40f, 0.40f, 0.40f, 0.45f));

	const Color currentLayerTint{ 1.0f, 1.0f, 1.0f, 1.0f };
	const Color hoverTint{ 1.0f, 1.0f, 1.0f, 0.70f };
	const Color otherLayerTint{ 0.5f, 0.5f, 0.5f, 1.0f };

	static auto generateDarkColor(const ImVec4& color)
	{
		return ImVec4(std::max(0.0f, color.x - 0.10f), 
					  std::max(0.0f, color.y - 0.10f),
		              std::max(0.0f, color.z - 0.10f), 
					  1.0f);
	}

	static ImVec4 generateHighlightColor(const ImVec4& color)
	{
		return ImVec4(std::min(1.00f, color.x + 0.10f), 
					  std::min(1.00f, color.y + 0.10f),
		              std::min(1.00f, color.z + 0.10f), 
					  1.0f);
	}
}
