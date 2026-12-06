#pragma once

#include "Rendering/Renderer.h"
#include "ScoreContext.h"
#include "ScoreEditorTimeline.h"
#include <memory>

namespace MikuMikuWorld
{
	class ScorePreviewWindow
	{
	  private:
		float noteSpeed{ 10.5f };

		float getCurrentTime(const ScoreContext& context, const ScoreEditorTimeline& timeline) const;
		float evaluateLayerSpeed(const Score& score, int layerId, float targetTime) const;
		float evaluateTimeSkipOffset(const Score& score, int layerId, float targetTime) const;
		float evaluateHiderAlpha(const Score& score, int layerId, float targetTime, bool isConnector) const;

	  public:
		ScorePreviewWindow() = default;
		void update(ScoreContext& context, ScoreEditorTimeline& timeline, std::unique_ptr<Renderer>& renderer);
	};
}
