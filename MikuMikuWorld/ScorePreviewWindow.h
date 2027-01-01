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
		bool isCanvasDragging{ false };
		bool wasPlayingBeforeCanvasDrag{ false };

		Camera previewCamera{};
		std::vector<std::unique_ptr<Framebuffer>> connectorFBOs;
		std::vector<std::unique_ptr<Framebuffer>> exportConnectorFBOs;

		// Overlay on the main window, for when the preview window itself can't be seen
		struct OverlayState
		{
			bool windowVisible{ true };
			bool dragging{ false };
			ImVec2 dragMouseStart{};
			ImVec2 dragPosStart{};
			float dragWidthStart{};
			std::unique_ptr<Framebuffer> fbo;
			std::vector<std::unique_ptr<Framebuffer>> connectorFBOs;
		} overlay;

		Texture previewBgTex{};
		std::string loadedBgPath{};
		float loadedBgBlur{ -1.0f };
		std::vector<uint8_t> rawBgPixels;
		int rawBgW{ 0 };
		int rawBgH{ 0 };
		bool hasLoadedBgTex{ false };

		// Video export state
		struct VideoExportState
		{
			bool openModal{ false };
			bool active{ false };
			bool finished{ false };
			bool succeeded{ false };
			std::string statusMessage;
			std::string outputPath;
			std::string tempAudioPath;
			std::string tempLogPath;
			int resolutionIndex{ 0 }; // 0 = 1280x720, 1 = 1920x1080
			int fpsIndex{ 1 };        // 0 = 30, 1 = 60, 2 = 120, 3 = Custom
			int customFps{ 60 };
			int codecIndex{ 0 };      // 0 = H.264 (libx264), 1 = H.265 / HEVC (libx265)
			bool useCustomRange{ false };
			bool applyCustomRangeToVideo{ true };
			float rangeStart{ 0.0f };
			float rangeEnd{ 10.0f };
			bool includeAudio{ true };
			bool includeSfx{ true };

			// Session-only YouTube-ready export options (intentionally not persisted to config)
			bool usePreStartDelay{ false };
			float preStartDelaySec{ 2.0f };
			bool useGlobalFadeOut{ false };
			float globalFadeOutSec{ 2.0f };

			enum class IntroSlideType : int
			{
				Classic = 0,
				EnsembleStars = 1
			};

			enum class EnstarsDifficultyTier : int
			{
				None = 0,
				Easy = 1,
				Normal = 2,
				Hard = 3,
				Expert = 4,
				Special = 5
			};

			bool includeWaypointTitles{ false };
			bool includeIntroSlide{ false };
			IntroSlideType introSlideType{ IntroSlideType::Classic };
			EnstarsDifficultyTier introDifficultyTier{ EnstarsDifficultyTier::Expert };
			float introDurationSec{ 3.0f };
			std::string introCoverPath;
			std::string introTitle;
			std::string introLevel;
			bool introLevelPlus{ false };
			Color introAccentColor{ 0x26 / 255.f, 0x90 / 255.f, 0xFF / 255.f, 1.0f };
			std::string introExtraText;
			bool introTitleInitialized{ false };
			bool introLevelInitialized{ false };
			std::string introChartFilename;

			bool useCustomExportBg{ false };
			std::string customExportBgPath;
			float customExportBgBlur{ 0.20f };
			Color customExportBgMask{ 0.0f, 0.0f, 0.0f, 0x50 / 255.f };
			bool syncVideoWithMusicOffset{ true };
			float customExportBgVideoOffset{ 0.0f };
			float customExportBgFadeIn{ 0.0f };
			float customExportBgFadeOut{ 0.0f };
			bool customBgDefaultsSynced{ false };

			// Active export runtime state
			bool usingVideoBg{ false };
			float effectiveLeadInSec{ 0.0f };
			float activeIntroDurSec{ 0.0f };
			float suppressBeforeTime{ -1e9f };
			Texture exportBgTex{};
			bool hasExportBgTex{ false };
			Texture introCoverTex{};
			bool hasIntroCoverTex{ false };
			Texture introStampTextTex{};
			bool hasIntroStampTextTex{ false };
			Texture introTitleTex{};
			bool hasIntroTitleTex{ false };
			Texture introExtraTex{};
			bool hasIntroExtraTex{ false };
			Texture introSpotlightTex{};
			bool hasIntroSpotlightTex{ false };
			Texture introPillTex{};
			bool hasIntroPillTex{ false };

			int width{ 1280 };
			int height{ 720 };
			int fps{ 60 };
			int currentFrame{ 0 };
			int totalFrames{ 0 };
			double startWallTime{ 0.0 };

			std::unique_ptr<Framebuffer> exportFBO;
			std::vector<uint8_t> frameBuffer;
			std::unordered_map<uint64_t, GroupTimeline> groupCache;

			void* pipeWriteHandle{ nullptr };
			void* processHandle{ nullptr };
		} videoExport;

		struct ScreenshotExportState
		{
			bool openModal{ false };
			int resolutionIndex{ 1 }; // 0=1280x720, 1=1920x1080, 2=2560x1440, 3=3840x2160, 4=Custom
			int customWidth{ 1920 };
			int customHeight{ 1080 };
			bool includeWaypointTitles{ false };
			bool hasStatus{ false };
			bool succeeded{ false };
			std::string statusMessage;
		} screenshotExport;

		void updateBackgroundTexture();
		static uint64_t makeGroupKey(int layerId, int sublayerId);
		static CompiledHiderChannel compileHiderChannel(const Score& score, int layerId, int sublayerId, bool isConnector);
		GroupTimeline buildGroupTimeline(const Score& score, int layerId, int sublayerId) const;
		float getCurrentTime(const ScoreContext& context, const ScoreEditorTimeline& timeline) const;

		struct StageRenderOptions
		{
			bool transparentBg{ false };
			const Texture* overrideBgTex{ nullptr };
			bool useOverrideBg{ false };
			Color overrideMask{ 0.0f, 0.0f, 0.0f, 0.0f };
			float suppressNotesBeforeTime{ -1e9f };
			bool showWaypointTitles{ true };
		};

		void renderStage(
			ImDrawList* dl,
			const Score& score,
			float currentTime,
			const ImVec2& origin,
			const ImVec2& avail,
			std::unique_ptr<Renderer>& renderer,
			std::vector<std::unique_ptr<Framebuffer>>& fboPool,
			std::unordered_map<uint64_t, GroupTimeline>* externalGroupCache = nullptr,
			const StageRenderOptions* opts = nullptr);

		void renderIntroSlideGL(
			std::unique_ptr<Renderer>& renderer,
			float videoTime,
			float introDur,
			float width,
			float height);

		void renderOverlayTexture(const Score& score, float currentTime, int width, int height, std::unique_ptr<Renderer>& renderer);

		bool startVideoExport(const ScoreContext& context, float totalDuration);
		void stepVideoExport(const Score& score, std::unique_ptr<Renderer>& renderer);
		void stopVideoExport(bool cancelled);
		void drawExportVideoModal(ScoreContext& context, float currentTime, float totalDuration);

		bool exportScreenshotPNG(const ScoreContext& context, float currentTime, std::unique_ptr<Renderer>& renderer);
		void drawScreenshotModal(ScoreContext& context, float currentTime, std::unique_ptr<Renderer>& renderer);

	  public:
		ScorePreviewWindow() = default;
		/// @brief Whether a video is being written, which goes through the chart bit by bit
		bool isExporting() const { return videoExport.active; }
		~ScorePreviewWindow();
		void resetIntroDefaults();
		void setIntroCoverPath(const std::string& path);
		void setIntroLevelOverride(const std::string& chartFilename, const std::string& levelStr);
		void resetCustomBgDefaultsSync();
		void update(ScoreContext& context, ScoreEditorTimeline& timeline, std::unique_ptr<Renderer>& renderer);
		/// Call outside of any window, after update() and setVisible()
		void updateOverlay(ScoreContext& context, ScoreEditorTimeline& timeline, std::unique_ptr<Renderer>& renderer);
		void setVisible(bool visible) { overlay.windowVisible = visible; }
	};
}
