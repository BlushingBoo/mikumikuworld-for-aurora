#pragma once

#include "Rendering/Framebuffer.h"
#include "Rendering/Renderer.h"
#include "ScoreContext.h"
#include "ScoreEditorTimeline.h"
#include <memory>

namespace MikuMikuWorld
{
	class ScorePreviewWindow
	{
	  private:
		Framebuffer framebuffer{ 1280, 720 };
		float noteSpeed{ 10.5f };

		float getCurrentTime(const ScoreContext& context, const ScoreEditorTimeline& timeline) const;
		float evaluateLayerSpeed(const Score& score, int layerId, float targetTime) const;
		float evaluateTimeSkipOffset(const Score& score, int layerId, float targetTime) const;
		float evaluateHiderAlpha(const Score& score, int layerId, float targetTime, bool isConnector) const;

		void renderStage(Renderer& renderer, const Score& score, float width, float height);
		void renderNotes(Renderer& renderer, const ScoreContext& context, float currentTime, float width, float height);

	  public:
		ScorePreviewWindow() = default;
		void update(ScoreContext& context, ScoreEditorTimeline& timeline, std::unique_ptr<Renderer>& renderer);
	};
}
