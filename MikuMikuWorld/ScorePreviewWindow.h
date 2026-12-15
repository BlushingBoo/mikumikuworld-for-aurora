#pragma once

#include "Rendering/Camera.h"
#include "Rendering/Framebuffer.h"
#include "Rendering/Renderer.h"
#include "Rendering/Texture.h"
#include "ScoreContext.h"
#include "ScoreEditorTimeline.h"
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace MikuMikuWorld
{
	class ScorePreviewWindow
	{
	  private:
		struct SpeedSegment
		{
			float timeStart{};
			float timeEnd{};
			float speedStart{ 1.0f };
			float speedMid{ 1.0f };
			float speedEnd{ 1.0f };
			float cumScaledStart{};
		};

		struct CompiledTimeSkip
		{
			float time{};
			float skipSeconds{};
			bool late{ false };
		};

		struct OpacityKeyframe
		{
			float time{};
			float opacity{ 1.0f };
			bool interpolate{ false };
		};

		struct CompiledHiderChannel
		{
			std::vector<OpacityKeyframe> parent;
			std::vector<OpacityKeyframe> subMult;
			std::vector<OpacityKeyframe> subAdd;

			float evaluate(float t) const;
		};

		struct GroupTimeline
		{
			std::vector<SpeedSegment> speedSegments;
			float endTime{};
			float endCumScaled{};
			float endSpeed{ 1.0f };
			float startSpeed{ 1.0f };

			std::vector<CompiledTimeSkip> timeSkips;

			CompiledHiderChannel noteOpacity;
			CompiledHiderChannel connectorOpacity;

			float evaluateScaledTime(float t, bool isNoteQuery) const;
			float evaluateOpacity(float t, bool isConnector) const;
		};

		bool isScrubbing{ false };
		bool wasPlayingBeforeScrub{ false };

		Camera previewCamera{};
		std::vector<std::unique_ptr<Framebuffer>> connectorFBOs;
		Texture previewBgTex{};
		std::string loadedBgPath{};
		float loadedBgBlur{ -1.0f };
		std::vector<uint8_t> rawBgPixels;
		int rawBgW{ 0 };
		int rawBgH{ 0 };
		bool hasLoadedBgTex{ false };

		void updateBackgroundTexture();
		static uint64_t makeGroupKey(int layerId, int sublayerId);
		static CompiledHiderChannel compileHiderChannel(const Score& score, int layerId, int sublayerId, bool isConnector);
		GroupTimeline buildGroupTimeline(const Score& score, int layerId, int sublayerId) const;
		float getCurrentTime(const ScoreContext& context, const ScoreEditorTimeline& timeline) const;

	  public:
		ScorePreviewWindow() = default;
		void update(ScoreContext& context, ScoreEditorTimeline& timeline, std::unique_ptr<Renderer>& renderer);
	};
}
