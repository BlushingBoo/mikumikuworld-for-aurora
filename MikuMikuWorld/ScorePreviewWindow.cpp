#include "ScorePreviewWindow.h"
#include "ApplicationConfiguration.h"
#include "Localization.h"
#include "ResourceManager.h"
#include "UI.h"
#include "Tempo.h"
#include "ImGui/imgui.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace MikuMikuWorld
{
	namespace
	{
		// Perspective stage constants (normalized to viewport)
		constexpr float TOP_Y_RATIO = 0.14f;
		constexpr float BOTTOM_Y_RATIO = 0.86f;
		constexpr float TOP_WIDTH_RATIO = 0.16f;
		constexpr float BOTTOM_WIDTH_RATIO = 0.72f;

		float perspectiveY(float progress, float width, float height, float& outHalfWidth)
		{
			// progress: 0.0 = vanishing/horizon (top), 1.0 = judgment line (bottom)
			float t = std::clamp(progress, -0.2f, 1.25f);
			// Non-linear perspective curve for authentic 3D depth feel
			float persp = t <= 0.0f ? t * 0.35f : std::pow(t, 2.2f);
			float topY = height * TOP_Y_RATIO;
			float botY = height * BOTTOM_Y_RATIO;
			float topHalfW = width * TOP_WIDTH_RATIO * 0.5f;
			float botHalfW = width * BOTTOM_WIDTH_RATIO * 0.5f;

			outHalfWidth = topHalfW + (botHalfW - topHalfW) * persp;
			return topY + (botY - topY) * persp;
		}

		float laneToScreenX(float lane, float totalLanes, float centerX, float halfWidth)
		{
			float norm = (lane / totalLanes) * 2.0f - 1.0f;
			return centerX + norm * halfWidth;
		}
	}

	float ScorePreviewWindow::getCurrentTime(const ScoreContext& context, const ScoreEditorTimeline& timeline) const
	{
		if (timeline.isPlaying())
		{
			return timeline.time;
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

	void ScorePreviewWindow::renderStage(Renderer& renderer, const Score& score, float width, float height)
	{
		int texIdx = ResourceManager::getTexture("default");
		if (texIdx == -1)
			return;
		const Texture& tex = ResourceManager::textures[texIdx];

		float centerX = width * 0.5f;
		float topHalfW = 0.0f;
		float botHalfW = 0.0f;
		float topY = perspectiveY(0.0f, width, height, topHalfW);
		float botY = perspectiveY(1.0f, width, height, botHalfW);

		// Stage lane background
		renderer.drawQuad(
			{ centerX - topHalfW, topY },
			{ centerX + topHalfW, topY },
			{ centerX + botHalfW, botY },
			{ centerX - botHalfW, botY },
			tex, 0.0f, 1.0f, 0.0f, 1.0f,
			{ 0.06f, 0.07f, 0.12f, 0.92f }, 0);

		int totalLanes = NUM_LANES + score.metadata.laneExtension * 2;
		for (int i = 0; i <= totalLanes; ++i)
		{
			float norm = static_cast<float>(i) / static_cast<float>(totalLanes);
			float xTop = centerX + (norm * 2.0f - 1.0f) * topHalfW;
			float xBot = centerX + (norm * 2.0f - 1.0f) * botHalfW;
			float lineW = (i == 0 || i == totalLanes) ? 2.5f : 1.0f;
			Color lineCol = (i == 0 || i == totalLanes)
				? Color{ 0.45f, 0.78f, 0.95f, 0.85f }
				: Color{ 0.35f, 0.40f, 0.55f, 0.45f };

			renderer.drawQuad(
				{ xTop - lineW * 0.3f, topY },
				{ xTop + lineW * 0.3f, topY },
				{ xBot + lineW * 0.5f, botY },
				{ xBot - lineW * 0.5f, botY },
				tex, 0.0f, 1.0f, 0.0f, 1.0f,
				lineCol, 1);
		}

		// Judgment line
		renderer.drawQuad(
			{ centerX - botHalfW * 1.03f, botY - 2.5f },
			{ centerX + botHalfW * 1.03f, botY - 2.5f },
			{ centerX + botHalfW * 1.03f, botY + 2.5f },
			{ centerX - botHalfW * 1.03f, botY + 2.5f },
			tex, 0.0f, 1.0f, 0.0f, 1.0f,
			{ 0.25f, 0.90f, 1.0f, 0.95f }, 2);
	}

	void ScorePreviewWindow::renderNotes(Renderer& renderer, const ScoreContext& context, float currentTime, float width, float height)
	{
		int texIdx = ResourceManager::getTexture("default");
		if (texIdx == -1)
			return;
		const Texture& tex = ResourceManager::textures[texIdx];

		const Score& score = context.score;
		float centerX = width * 0.5f;
		int totalLanes = NUM_LANES + score.metadata.laneExtension * 2;
		float laneOffset = static_cast<float>(score.metadata.laneExtension);

		// Approach duration in seconds based on noteSpeed
		float approachDuration = std::max(0.25f, 11.5f / std::max(1.0f, noteSpeed));

		auto computeProgress = [&](const Note& n, float& outTime) -> float {
			outTime = accumulateDuration(n.tick, TICKS_PER_BEAT, score.tempoChanges);
			float speed = evaluateLayerSpeed(score, n.layer_id, currentTime);
			float skip = evaluateTimeSkipOffset(score, n.layer_id, currentTime);
			float dt = (outTime + skip) - currentTime;
			return 1.0f - (dt * speed / approachDuration);
		};

		// Draw hold connectors first
		for (const auto& [holdId, hold] : score.holdNotes)
		{
			auto startIt = score.notes.find(hold.start.ID);
			auto endIt = score.notes.find(hold.end.ID);
			if (startIt == score.notes.end() || endIt == score.notes.end())
				continue;

			std::vector<const Note*> chain;
			chain.push_back(&startIt->second);
			for (const auto& step : hold.steps)
			{
				if (step.type == HoldStepType::Hidden)
					continue;
				auto sIt = score.notes.find(step.ID);
				if (sIt != score.notes.end())
					chain.push_back(&sIt->second);
			}
			chain.push_back(&endIt->second);

			float connAlpha = evaluateHiderAlpha(score, startIt->second.layer_id, currentTime, true);
			if (connAlpha <= 0.01f)
				continue;

			for (size_t i = 0; i + 1 < chain.size(); ++i)
			{
				const Note* n1 = chain[i];
				const Note* n2 = chain[i + 1];

				float t1 = 0.0f, t2 = 0.0f;
				float p1 = computeProgress(*n1, t1);
				float p2 = computeProgress(*n2, t2);

				if (p1 < 0.0f && p2 < 0.0f)
					continue;
				if (p1 > 1.05f && p2 > 1.05f)
					continue;

				float cp1 = std::clamp(p1, 0.0f, 1.0f);
				float cp2 = std::clamp(p2, 0.0f, 1.0f);

				float hw1 = 0.0f, hw2 = 0.0f;
				float y1 = perspectiveY(cp1, width, height, hw1);
				float y2 = perspectiveY(cp2, width, height, hw2);

				float x1L = laneToScreenX(n1->lane + laneOffset, totalLanes, centerX, hw1);
				float x1R = laneToScreenX(n1->lane + laneOffset + n1->width, totalLanes, centerX, hw1);
				float x2L = laneToScreenX(n2->lane + laneOffset, totalLanes, centerX, hw2);
				float x2R = laneToScreenX(n2->lane + laneOffset + n2->width, totalLanes, centerX, hw2);

				renderer.drawQuad(
					{ x2L, y2 }, { x2R, y2 }, { x1R, y1 }, { x1L, y1 },
					tex, 0.0f, 1.0f, 0.0f, 1.0f,
					{ 0.18f, 0.82f, 0.62f, 0.55f * connAlpha }, 3);
			}
		}

		// Draw individual notes
		for (const auto& [id, note] : score.notes)
		{
			if (note.getStepType() == HoldStepType::Hidden)
				continue;

			float noteTime = 0.0f;
			float progress = computeProgress(note, noteTime);
			if (progress < 0.0f || progress > 1.02f)
				continue;

			float noteAlpha = evaluateHiderAlpha(score, note.layer_id, currentTime, false);
			if (noteAlpha <= 0.01f)
				continue;

			float halfW = 0.0f;
			float y = perspectiveY(progress, width, height, halfW);
			float xL = laneToScreenX(note.lane + laneOffset, totalLanes, centerX, halfW);
			float xR = laneToScreenX(note.lane + laneOffset + note.width, totalLanes, centerX, halfW);
			float noteH = std::max(3.0f, 12.0f * std::clamp(progress, 0.15f, 1.0f));

			Color noteCol{ 0.25f, 0.78f, 1.0f, noteAlpha };
			if (note.isFlick())
				noteCol = { 1.0f, 0.35f, 0.62f, noteAlpha };
			else if (note.getType() == NoteType::HoldStart || note.getType() == NoteType::HoldEnd)
				noteCol = { 0.22f, 0.90f, 0.65f, noteAlpha };
			else if (note.getType() == NoteType::HoldMid)
			{
				noteCol = { 0.35f, 0.95f, 0.72f, noteAlpha };
				noteH *= 0.7f;
			}

			renderer.drawQuad(
				{ xL, y - noteH * 0.5f },
				{ xR, y - noteH * 0.5f },
				{ xR, y + noteH * 0.5f },
				{ xL, y + noteH * 0.5f },
				tex, 0.0f, 1.0f, 0.0f, 1.0f,
				noteCol, 4);
		}
	}

	void ScorePreviewWindow::update(ScoreContext& context, ScoreEditorTimeline& timeline, std::unique_ptr<Renderer>& renderer)
	{
		if (!renderer)
			return;

		ImGui::SetNextItemWidth(140.0f);
		ImGui::SliderFloat("##preview_speed", &noteSpeed, 1.0f, 12.0f, "Speed: %.1f");
		ImGui::SameLine();
		float currentTime = getCurrentTime(context, timeline);
		ImGui::Text("Time: %.2fs", currentTime);

		ImVec2 avail = ImGui::GetContentRegionAvail();
		if (avail.x < 32.0f || avail.y < 32.0f)
			return;

		unsigned int targetW = static_cast<unsigned int>(avail.x);
		unsigned int targetH = static_cast<unsigned int>(avail.y);
		if (framebuffer.getWidth() != targetW || framebuffer.getHeight() != targetH)
		{
			framebuffer.resize(targetW, targetH);
		}

		framebuffer.bind();
		framebuffer.clear();

		renderer->beginBatch();
		renderStage(*renderer, context.score, static_cast<float>(targetW), static_cast<float>(targetH));
		renderNotes(*renderer, context, currentTime, static_cast<float>(targetW), static_cast<float>(targetH));
		renderer->endBatch();

		// Unbind back to default framebuffer
		glBindFramebuffer(GL_FRAMEBUFFER, 0);

		ImGui::Image(reinterpret_cast<ImTextureID>(static_cast<uintptr_t>(framebuffer.getTexture())),
		             avail, ImVec2(0, 1), ImVec2(1, 0));
	}
}
