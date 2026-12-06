#include "ScorePreviewWindow.h"
#include "Tempo.h"
#include "ImGui/imgui.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace MikuMikuWorld
{
	namespace
	{
		constexpr float PI = 3.14159265358979323846f;

		// Map a normalized lane position [0, 1] onto the bottom judgment arc
		ImVec2 getArcPoint(float normLane, const ImVec2& origin, const ImVec2& size)
		{
			// Arc spans from -55 deg to +55 deg around bottom-center
			float angle = (normLane - 0.5f) * (110.0f * PI / 180.0f);
			float radiusX = size.x * 0.44f;
			float radiusY = size.y * 0.48f;
			float arcCenterY = origin.y + size.y * 0.38f;
			float centerX = origin.x + size.x * 0.5f;

			return ImVec2(
				centerX + std::sin(angle) * radiusX,
				arcCenterY + std::cos(angle) * radiusY
			);
		}

		ImVec2 getPortalCenter(const ImVec2& origin, const ImVec2& size)
		{
			return ImVec2(origin.x + size.x * 0.5f, origin.y + size.y * 0.14f);
		}

		ImVec2 lerpVec2(const ImVec2& a, const ImVec2& b, float t)
		{
			return ImVec2(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t);
		}
	}

	float ScorePreviewWindow::getCurrentTime(const ScoreContext& context, const ScoreEditorTimeline& timeline) const
	{
		if (timeline.isPlaying())
		{
			return timeline.getTime();
		}
		return accumulateDuration(context.cursorTick, TICKS_PER_BEAT, context.score.tempoChanges);
	}

	float ScorePreviewWindow::evaluateLayerSpeed(const Score& score, int layerId, float targetTime) const
	{
		float speed = 1.0f;
		const SpeedChange* prevSc = nullptr;
		float prevTime = 0.0f;

		std::vector<const SpeedChange*> layerChanges;
		for (const auto& [_, sc] : score.speedChanges)
		{
			if (sc.layer_id == layerId)
				layerChanges.push_back(&sc);
		}
		std::sort(layerChanges.begin(), layerChanges.end(), [](const SpeedChange* a, const SpeedChange* b) {
			return a->tick < b->tick;
		});

		for (const SpeedChange* sc : layerChanges)
		{
			float scTime = accumulateDuration(sc->tick, TICKS_PER_BEAT, score.tempoChanges);
			if (scTime > targetTime)
			{
				if (prevSc && prevSc->interpolation && scTime > prevTime)
				{
					float alpha = (targetTime - prevTime) / (scTime - prevTime);
					float nextSpeed = sc->speedAddition ? (speed + sc->speed) : sc->speed;
					speed = speed + (nextSpeed - speed) * alpha;
				}
				break;
			}
			speed = sc->speedAddition ? (speed + sc->speed) : sc->speed;
			prevSc = sc;
			prevTime = scTime;
		}
		return speed;
	}

	float ScorePreviewWindow::evaluateTimeSkipOffset(const Score& score, int layerId, float targetTime) const
	{
		float offset = 0.0f;
		for (const auto& [_, ts] : score.timeSkips)
		{
			if (ts.layer_id != layerId)
				continue;
			float tsTime = accumulateDuration(ts.tick, TICKS_PER_BEAT, score.tempoChanges);
			if (tsTime <= targetTime)
			{
				offset += ts.skip * 0.5f;
			}
		}
		return offset;
	}

	float ScorePreviewWindow::evaluateHiderAlpha(const Score& score, int layerId, float targetTime, bool isConnector) const
	{
		float alpha = 1.0f;
		for (const auto& [_, h] : score.hiders)
		{
			if (h.layer_id != layerId || h.isConnector != isConnector)
				continue;
			float hTime = accumulateDuration(h.tick, TICKS_PER_BEAT, score.tempoChanges);
			if (hTime <= targetTime)
			{
				float hAlpha = std::clamp(h.opacity / 100.0f, 0.0f, 1.0f);
				alpha = h.opacityMultiplication ? (alpha * hAlpha) : hAlpha;
			}
		}
		return alpha;
	}

	void ScorePreviewWindow::update(ScoreContext& context, ScoreEditorTimeline& timeline, std::unique_ptr<Renderer>& renderer)
	{
		ImGui::SetNextItemWidth(140.0f);
		ImGui::SliderFloat("##preview_speed", &noteSpeed, 1.0f, 12.0f, "Speed: %.1f");
		ImGui::SameLine();
		float currentTime = getCurrentTime(context, timeline);
		ImGui::Text("Time: %.2fs", currentTime);

		ImVec2 origin = ImGui::GetCursorScreenPos();
		ImVec2 avail = ImGui::GetContentRegionAvail();
		if (avail.x < 32.0f || avail.y < 32.0f)
			return;

		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->PushClipRect(origin, ImVec2(origin.x + avail.x, origin.y + avail.y), true);

		// Background gradient
		dl->AddRectFilledMultiColor(
			origin,
			ImVec2(origin.x + avail.x, origin.y + avail.y),
			IM_COL32(18, 12, 34, 255),
			IM_COL32(18, 12, 34, 255),
			IM_COL32(10, 18, 42, 255),
			IM_COL32(10, 18, 42, 255)
		);

		ImVec2 portal = getPortalCenter(origin, avail);
		float baseScale = std::min(avail.x, avail.y) / 600.0f;

		// Judgment arc curve & 7 receptor circles
		constexpr int ARC_SEGMENTS = 48;
		std::vector<ImVec2> arcPoints;
		arcPoints.reserve(ARC_SEGMENTS + 1);
		for (int i = 0; i <= ARC_SEGMENTS; ++i)
		{
			arcPoints.push_back(getArcPoint(static_cast<float>(i) / ARC_SEGMENTS, origin, avail));
		}
		dl->AddPolyline(arcPoints.data(), static_cast<int>(arcPoints.size()), IM_COL32(220, 235, 255, 200), 0, 3.0f * baseScale);

		constexpr int RECEPTOR_COUNT = 7;
		for (int i = 0; i < RECEPTOR_COUNT; ++i)
		{
			float norm = static_cast<float>(i) / static_cast<float>(RECEPTOR_COUNT - 1);
			ImVec2 pt = getArcPoint(norm, origin, avail);
			dl->AddLine(portal, pt, IM_COL32(120, 150, 220, 35), 1.5f * baseScale);
			dl->AddCircle(pt, 18.0f * baseScale, IM_COL32(255, 255, 255, 140), 24, 2.0f * baseScale);
			dl->AddCircleFilled(pt, 10.0f * baseScale, IM_COL32(255, 255, 255, 220), 20);
		}

		// Top-center spawn portal circle
		float portalR = 28.0f * baseScale;
		dl->AddCircleFilled(portal, portalR, IM_COL32(8, 10, 18, 255), 32);
		dl->AddCircle(portal, portalR, IM_COL32(230, 240, 255, 220), 32, 2.5f * baseScale);
		dl->AddCircle(portal, portalR * 1.25f, IM_COL32(180, 210, 255, 110), 32, 1.5f * baseScale);

		const Score& score = context.score;
		int totalLanes = NUM_LANES + score.metadata.laneExtension * 2;
		float laneOffset = static_cast<float>(score.metadata.laneExtension);
		float approachDuration = std::max(0.25f, 11.5f / std::max(1.0f, noteSpeed));

		auto computeProgress = [&](const Note& n) -> float {
			float noteTime = accumulateDuration(n.tick, TICKS_PER_BEAT, score.tempoChanges);
			float speed = evaluateLayerSpeed(score, n.layer_id, currentTime);
			float skip = evaluateTimeSkipOffset(score, n.layer_id, currentTime);
			float dt = (noteTime + skip) - currentTime;
			return 1.0f - (dt * speed / approachDuration);
		};

		auto getNoteScreenPos = [&](const Note& n, float progress) -> ImVec2 {
			float centerLane = (n.lane + laneOffset + n.width * 0.5f) / static_cast<float>(totalLanes);
			centerLane = std::clamp(centerLane, 0.0f, 1.0f);
			ImVec2 target = getArcPoint(centerLane, origin, avail);
			// Perspective acceleration from portal to judgment arc
			float t = std::pow(std::clamp(progress, 0.0f, 1.1f), 1.65f);
			return lerpVec2(portal, target, t);
		};

		// Draw hold connectors
		for (const auto& [holdId, hold] : score.holdNotes)
		{
			auto startIt = score.notes.find(hold.hold_start.ID);
			auto endIt = score.notes.find(hold.hold_end.ID);
			if (startIt == score.notes.end() || endIt == score.notes.end())
				continue;

			std::vector<const Note*> chain;
			chain.push_back(&startIt->second);
			for (const auto& step : hold.steps)
			{
				if (step.step_type == HoldStepType::Hidden)
					continue;
				auto sIt = score.notes.find(step.ID);
				if (sIt != score.notes.end())
					chain.push_back(&sIt->second);
			}
			chain.push_back(&endIt->second);

			float connAlpha = evaluateHiderAlpha(score, startIt->second.layer_id, currentTime, true);
			if (connAlpha <= 0.01f)
				continue;

			ImU32 ribbonCol = IM_COL32(60, 220, 175, static_cast<int>(140 * connAlpha));
			for (size_t i = 0; i + 1 < chain.size(); ++i)
			{
				float p1 = computeProgress(*chain[i]);
				float p2 = computeProgress(*chain[i + 1]);
				if (p1 < 0.0f && p2 < 0.0f)
					continue;
				if (p1 > 1.05f && p2 > 1.05f)
					continue;

				float cp1 = std::clamp(p1, 0.0f, 1.0f);
				float cp2 = std::clamp(p2, 0.0f, 1.0f);
				ImVec2 pos1 = getNoteScreenPos(*chain[i], cp1);
				ImVec2 pos2 = getNoteScreenPos(*chain[i + 1], cp2);
				float thickness = (6.0f + 14.0f * ((cp1 + cp2) * 0.5f)) * baseScale;
				dl->AddLine(pos1, pos2, ribbonCol, thickness);
			}
		}

		// Draw individual notes
		for (const auto& [id, note] : score.notes)
		{
			if (note.getStepType() == HoldStepType::Hidden)
				continue;

			float progress = computeProgress(note);
			if (progress < 0.0f || progress > 1.02f)
				continue;

			float noteAlpha = evaluateHiderAlpha(score, note.layer_id, currentTime, false);
			if (noteAlpha <= 0.01f)
				continue;

			int a = static_cast<int>(255 * noteAlpha);
			ImVec2 pos = getNoteScreenPos(note, progress);
			float r = (6.0f + 14.0f * std::clamp(progress, 0.0f, 1.0f)) * baseScale;

			if (note.isFlick())
			{
				ImVec2 p1(pos.x, pos.y - r * 1.1f);
				ImVec2 p2(pos.x - r * 0.95f, pos.y + r * 0.8f);
				ImVec2 p3(pos.x + r * 0.95f, pos.y + r * 0.8f);
				dl->AddTriangleFilled(p1, p2, p3, IM_COL32(255, 80, 145, a));
				dl->AddTriangle(p1, p2, p3, IM_COL32(255, 220, 235, a), 2.0f * baseScale);
			}
			else if (note.getType() == NoteType::HoldStart || note.getType() == NoteType::HoldEnd)
			{
				dl->AddCircleFilled(pos, r, IM_COL32(45, 225, 165, a), 24);
				dl->AddCircle(pos, r, IM_COL32(220, 255, 240, a), 24, 2.0f * baseScale);
			}
			else if (note.getType() == NoteType::HoldMid)
			{
				dl->AddCircleFilled(pos, r * 0.65f, IM_COL32(80, 245, 190, a), 16);
			}
			else
			{
				dl->AddCircleFilled(pos, r, IM_COL32(50, 175, 255, a), 24);
				dl->AddCircle(pos, r, IM_COL32(220, 245, 255, a), 24, 2.0f * baseScale);
			}
		}

		dl->PopClipRect();
		ImGui::Dummy(avail);
	}
}
