#include "ScorePreviewWindow.h"
#include "Application.h"
#include "ApplicationConfiguration.h"
#include "File.h"
#include "IconsFontAwesome5.h"
#include "IO.h"
#include "Localization.h"
#include "ResourceManager.h"
#include "Tempo.h"
#include "UI.h"
#include "ImGui/imgui.h"
#include "ImGui/imgui_impl_opengl3.h"
#include "ImGui/imgui_stdlib.h"
#include <glad/glad.h>
#include <stb_image.h>
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <unordered_set>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#endif

namespace MikuMikuWorld
{
	namespace
	{
		constexpr float PI = 3.14159265358979323846f;
		constexpr float LANE_ANGLE_DEG = 15.40f; // 9 receptors: -4..+4 -> -61.6..+61.6 deg (calibrated to in-game bowl)
		constexpr float LANE_ANGLE_RAD = LANE_ANGLE_DEG * PI / 180.0f;
		constexpr float PORTAL_Y_RATIO = 0.098f;
		constexpr float ARC_RADIUS_RATIO = 0.822f;
		constexpr float PORTAL_RADIUS_RATIO = 0.068f;
		constexpr float RECEPTOR_RADIUS_RATIO = 0.051f; // 85% of previous 0.060f base receptor size (unaffected by Note Size)
		constexpr float DEFAULT_PARTICLE_UNIT_RATIO = 0.084f; // 140% of previous 0.060f base particle unit (independent of Lane Balls Size)
		constexpr float DEFAULT_NOTE_RADIUS_RATIO = 0.135f; // 150% of previous 0.090f base note size
		constexpr float HOLD_TICK_SIZE_FACTOR = 0.70f; // In-game hold mids & hold ends are ~70% of editor size
		constexpr float DEFAULT_CONNECTOR_WIDTH_RATIO = 0.42f; // 75% of previous width, tied directly to Note Size
		constexpr float EPS = 1e-5f;

		struct StageLayout
		{
			ImVec2 canvasMin;
			ImVec2 canvasMax;
			ImVec2 stageMin;
			float stageW;
			float stageH;
			ImVec2 portal;
			float arcRadius;
			float portalRadius;
			float receptorRadius;
			float particleBaseUnit;
			float baseNoteRadius;

			ImVec2 pointAt(float sonolusLane, float radiusFrac) const
			{
				float angle = sonolusLane * LANE_ANGLE_RAD;
				float r = arcRadius * radiusFrac;
				return ImVec2(
					portal.x + std::sin(angle) * r,
					portal.y + std::cos(angle) * r
				);
			}

			ImVec2 receptorPos(float sonolusLane) const
			{
				return pointAt(sonolusLane, 1.0f);
			}
		};

		StageLayout computeStageLayout(const ImVec2& origin, const ImVec2& avail)
		{
			StageLayout s{};
			s.canvasMin = origin;
			s.canvasMax = ImVec2(origin.x + avail.x, origin.y + avail.y);

			constexpr float TARGET_ASPECT = 16.0f / 9.0f;
			float availAspect = avail.x / std::max(1.0f, avail.y);
			if (availAspect > TARGET_ASPECT)
			{
				s.stageH = avail.y;
				s.stageW = s.stageH * TARGET_ASPECT;
			}
			else
			{
				s.stageW = avail.x;
				s.stageH = s.stageW / TARGET_ASPECT;
			}

			s.stageMin = ImVec2(
				origin.x + (avail.x - s.stageW) * 0.5f,
				origin.y + (avail.y - s.stageH) * 0.5f
			);
			s.portal = ImVec2(
				s.stageMin.x + s.stageW * 0.5f,
				s.stageMin.y + s.stageH * PORTAL_Y_RATIO
			);
			s.arcRadius = s.stageH * ARC_RADIUS_RATIO;
			s.portalRadius = s.stageH * PORTAL_RADIUS_RATIO;
			s.receptorRadius = s.stageH * RECEPTOR_RADIUS_RATIO;
			s.particleBaseUnit = s.stageH * DEFAULT_PARTICLE_UNIT_RATIO;
			s.baseNoteRadius = s.stageH * DEFAULT_NOTE_RADIUS_RATIO;
			return s;
		}

		float editorLaneToSonolusLane(float editorLane)
		{
			return (editorLane - static_cast<float>(NUM_LANES / 2)) * 0.5f;
		}

		float getEffectiveNoteLane(const Note& note, const Score& score)
		{
			if (note.getStepType() == HoldStepType::Skip && note.parentID != -1)
			{
				auto holdIt = score.holdNotes.find(note.parentID);
				if (holdIt != score.holdNotes.end())
				{
					const auto [below, above] = note.getNonSkippedHoldStepNeighbours(holdIt->second, score.notes);
					if (below.has_value() && above.has_value())
					{
						int tBelow = below.value().get().tick;
						int tAbove = above.value().get().tick;
						if (tAbove != tBelow)
						{
							float ratio = static_cast<float>(note.tick - tBelow) / static_cast<float>(tAbove - tBelow);
							return std::lerp(below.value().get().lane, above.value().get().lane, ratio);
						}
					}
				}
			}
			return note.lane;
		}

		// ESM engine approach position curve (x = progress - 1.0):
		// y = 0.6444*x^3 + 1.6294*x^2 + 1.8924*x + 1 (R^2 = 0.9999)
		// Supports progress > 1.0 (x > 0) for negative-speed / reverse notes flying in from behind the judgment arc!
		float approachDistanceFactor(float progress)
		{
			float p = std::clamp(progress, 0.0f, 1.85f);
			float x = p - 1.0f;
			float y = 0.6444f * x * x * x + 1.6294f * x * x + 1.8924f * x + 1.0f;
			return std::max(0.0f, y);
		}

		// ESM engine approach size curve (x = progress - 1.0):
		// size = exp(1.4125 * x) (R^2 = 0.9984)
		// Naturally grows larger (> 1.0) when coming from behind the judgment arc (x > 0) and shrinks down to 1.0 at hit!
		float approachNoteRadius(float progress, float baseNoteRadius, float noteSizeScale)
		{
			float p = std::clamp(progress, 0.0f, 1.85f);
			float x = p - 1.0f;
			float sizeScale = std::exp(1.4125f * x);
			return baseNoteRadius * sizeScale * noteSizeScale;
		}

		float easeOutCubic(float t) { float u = 1.0f - t; return 1.0f - u * u * u; }
		float easeInCubic(float t)  { return t * t * t; }
		float easeOutQuad(float t)  { float u = 1.0f - t; return 1.0f - u * u; }
		float easeInQuad(float t)   { return t * t; }
		float easeOutQuart(float t) { float u = 1.0f - t; return 1.0f - u * u * u * u; }
		float easeInQuart(float t)  { return t * t * t * t; }
		float easeOutExpo(float t)  { return (t >= 1.0f) ? 1.0f : (1.0f - std::pow(2.0f, -10.0f * t)); }
		float easeInOutSine(float t){ return -0.5f * (std::cos(PI * t) - 1.0f); }

		float getLayerApproachTime(const Score& score, int layerId, float globalNoteSpeed)
		{
			float spd = globalNoteSpeed;
			if (layerId >= 0 && layerId < static_cast<int>(score.layers.size()))
			{
				const std::string& ns = score.layers[layerId].note_speed;
				if (!ns.empty())
				{
					try
					{
						float parsed = std::stof(ns);
						if (std::isfinite(parsed) && parsed > 0.0f)
							spd = std::clamp(parsed, 1.0f, 20.0f);
					}
					catch (...) {}
				}
			}
			// Calibrated +45% faster than previous 7.5/spd so Speed 10 matches in-game Speed 10
			return std::max(0.10f, (7.5f / 1.45f) / std::max(0.5f, spd));
		}

		float hash01(uint32_t x)
		{
			x ^= x >> 16;
			x *= 0x7feb352du;
			x ^= x >> 15;
			x *= 0x846ca68bu;
			x ^= x >> 16;
			return static_cast<float>(x & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
		}

		ImU32 colorToImU32(const Color& c, float alpha)
		{
			int r = std::clamp(static_cast<int>(c.r * 255.0f), 0, 255);
			int g = std::clamp(static_cast<int>(c.g * 255.0f), 0, 255);
			int b = std::clamp(static_cast<int>(c.b * 255.0f), 0, 255);
			int a = std::clamp(static_cast<int>(alpha * 255.0f), 0, 255);
			return IM_COL32(r, g, b, a);
		}

		void drawRotatedImage(ImDrawList* dl, unsigned int texId, const ImVec2& center, float halfW, float halfH, float angleRad, ImU32 tint)
		{
			if (texId == 0)
				return;
			float c = std::cos(angleRad);
			float s = std::sin(angleRad);
			auto rot = [&](float lx, float ly) {
				return ImVec2(center.x + lx * c - ly * s, center.y + lx * s + ly * c);
			};
			ImVec2 p1 = rot(-halfW, -halfH);
			ImVec2 p2 = rot( halfW, -halfH);
			ImVec2 p3 = rot( halfW,  halfH);
			ImVec2 p4 = rot(-halfW,  halfH);
			dl->AddImageQuad(static_cast<ImTextureID>(texId), p1, p2, p3, p4,
			                 ImVec2(0, 0), ImVec2(1, 0), ImVec2(1, 1), ImVec2(0, 1), tint);
		}

		// Draws a 24-segment solid filled ball into the offscreen FBO using Renderer::drawQuad
		// Note: Renderer::drawQuad(BL, BR, TL, TR) emits cyclic perimeter (TR -> BR -> BL -> TL)
		void drawSolidCircleToFBO(Renderer& renderer, const Texture& whiteTex, const ImVec2& center, float radius)
		{
			if (radius < 0.5f)
				return;

			const Color solidWhite(1.0f, 1.0f, 1.0f, 1.0f);
			constexpr int NUM_QUADS = 12; // 24 outer vertices
			const float step = (2.0f * PI) / static_cast<float>(NUM_QUADS * 2);
			const Vector2 c(center.x, center.y);

			for (int i = 0; i < NUM_QUADS; ++i)
			{
				float a0 = static_cast<float>(i * 2) * step;
				float a1 = static_cast<float>(i * 2 + 1) * step;
				float a2 = static_cast<float>(i * 2 + 2) * step;

				Vector2 p0(center.x + std::cos(a0) * radius, center.y + std::sin(a0) * radius);
				Vector2 p1(center.x + std::cos(a1) * radius, center.y + std::sin(a1) * radius);
				Vector2 p2(center.x + std::cos(a2) * radius, center.y + std::sin(a2) * radius);
				// Cyclic perimeter: center -> p0 -> p1 -> p2  ==>  drawQuad(p1, p0, p2, center)
				renderer.drawQuad(p1, p0, p2, c, whiteTex, 0.0f, 1.0f, 0.0f, 1.0f, solidWhite, 0);
			}
		}

		// Draws a solid tapered capsule segment (quad + rounded balls) into the offscreen FBO
		void drawSolidSegmentToFBO(Renderer& renderer, const Texture& whiteTex, const ImVec2& a, float ra, const ImVec2& b, float rb)
		{
			const Color solidWhite(1.0f, 1.0f, 1.0f, 1.0f);
			float dx = b.x - a.x;
			float dy = b.y - a.y;
			float len = std::sqrt(dx * dx + dy * dy);
			if (len >= 0.25f)
			{
				float nx = -dy / len;
				float ny = dx / len;
				Vector2 aL(a.x + nx * ra, a.y + ny * ra);
				Vector2 bL(b.x + nx * rb, b.y + ny * rb);
				Vector2 bR(b.x - nx * rb, b.y - ny * rb);
				Vector2 aR(a.x - nx * ra, a.y - ny * ra);
				// Cyclic perimeter: aL -> bL -> bR -> aR  ==>  drawQuad(bR, bL, aR, aL)
				renderer.drawQuad(bR, bL, aR, aL, whiteTex, 0.0f, 1.0f, 0.0f, 1.0f, solidWhite, 0);
			}
			drawSolidCircleToFBO(renderer, whiteTex, a, ra);
			drawSolidCircleToFBO(renderer, whiteTex, b, rb);
		}

		float evalSpeedLimit(const std::vector<SpeedChange>& list, int tick, bool isLeft, float defaultVal)
		{
			if (list.empty())
				return defaultVal;

			if (isLeft)
			{
				auto it = std::lower_bound(list.begin(), list.end(), tick,
					[](const SpeedChange& sc, int t) { return sc.tick < t; });
				if (it == list.begin())
					return list.front().speed;

				auto prev = std::prev(it);
				if (prev->interpolation && it != list.end() && it->tick > prev->tick)
				{
					float ratio = static_cast<float>(tick - prev->tick) / static_cast<float>(it->tick - prev->tick);
					return std::lerp(prev->speed, it->speed, ratio);
				}
				return prev->speed;
			}
			else
			{
				auto it = std::upper_bound(list.begin(), list.end(), tick,
					[](int t, const SpeedChange& sc) { return t < sc.tick; });
				if (it == list.begin())
					return list.front().speed;

				auto prev = std::prev(it);
				if (prev->tick == tick)
					return prev->speed;
				if (prev->interpolation && it != list.end() && it->tick > prev->tick)
				{
					float ratio = static_cast<float>(tick - prev->tick) / static_cast<float>(it->tick - prev->tick);
					return std::lerp(prev->speed, it->speed, ratio);
				}
				return prev->speed;
			}
		}

		float evalSpeedAtContinuousTick(const std::vector<SpeedChange>& list, float tick, float defaultVal)
		{
			if (list.empty())
				return defaultVal;

			auto it = std::upper_bound(list.begin(), list.end(), tick,
				[](float t, const SpeedChange& sc) { return t < static_cast<float>(sc.tick); });
			if (it == list.begin())
				return list.front().speed;

			auto prev = std::prev(it);
			if (prev->interpolation && it != list.end() && it->tick > prev->tick)
			{
				float ratio = (tick - static_cast<float>(prev->tick)) / static_cast<float>(it->tick - prev->tick);
				return std::lerp(prev->speed, it->speed, std::clamp(ratio, 0.0f, 1.0f));
			}
			return prev->speed;
		}

		const Texture& resolvePreviewNoteTexture(const Note& note)
		{
			const Texture& timelineTex = note.getNoteTexture();
			int prevIdx = ResourceManager::getPreviewTexture(timelineTex.getName());
			if (prevIdx >= 0 && prevIdx < static_cast<int>(ResourceManager::preview_textures.size()))
			{
				return ResourceManager::preview_textures[prevIdx];
			}
			return timelineTex;
		}

		unsigned int getParticleTexID(const std::string& name)
		{
			int idx = ResourceManager::getTexture(name);
			if (idx >= 0 && idx < static_cast<int>(ResourceManager::app_textures.size()))
			{
				return ResourceManager::app_textures[idx].getID();
			}
			return 0;
		}

		void formatTimeMinSec(float sec, char* buf, size_t bufSize)
		{
			int mins = static_cast<int>(sec) / 60;
			float rem = sec - static_cast<float>(mins * 60);
			std::snprintf(buf, bufSize, "%d:%05.2f", mins, rem);
		}

		void applySeparableGaussianBlurRGBA(const std::vector<uint8_t>& src, std::vector<uint8_t>& dst, int w, int h, int radius)
		{
			const size_t totalBytes = static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
			dst = src;
			if (radius <= 0 || w <= 1 || h <= 1 || src.size() < totalBytes)
				return;

			std::vector<uint8_t> tmp(totalBytes);
			const int rx = std::min(radius, w - 1);
			const int ry = std::min(radius, h - 1);
			const int winX = rx * 2 + 1;
			const int winY = ry * 2 + 1;
			const int halfX = winX / 2;
			const int halfY = winY / 2;

			for (int pass = 0; pass < 3; ++pass)
			{
				// Horizontal pass: dst -> tmp
				for (int y = 0; y < h; ++y)
				{
					const size_t rowBase = static_cast<size_t>(y) * static_cast<size_t>(w) * 4;
					int sum[4] = { 0, 0, 0, 0 };
					for (int k = -rx; k <= rx; ++k)
					{
						int sx = std::clamp(k, 0, w - 1);
						const size_t idx = rowBase + static_cast<size_t>(sx) * 4;
						for (int c = 0; c < 4; ++c)
							sum[c] += dst[idx + c];
					}
					for (int x = 0; x < w; ++x)
					{
						const size_t outIdx = rowBase + static_cast<size_t>(x) * 4;
						for (int c = 0; c < 4; ++c)
							tmp[outIdx + c] = static_cast<uint8_t>((sum[c] + halfX) / winX);

						int addX = std::min(w - 1, x + rx + 1);
						int remX = std::max(0, x - rx);
						const size_t addIdx = rowBase + static_cast<size_t>(addX) * 4;
						const size_t remIdx = rowBase + static_cast<size_t>(remX) * 4;
						for (int c = 0; c < 4; ++c)
							sum[c] += static_cast<int>(dst[addIdx + c]) - static_cast<int>(dst[remIdx + c]);
					}
				}

				// Vertical pass: tmp -> dst
				const size_t stride = static_cast<size_t>(w) * 4;
				for (int x = 0; x < w; ++x)
				{
					const size_t colOff = static_cast<size_t>(x) * 4;
					int sum[4] = { 0, 0, 0, 0 };
					for (int k = -ry; k <= ry; ++k)
					{
						int sy = std::clamp(k, 0, h - 1);
						const size_t idx = static_cast<size_t>(sy) * stride + colOff;
						for (int c = 0; c < 4; ++c)
							sum[c] += tmp[idx + c];
					}
					for (int y = 0; y < h; ++y)
					{
						const size_t outIdx = static_cast<size_t>(y) * stride + colOff;
						for (int c = 0; c < 4; ++c)
							dst[outIdx + c] = static_cast<uint8_t>((sum[c] + halfY) / winY);

						int addY = std::min(h - 1, y + ry + 1);
						int remY = std::max(0, y - ry);
						const size_t addIdx = static_cast<size_t>(addY) * stride + colOff;
						const size_t remIdx = static_cast<size_t>(remY) * stride + colOff;
						for (int c = 0; c < 4; ++c)
							sum[c] += static_cast<int>(tmp[addIdx + c]) - static_cast<int>(tmp[remIdx + c]);
					}
				}
			}
		}
	}

	void ScorePreviewWindow::updateBackgroundTexture()
	{
		if (!config.previewDrawBackground)
			return;

		std::string targetPath = config.previewBackgroundImage;
		if (targetPath.empty() || !IO::File::exists(targetPath))
		{
			targetPath = Application::getAppDir() + "res\\textures\\preview\\default_bg.jpg";
		}

		float targetBlur = std::round(std::clamp(config.previewBackgroundBlur, 0.0f, 1.0f) * 100.0f) / 100.0f;
		bool pathChanged = (targetPath != loadedBgPath);
		bool blurChanged = (std::abs(targetBlur - loadedBgBlur) > 1e-4f);
		if (!pathChanged && !blurChanged)
			return;

		if (pathChanged)
		{
			loadedBgPath = targetPath;
			rawBgPixels.clear();
			rawBgW = 0;
			rawBgH = 0;
			loadedBgBlur = -1.0f;

			if (!loadedBgPath.empty() && IO::File::exists(loadedBgPath))
			{
				int w = 0, h = 0, ch = 0;
				stbi_set_flip_vertically_on_load(0);
				unsigned char* data = stbi_load(loadedBgPath.c_str(), &w, &h, &ch, 4);
				if (data && w > 0 && h > 0)
				{
					constexpr int MAX_BG_W = 1280;
					if (w > MAX_BG_W)
					{
						int dstW = MAX_BG_W;
						int dstH = std::max(1, static_cast<int>(std::round(static_cast<double>(h) * dstW / w)));
						rawBgW = dstW;
						rawBgH = dstH;
						rawBgPixels.resize(static_cast<size_t>(dstW) * static_cast<size_t>(dstH) * 4);
						for (int dy = 0; dy < dstH; ++dy)
						{
							float sy = (static_cast<float>(dy) + 0.5f) * static_cast<float>(h) / static_cast<float>(dstH) - 0.5f;
							int y0 = std::clamp(static_cast<int>(std::floor(sy)), 0, h - 1);
							int y1 = std::min(h - 1, y0 + 1);
							float fy = std::clamp(sy - static_cast<float>(y0), 0.0f, 1.0f);
							for (int dx = 0; dx < dstW; ++dx)
							{
								float sx = (static_cast<float>(dx) + 0.5f) * static_cast<float>(w) / static_cast<float>(dstW) - 0.5f;
								int x0 = std::clamp(static_cast<int>(std::floor(sx)), 0, w - 1);
								int x1 = std::min(w - 1, x0 + 1);
								float fx = std::clamp(sx - static_cast<float>(x0), 0.0f, 1.0f);

								const size_t i00 = (static_cast<size_t>(y0) * w + x0) * 4;
								const size_t i10 = (static_cast<size_t>(y0) * w + x1) * 4;
								const size_t i01 = (static_cast<size_t>(y1) * w + x0) * 4;
								const size_t i11 = (static_cast<size_t>(y1) * w + x1) * 4;
								const size_t oIdx = (static_cast<size_t>(dy) * dstW + dx) * 4;
								for (int c = 0; c < 4; ++c)
								{
									float top = std::lerp(static_cast<float>(data[i00 + c]), static_cast<float>(data[i10 + c]), fx);
									float bot = std::lerp(static_cast<float>(data[i01 + c]), static_cast<float>(data[i11 + c]), fx);
									rawBgPixels[oIdx + c] = static_cast<uint8_t>(std::clamp(std::round(std::lerp(top, bot, fy)), 0.0f, 255.0f));
								}
							}
						}
					}
					else
					{
						rawBgW = w;
						rawBgH = h;
						rawBgPixels.assign(data, data + static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
					}
					stbi_image_free(data);
				}
				else if (data)
				{
					stbi_image_free(data);
				}
			}
		}

		if (hasLoadedBgTex)
		{
			previewBgTex.dispose();
			hasLoadedBgTex = false;
		}
		loadedBgBlur = targetBlur;

		if (rawBgPixels.empty() || rawBgW <= 0 || rawBgH <= 0)
			return;

		if (targetBlur <= 0.001f)
		{
			previewBgTex = Texture("preview_bg", rawBgPixels.data(), rawBgW, rawBgH);
		}
		else
		{
			int radius = std::max(1, static_cast<int>(std::round(targetBlur * static_cast<float>(std::min(rawBgW, rawBgH)) * 0.10f)));
			std::vector<uint8_t> blurred;
			applySeparableGaussianBlurRGBA(rawBgPixels, blurred, rawBgW, rawBgH, radius);
			previewBgTex = Texture("preview_bg", blurred.data(), rawBgW, rawBgH);
		}
		hasLoadedBgTex = (previewBgTex.getID() != 0);
	}

	ScorePreviewWindow::CompiledHiderChannel ScorePreviewWindow::compileHiderChannel(
		const Score& score, int layerId, int sublayerId, bool isConnector)
	{
		std::vector<Hider> parentHiders;
		std::vector<Hider> subMultHiders;
		std::vector<Hider> subAddHiders;

		for (const auto& [_, h] : score.hiders)
		{
			if (h.isConnector != isConnector)
				continue;
			if (h.sublayer_id == 0)
			{
				if (h.layer_id == layerId)
					parentHiders.push_back(h);
			}
			else if (sublayerId > 0 && h.sublayer_id == sublayerId)
			{
				// Match Score.cpp:2426: sublayer hiders belong to sublayerId regardless of layer_id
				if (h.opacityMultiplication)
					subMultHiders.push_back(h);
				else
					subAddHiders.push_back(h);
			}
		}

		auto byTickLane = [](const Hider& a, const Hider& b) {
			if (a.tick != b.tick) return a.tick < b.tick;
			return a.lane < b.lane;
		};
		std::sort(parentHiders.begin(), parentHiders.end(), byTickLane);
		std::sort(subMultHiders.begin(), subMultHiders.end(), byTickLane);
		std::sort(subAddHiders.begin(), subAddHiders.end(), byTickLane);

		// Match Score.cpp:2374 & 2490-2539 tick-0 defaults
		if (parentHiders.empty())
		{
			Hider h0{};
			h0.tick = 0;
			h0.opacity = 100;
			h0.interpolation = false;
			parentHiders.push_back(h0);
		}
		else if (parentHiders.front().tick > 0)
		{
			Hider h0 = parentHiders.front();
			h0.tick = 0;
			h0.interpolation = false;
			parentHiders.insert(parentHiders.begin(), h0);
		}

		if (subMultHiders.empty() || subMultHiders.front().tick > 0)
		{
			Hider h0{};
			h0.tick = 0;
			h0.opacity = 100;
			h0.interpolation = false;
			h0.opacityMultiplication = true;
			subMultHiders.insert(subMultHiders.begin(), h0);
		}

		if (subAddHiders.empty() || subAddHiders.front().tick > 0)
		{
			Hider h0{};
			h0.tick = 0;
			h0.opacity = 0;
			h0.interpolation = false;
			h0.opacityMultiplication = false;
			subAddHiders.insert(subAddHiders.begin(), h0);
		}

		auto toKeyframes = [&](const std::vector<Hider>& list) {
			std::vector<OpacityKeyframe> out;
			out.reserve(list.size());
			for (const auto& h : list)
			{
				float tSec = accumulateDuration(h.tick, TICKS_PER_BEAT, score.tempoChanges);
				out.push_back({ tSec, static_cast<float>(h.opacity) / 100.0f, h.interpolation });
			}
			return out;
		};

		CompiledHiderChannel channel{};
		channel.parent = toKeyframes(parentHiders);
		channel.subMult = toKeyframes(subMultHiders);
		channel.subAdd = toKeyframes(subAddHiders);
		return channel;
	}

	float ScorePreviewWindow::CompiledHiderChannel::evaluate(float t) const
	{
		auto evalTrack = [&](const std::vector<OpacityKeyframe>& track, float defaultVal) -> float {
			if (track.empty())
				return defaultVal;
			if (t <= track.front().time)
				return track.front().opacity;

			size_t idx = 0;
			for (size_t i = 0; i < track.size(); ++i)
			{
				if (track[i].time <= t + EPS)
					idx = i;
				else
					break;
			}

			const auto& curr = track[idx];
			if (curr.interpolate && idx + 1 < track.size())
			{
				const auto& next = track[idx + 1];
				float dt = next.time - curr.time;
				if (dt > EPS)
				{
					float ratio = std::clamp((t - curr.time) / dt, 0.0f, 1.0f);
					return std::lerp(curr.opacity, next.opacity, ratio);
				}
			}
			return curr.opacity;
		};

		float p  = evalTrack(parent, 1.0f);
		float sm = evalTrack(subMult, 1.0f);
		float sa = evalTrack(subAdd, 0.0f);
		return std::clamp(p * sm + sa, 0.0f, 1.0f);
	}

	float ScorePreviewWindow::GroupTimeline::evaluateScaledTime(float t, bool isNoteQuery) const
	{
		float integral = 0.0f;
		if (speedSegments.empty())
		{
			integral = t * startSpeed;
		}
		else if (t <= speedSegments.front().timeStart)
		{
			integral = speedSegments.front().cumScaledStart + (t - speedSegments.front().timeStart) * startSpeed;
		}
		else if (t >= endTime)
		{
			integral = endCumScaled + (t - endTime) * endSpeed;
		}
		else
		{
			auto it = std::upper_bound(speedSegments.begin(), speedSegments.end(), t,
				[](float val, const SpeedSegment& seg) { return val < seg.timeEnd; });
			if (it == speedSegments.end())
				it = std::prev(speedSegments.end());

			const SpeedSegment& seg = *it;
			float dur = seg.timeEnd - seg.timeStart;
			if (dur <= EPS)
			{
				integral = seg.cumScaledStart;
			}
			else
			{
				float u = std::clamp((t - seg.timeStart) / dur, 0.0f, 1.0f);
				float v0 = seg.speedStart;
				float vm = seg.speedMid;
				float v1 = seg.speedEnd;
				float a = 2.0f * (v0 - 2.0f * vm + v1);
				float b = -3.0f * v0 + 4.0f * vm - v1;
				float c = v0;
				float area = (a / 3.0f * u * u * u + b / 2.0f * u * u + c * u) * dur;
				integral = seg.cumScaledStart + area;
			}
		}

		float skipSum = 0.0f;
		for (const auto& ts : timeSkips)
		{
			bool apply = ts.late ? (t > ts.time + EPS) : (t >= ts.time - EPS);
			if (apply)
			{
				skipSum += ts.skipSeconds;
			}
		}

		return integral + skipSum;
	}

	float ScorePreviewWindow::GroupTimeline::evaluateOpacity(float t, bool isConnector) const
	{
		return isConnector ? connectorOpacity.evaluate(t) : noteOpacity.evaluate(t);
	}

	uint64_t ScorePreviewWindow::makeGroupKey(int layerId, int sublayerId)
	{
		return (static_cast<uint64_t>(static_cast<uint32_t>(layerId)) << 32) |
		       static_cast<uint64_t>(static_cast<uint32_t>(sublayerId));
	}

	ScorePreviewWindow::GroupTimeline ScorePreviewWindow::buildGroupTimeline(const Score& score, int layerId, int sublayerId) const
	{
		GroupTimeline gt{};

		std::vector<SpeedChange> parentScs;
		std::vector<SpeedChange> subMultScs;
		std::vector<SpeedChange> subAddScs;

		for (const auto& [_, sc] : score.speedChanges)
		{
			if (sc.sublayer_id == 0)
			{
				if (sc.layer_id == layerId)
					parentScs.push_back(sc);
			}
			else if (sublayerId > 0 && sc.sublayer_id == sublayerId)
			{
				if (sc.speedAddition)
					subAddScs.push_back(sc);
				else
					subMultScs.push_back(sc);
			}
		}

		auto byTickLane = [](const SpeedChange& a, const SpeedChange& b) {
			if (a.tick != b.tick) return a.tick < b.tick;
			return a.lane < b.lane;
		};
		std::sort(parentScs.begin(), parentScs.end(), byTickLane);
		std::sort(subMultScs.begin(), subMultScs.end(), byTickLane);
		std::sort(subAddScs.begin(), subAddScs.end(), byTickLane);

		if (parentScs.empty())
		{
			SpeedChange sc0{};
			sc0.tick = 0;
			sc0.speed = 1.0f;
			sc0.interpolation = false;
			parentScs.push_back(sc0);
		}
		else if (parentScs.front().tick > 0)
		{
			SpeedChange sc0 = parentScs.front();
			sc0.tick = 0;
			sc0.interpolation = false;
			parentScs.insert(parentScs.begin(), sc0);
		}

		if (subMultScs.empty() || subMultScs.front().tick > 0)
		{
			SpeedChange sc0{};
			sc0.tick = 0;
			sc0.speed = 1.0f;
			sc0.interpolation = false;
			sc0.speedAddition = false;
			subMultScs.insert(subMultScs.begin(), sc0);
		}

		if (subAddScs.empty() || subAddScs.front().tick > 0)
		{
			SpeedChange sc0{};
			sc0.tick = 0;
			sc0.speed = 0.0f;
			sc0.interpolation = false;
			sc0.speedAddition = true;
			subAddScs.insert(subAddScs.begin(), sc0);
		}

		std::vector<int> breakpoints;
		for (const auto& sc : parentScs) breakpoints.push_back(sc.tick);
		for (const auto& sc : subMultScs) breakpoints.push_back(sc.tick);
		for (const auto& sc : subAddScs) breakpoints.push_back(sc.tick);
		for (const auto& tempo : score.tempoChanges) breakpoints.push_back(tempo.tick);
		std::sort(breakpoints.begin(), breakpoints.end());
		breakpoints.erase(std::unique(breakpoints.begin(), breakpoints.end()), breakpoints.end());

		auto combinedSpeedAtRight = [&](int tick) {
			return evalSpeedLimit(parentScs, tick, false, 1.0f) *
			       evalSpeedLimit(subMultScs, tick, false, 1.0f) +
			       evalSpeedLimit(subAddScs, tick, false, 0.0f);
		};
		auto combinedSpeedAtLeft = [&](int tick) {
			return evalSpeedLimit(parentScs, tick, true, 1.0f) *
			       evalSpeedLimit(subMultScs, tick, true, 1.0f) +
			       evalSpeedLimit(subAddScs, tick, true, 0.0f);
		};

		gt.startSpeed = combinedSpeedAtRight(breakpoints.front());
		float cumScaled = 0.0f;

		for (size_t i = 0; i + 1 < breakpoints.size(); ++i)
		{
			int tA = breakpoints[i];
			int tB = breakpoints[i + 1];
			float timeA = accumulateDuration(tA, TICKS_PER_BEAT, score.tempoChanges);
			float timeB = accumulateDuration(tB, TICKS_PER_BEAT, score.tempoChanges);
			float dur = timeB - timeA;
			if (dur <= EPS)
				continue;

			float vA = combinedSpeedAtRight(tA);
			float vB = combinedSpeedAtLeft(tB);
			float midTick = 0.5f * static_cast<float>(tA + tB);
			float vM = evalSpeedAtContinuousTick(parentScs, midTick, 1.0f) *
			           evalSpeedAtContinuousTick(subMultScs, midTick, 1.0f) +
			           evalSpeedAtContinuousTick(subAddScs, midTick, 0.0f);

			gt.speedSegments.push_back({ timeA, timeB, vA, vM, vB, cumScaled });
			cumScaled += ((vA + 4.0f * vM + vB) / 6.0f) * dur;
		}

		gt.endTime = accumulateDuration(breakpoints.back(), TICKS_PER_BEAT, score.tempoChanges);
		gt.endCumScaled = cumScaled;
		gt.endSpeed = combinedSpeedAtRight(breakpoints.back());

		for (const auto& [_, ts] : score.timeSkips)
		{
			if (ts.sublayer_id == 0)
			{
				if (ts.layer_id != layerId)
					continue;
			}
			else if (sublayerId == 0 || ts.sublayer_id != sublayerId)
			{
				continue;
			}

			float tsTime = accumulateDuration(ts.tick, TICKS_PER_BEAT, score.tempoChanges);
			float effectiveSkipBeats = ts.skip;
			if (ts.speedProduct)
			{
				float curSpeed = (ts.sublayer_id == 0)
					? evalSpeedLimit(parentScs, ts.tick, false, 1.0f)
					: combinedSpeedAtRight(ts.tick);
				effectiveSkipBeats = ts.skip * curSpeed;
			}

			float bpm = std::max(1.0f, getTempoAt(ts.tick, score.tempoChanges).bpm);
			float skipSec = effectiveSkipBeats * (60.0f / bpm);
			gt.timeSkips.push_back({ tsTime, skipSec, ts.late });
		}

		gt.noteOpacity = compileHiderChannel(score, layerId, sublayerId, false);
		gt.connectorOpacity = compileHiderChannel(score, layerId, sublayerId, true);

		return gt;
	}

	float ScorePreviewWindow::getCurrentTime(const ScoreContext& context, const ScoreEditorTimeline& timeline) const
	{
		if (timeline.isPlaying())
		{
			return timeline.getTime();
		}
		return accumulateDuration(context.cursorTick, TICKS_PER_BEAT, context.score.tempoChanges);
	}

	ScorePreviewWindow::~ScorePreviewWindow()
	{
		stopVideoExport(true);
	}

	namespace
	{
		std::string findFFmpegExecutable()
		{
			// 1. Check next to MikuMikuWorld.exe
			std::string localPath = Application::getAppDir() + "ffmpeg.exe";
			if (IO::File::exists(localPath))
				return localPath;

#ifdef _WIN32
			// 2. Check system PATH
			wchar_t foundPath[MAX_PATH * 4] = {};
			if (SearchPathW(nullptr, L"ffmpeg.exe", nullptr, static_cast<DWORD>(std::size(foundPath)), foundPath, nullptr) > 0)
			{
				return IO::wideStringToMb(foundPath);
			}

			// 3. Check common WinGet FFmpeg installation path
			wchar_t localAppData[MAX_PATH * 2] = {};
			if (GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, static_cast<DWORD>(std::size(localAppData))) > 0)
			{
				try
				{
					std::filesystem::path wingetPkgs = std::filesystem::path(localAppData) / L"Microsoft" / L"WinGet" / L"Packages";
					if (std::filesystem::exists(wingetPkgs))
					{
						for (const auto& entry : std::filesystem::directory_iterator(wingetPkgs))
						{
							if (!entry.is_directory())
								continue;
							std::wstring name = entry.path().filename().wstring();
							if (name.find(L"FFmpeg") != std::wstring::npos || name.find(L"ffmpeg") != std::wstring::npos)
							{
								for (const auto& sub : std::filesystem::recursive_directory_iterator(entry.path()))
								{
									if (sub.is_regular_file() && sub.path().filename() == L"ffmpeg.exe")
									{
										return IO::wideStringToMb(sub.path().wstring());
									}
								}
							}
						}
					}
				}
				catch (...) {}
			}
#else
			if (std::system("which ffmpeg > /dev/null 2>&1") == 0)
				return "ffmpeg";
#endif
			return "";
		}

		float getBaseSeVolume(const std::string& seName)
		{
			if (seName.rfind("tick", 0) == 0)
				return 0.90f;
			if (seName.rfind("connect", 0) == 0)
				return 0.70f;
			return 0.75f; // perfect*, flick*
		}

		bool isVideoFileExtension(const std::string& path)
		{
			if (path.empty())
				return false;
			std::string ext = IO::File::getFileExtension(path);
			std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return ext == ".mp4" || ext == ".mkv" || ext == ".webm" || ext == ".mov" ||
			       ext == ".avi" || ext == ".m4v" || ext == ".flv" || ext == ".ts";
		}

		bool loadImageFileToTexture(const std::string& path, const std::string& texName, float blurFrac, int maxWidth, Texture& outTex)
		{
			if (path.empty() || !IO::File::exists(path))
				return false;

			int w = 0, h = 0, ch = 0;
			stbi_set_flip_vertically_on_load(0);
			unsigned char* data = stbi_load(path.c_str(), &w, &h, &ch, 4);
			if (!data || w <= 0 || h <= 0)
			{
				if (data) stbi_image_free(data);
				return false;
			}

			std::vector<uint8_t> pixels;
			int dstW = w, dstH = h;
			if (w > maxWidth)
			{
				dstW = maxWidth;
				dstH = std::max(1, static_cast<int>(std::round(static_cast<double>(h) * dstW / w)));
				pixels.resize(static_cast<size_t>(dstW) * static_cast<size_t>(dstH) * 4);
				for (int dy = 0; dy < dstH; ++dy)
				{
					float sy = (static_cast<float>(dy) + 0.5f) * static_cast<float>(h) / static_cast<float>(dstH) - 0.5f;
					int y0 = std::clamp(static_cast<int>(std::floor(sy)), 0, h - 1);
					int y1 = std::min(h - 1, y0 + 1);
					float fy = std::clamp(sy - static_cast<float>(y0), 0.0f, 1.0f);
					for (int dx = 0; dx < dstW; ++dx)
					{
						float sx = (static_cast<float>(dx) + 0.5f) * static_cast<float>(w) / static_cast<float>(dstW) - 0.5f;
						int x0 = std::clamp(static_cast<int>(std::floor(sx)), 0, w - 1);
						int x1 = std::min(w - 1, x0 + 1);
						float fx = std::clamp(sx - static_cast<float>(x0), 0.0f, 1.0f);

						const size_t i00 = (static_cast<size_t>(y0) * w + x0) * 4;
						const size_t i10 = (static_cast<size_t>(y0) * w + x1) * 4;
						const size_t i01 = (static_cast<size_t>(y1) * w + x0) * 4;
						const size_t i11 = (static_cast<size_t>(y1) * w + x1) * 4;
						const size_t oIdx = (static_cast<size_t>(dy) * dstW + dx) * 4;
						for (int c = 0; c < 4; ++c)
						{
							float top = std::lerp(static_cast<float>(data[i00 + c]), static_cast<float>(data[i10 + c]), fx);
							float bot = std::lerp(static_cast<float>(data[i01 + c]), static_cast<float>(data[i11 + c]), fx);
							pixels[oIdx + c] = static_cast<uint8_t>(std::clamp(std::round(std::lerp(top, bot, fy)), 0.0f, 255.0f));
						}
					}
				}
			}
			else
			{
				pixels.assign(data, data + static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
			}
			stbi_image_free(data);

			float b = std::clamp(blurFrac, 0.0f, 1.0f);
			if (b > 0.001f)
			{
				int radius = std::max(1, static_cast<int>(std::round(b * static_cast<float>(std::min(dstW, dstH)) * 0.10f)));
				std::vector<uint8_t> blurred;
				applySeparableGaussianBlurRGBA(pixels, blurred, dstW, dstH, radius);
				outTex = Texture(texName, blurred.data(), dstW, dstH);
			}
			else
			{
				outTex = Texture(texName, pixels.data(), dstW, dstH);
			}
			return outTex.getID() != 0;
		}

#ifdef _WIN32
		// Renders antialiased white-on-transparent RGBA text into an OpenGL Texture via Win32 GDI.
		// Baked once before video export so the intro slide renders 100% in OpenGL with zero Dear ImGui font atlas allocations.
		bool bakeTextToTexture(
			const std::string& utf8Text,
			int fontPixelHeight,
			int fontWeight,
			int maxWidthPx,
			bool multiLine,
			bool centerAlign,
			const std::string& texName,
			Texture& outTex)
		{
			if (utf8Text.empty() || fontPixelHeight <= 0 || maxWidthPx <= 0)
				return false;

			std::wstring wText = IO::mbToWideStr(utf8Text);
			if (wText.empty())
				return false;

			HDC hdc = CreateCompatibleDC(nullptr);
			if (!hdc)
				return false;

			int curHeight = std::max(8, fontPixelHeight);
			auto createIntroFont = [&](int pxH) -> HFONT {
				return CreateFontW(
					-pxH, 0, 0, 0, fontWeight, FALSE, FALSE, FALSE,
					DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
					ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
			};

			HFONT hFont = createIntroFont(curHeight);
			if (!hFont)
			{
				DeleteDC(hdc);
				return false;
			}
			HGDIOBJ oldFont = SelectObject(hdc, hFont);

			UINT fmtFlags = DT_NOPREFIX | (centerAlign ? DT_CENTER : DT_LEFT)
				| (multiLine ? DT_WORDBREAK : DT_SINGLELINE);

			RECT rc = { 0, 0, maxWidthPx, 0 };
			DrawTextW(hdc, wText.c_str(), static_cast<int>(wText.size()), &rc, fmtFlags | DT_CALCRECT);

			// Auto-shrink single-line text to fit inside maxWidthPx
			if (!multiLine && rc.right > maxWidthPx && rc.right > 0)
			{
				int shrunkH = std::max(12, static_cast<int>(std::floor(static_cast<double>(curHeight) * maxWidthPx / rc.right)));
				SelectObject(hdc, oldFont);
				DeleteObject(hFont);
				curHeight = shrunkH;
				hFont = createIntroFont(curHeight);
				oldFont = SelectObject(hdc, hFont);
				rc = { 0, 0, maxWidthPx, 0 };
				DrawTextW(hdc, wText.c_str(), static_cast<int>(wText.size()), &rc, fmtFlags | DT_CALCRECT);
			}

			const int pad = std::max(4, curHeight / 8);
			const int bmpW = std::clamp(static_cast<int>(rc.right - rc.left) + pad * 2, 4, std::max(4, maxWidthPx + pad * 2));
			const int bmpH = std::clamp(static_cast<int>(rc.bottom - rc.top) + pad * 2, 4, 2048);

			BITMAPINFO bmi{};
			bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
			bmi.bmiHeader.biWidth = bmpW;
			bmi.bmiHeader.biHeight = -bmpH; // Negative = top-down (matches Texture row 0 = top)
			bmi.bmiHeader.biPlanes = 1;
			bmi.bmiHeader.biBitCount = 32;
			bmi.bmiHeader.biCompression = BI_RGB;

			void* bits = nullptr;
			HBITMAP hBmp = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
			if (!hBmp || !bits)
			{
				SelectObject(hdc, oldFont);
				DeleteObject(hFont);
				DeleteDC(hdc);
				return false;
			}

			HGDIOBJ oldBmp = SelectObject(hdc, hBmp);
			std::memset(bits, 0, static_cast<size_t>(bmpW) * static_cast<size_t>(bmpH) * 4);
			SetBkMode(hdc, TRANSPARENT);
			SetTextColor(hdc, RGB(255, 255, 255));

			RECT drawRc = { pad, pad, bmpW - pad, bmpH - pad };
			DrawTextW(hdc, wText.c_str(), static_cast<int>(wText.size()), &drawRc, fmtFlags);
			GdiFlush();

			// Convert grayscale antialiased pixels on black into crisp white-with-alpha RGBA
			std::vector<uint8_t> rgba(static_cast<size_t>(bmpW) * static_cast<size_t>(bmpH) * 4);
			const uint8_t* src = static_cast<const uint8_t*>(bits);
			for (size_t i = 0; i < static_cast<size_t>(bmpW) * static_cast<size_t>(bmpH); ++i)
			{
				uint8_t lum = std::max({ src[i * 4 + 0], src[i * 4 + 1], src[i * 4 + 2] });
				rgba[i * 4 + 0] = 255;
				rgba[i * 4 + 1] = 255;
				rgba[i * 4 + 2] = 255;
				rgba[i * 4 + 3] = lum;
			}

			SelectObject(hdc, oldBmp);
			SelectObject(hdc, oldFont);
			DeleteObject(hBmp);
			DeleteObject(hFont);
			DeleteDC(hdc);

			outTex = Texture(texName, rgba.data(), bmpW, bmpH);
			return outTex.getID() != 0;
		}

		// Bakes the two-line Enstars-style "LEVEL" + "<levelText>" stamp text into a single centered RGBA texture
		bool bakeIntroStampTextTexture(
			const std::string& levelText,
			float pxScale,
			Texture& outTex)
		{
			std::wstring wVal = IO::mbToWideStr(levelText.empty() ? std::string("-") : levelText);
			std::wstring wLbl = L"LEVEL";

			HDC hdc = CreateCompatibleDC(nullptr);
			if (!hdc)
				return false;

			auto makeFont = [](int pxH, int weight) -> HFONT {
				return CreateFontW(
					-pxH, 0, 0, 0, weight, FALSE, FALSE, FALSE,
					DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
					ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
			};

			const int lblH = std::max(12, static_cast<int>(std::round(16.0f * pxScale)));
			int valH = std::max(24, static_cast<int>(std::round(44.0f * pxScale)));
			const int maxInnerW = std::max(80, static_cast<int>(std::round(156.0f * pxScale)));

			HFONT fLbl = makeFont(lblH, FW_BOLD);
			HFONT fVal = makeFont(valH, FW_EXTRABOLD);
			if (!fLbl || !fVal)
			{
				if (fLbl) DeleteObject(fLbl);
				if (fVal) DeleteObject(fVal);
				DeleteDC(hdc);
				return false;
			}

			HGDIOBJ oldFont = SelectObject(hdc, fLbl);
			RECT rcLbl = { 0, 0, maxInnerW, 0 };
			DrawTextW(hdc, wLbl.c_str(), static_cast<int>(wLbl.size()), &rcLbl, DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);

			SelectObject(hdc, fVal);
			RECT rcVal = { 0, 0, maxInnerW, 0 };
			DrawTextW(hdc, wVal.c_str(), static_cast<int>(wVal.size()), &rcVal, DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);
			if (rcVal.right > maxInnerW && rcVal.right > 0)
			{
				valH = std::max(16, static_cast<int>(std::floor(static_cast<double>(valH) * maxInnerW / rcVal.right)));
				SelectObject(hdc, oldFont);
				DeleteObject(fVal);
				fVal = makeFont(valH, FW_EXTRABOLD);
				SelectObject(hdc, fVal);
				rcVal = { 0, 0, maxInnerW, 0 };
				DrawTextW(hdc, wVal.c_str(), static_cast<int>(wVal.size()), &rcVal, DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);
			}

			const int padX = std::max(8, static_cast<int>(std::round(10.0f * pxScale)));
			const int padY = std::max(6, static_cast<int>(std::round(6.0f * pxScale)));
			const int gapY = -std::max(1, static_cast<int>(std::round(2.0f * pxScale)));
			const int lblDrawH = static_cast<int>(rcLbl.bottom - rcLbl.top);
			const int valDrawH = static_cast<int>(rcVal.bottom - rcVal.top);
			const int bmpW = std::max(static_cast<int>(rcLbl.right), static_cast<int>(rcVal.right)) + padX * 2;
			const int bmpH = lblDrawH + gapY + valDrawH + padY * 2;

			BITMAPINFO bmi{};
			bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
			bmi.bmiHeader.biWidth = bmpW;
			bmi.bmiHeader.biHeight = -bmpH;
			bmi.bmiHeader.biPlanes = 1;
			bmi.bmiHeader.biBitCount = 32;
			bmi.bmiHeader.biCompression = BI_RGB;

			void* bits = nullptr;
			HBITMAP hBmp = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
			if (!hBmp || !bits)
			{
				SelectObject(hdc, oldFont);
				DeleteObject(fLbl);
				DeleteObject(fVal);
				DeleteDC(hdc);
				return false;
			}

			HGDIOBJ oldBmp = SelectObject(hdc, hBmp);
			std::memset(bits, 0, static_cast<size_t>(bmpW) * static_cast<size_t>(bmpH) * 4);
			SetBkMode(hdc, TRANSPARENT);
			SetTextColor(hdc, RGB(255, 255, 255));

			SelectObject(hdc, fLbl);
			RECT dLbl = { 0, padY, bmpW, padY + lblDrawH };
			DrawTextW(hdc, wLbl.c_str(), static_cast<int>(wLbl.size()), &dLbl, DT_SINGLELINE | DT_CENTER | DT_NOPREFIX);

			SelectObject(hdc, fVal);
			RECT dVal = { 0, padY + lblDrawH + gapY, bmpW, bmpH - padY };
			DrawTextW(hdc, wVal.c_str(), static_cast<int>(wVal.size()), &dVal, DT_SINGLELINE | DT_CENTER | DT_NOPREFIX);
			GdiFlush();

			std::vector<uint8_t> rgba(static_cast<size_t>(bmpW) * static_cast<size_t>(bmpH) * 4);
			const uint8_t* src = static_cast<const uint8_t*>(bits);
			for (size_t i = 0; i < static_cast<size_t>(bmpW) * static_cast<size_t>(bmpH); ++i)
			{
				uint8_t lum = std::max({ src[i * 4 + 0], src[i * 4 + 1], src[i * 4 + 2] });
				rgba[i * 4 + 0] = 255;
				rgba[i * 4 + 1] = 255;
				rgba[i * 4 + 2] = 255;
				rgba[i * 4 + 3] = lum;
			}

			SelectObject(hdc, oldBmp);
			SelectObject(hdc, oldFont);
			DeleteObject(hBmp);
			DeleteObject(fLbl);
			DeleteObject(fVal);
			DeleteDC(hdc);

			outTex = Texture("export_intro_stamp_text", rgba.data(), bmpW, bmpH);
			return outTex.getID() != 0;
		}

		struct EnstarsPillStop
		{
			float t;
			uint8_t r, g, b;
		};

		// Bakes the diffuse top-center Ensemble Stars stage spotlight into a smooth RGBA texture
		bool bakeEnstarsSpotlightTexture(int targetW, int targetH, Texture& outTex)
		{
			const int w = std::clamp(targetW / 2, 240, 480);
			const int h = std::max(120, static_cast<int>(std::round(static_cast<double>(w) * targetH / std::max(1, targetW))));
			std::vector<uint8_t> rgba(static_cast<size_t>(w) * static_cast<size_t>(h) * 4, 0);

			auto evalStops = [](float u, const std::pair<float, float>* stops, int count) -> float {
				if (u <= stops[0].first) return stops[0].second;
				if (u >= stops[count - 1].first) return stops[count - 1].second;
				for (int i = 0; i + 1 < count; ++i)
				{
					if (u >= stops[i].first && u <= stops[i + 1].first)
					{
						float f = (u - stops[i].first) / std::max(1e-6f, stops[i + 1].first - stops[i].first);
						return stops[i].second + (stops[i + 1].second - stops[i].second) * f;
					}
				}
				return 0.0f;
			};

			const std::pair<float, float> coneStops[] = { {0.0f, 0.42f}, {0.22f, 0.24f}, {0.50f, 0.10f}, {0.76f, 0.03f}, {1.0f, 0.0f} };
			const std::pair<float, float> midStops[]  = { {0.0f, 0.28f}, {0.35f, 0.12f}, {0.70f, 0.03f}, {1.0f, 0.0f} };
			const std::pair<float, float> coreStops[] = { {0.0f, 0.62f}, {0.35f, 0.22f}, {0.72f, 0.04f}, {1.0f, 0.0f} };

			const float fw = static_cast<float>(w);
			const float fh = static_cast<float>(h);
			const float cx = fw * 0.5f;

			for (int y = 0; y < h; ++y)
			{
				const float py = static_cast<float>(y) + 0.5f;
				for (int x = 0; x < w; ++x)
				{
					const float px = static_cast<float>(x) + 0.5f;

					// 1. Wide diffuse downward-fanning cone
					float c1x = px - cx;
					float c1y = (py - (-fh * 0.04f)) / 1.38f - fh * 0.14f;
					float u1 = std::sqrt(c1x * c1x + c1y * c1y) / std::max(1.0f, fw * 0.34f);
					float a1 = evalStops(u1, coneStops, 5);

					// 2. Soft mid-beam wash fanning outward around the cover
					float c2x = (px - cx) / 1.18f;
					float c2y = (py - fh * 0.04f) / 0.92f - fh * 0.12f;
					float u2 = std::sqrt(c2x * c2x + c2y * c2y) / std::max(1.0f, fh * 0.48f);
					float a2 = evalStops(u2, midStops, 4);

					// 3. Bright soft core bloom at top-center
					float c3x = px - cx;
					float c3y = py;
					float u3 = std::sqrt(c3x * c3x + c3y * c3y) / std::max(1.0f, fw * 0.17f);
					float a3 = evalStops(u3, coreStops, 4);

					// Porter-Duff source-over composite of 3 white/cool-white layers
					float outA = 0.0f;
					float outR = 0.0f, outG = 0.0f, outB = 0.0f;
					auto blendLayer = [&](float lr, float lg, float lb, float la) {
						if (la <= 0.0001f) return;
						float inv = 1.0f - la;
						outR = lr * la + outR * inv;
						outG = lg * la + outG * inv;
						outB = lb * la + outB * inv;
						outA = la + outA * inv;
					};
					blendLayer(0.92f, 0.94f, 0.97f, a1);
					blendLayer(0.95f, 0.96f, 0.99f, a2);
					blendLayer(1.00f, 1.00f, 1.00f, a3);

					size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4;
					if (outA > 0.0005f)
					{
						rgba[idx + 0] = static_cast<uint8_t>(std::clamp(outR / outA, 0.0f, 1.0f) * 255.0f);
						rgba[idx + 1] = static_cast<uint8_t>(std::clamp(outG / outA, 0.0f, 1.0f) * 255.0f);
						rgba[idx + 2] = static_cast<uint8_t>(std::clamp(outB / outA, 0.0f, 1.0f) * 255.0f);
						rgba[idx + 3] = static_cast<uint8_t>(std::clamp(outA, 0.0f, 1.0f) * 255.0f);
					}
				}
			}

			outTex = Texture("export_intro_enstars_spotlight", rgba.data(), w, h);
			return outTex.getID() != 0;
		}

		// Bakes the Ensemble Stars difficulty tier pill ("Level <N>" with optional superscript '+') into an RGBA texture
		bool bakeEnstarsLevelPillTexture(
			const std::string& levelText,
			bool hasPlus,
			int tierIndex,
			float pillHeightPx,
			Texture& outTex)
		{
			const float pillH = std::max(20.0f, pillHeightPx);
			const int mainFontPx = std::max(12, static_cast<int>(std::round(pillH * 0.56f)));
			const std::string mainStr = std::string("Level ") + (levelText.empty() ? std::string("-") : levelText);
			std::wstring wMain = IO::mbToWideStr(mainStr);
			if (wMain.empty())
				return false;

			HDC hdc = CreateCompatibleDC(nullptr);
			if (!hdc)
				return false;

			HFONT hFont = CreateFontW(
				-mainFontPx, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
				DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
				ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
			if (!hFont)
			{
				DeleteDC(hdc);
				return false;
			}
			HGDIOBJ oldFont = SelectObject(hdc, hFont);

			RECT rcText = { 0, 0, 0, 0 };
			DrawTextW(hdc, wMain.c_str(), static_cast<int>(wMain.size()), &rcText, DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);
			const float mainW = static_cast<float>(rcText.right - rcText.left);
			const float mainH = static_cast<float>(rcText.bottom - rcText.top);

			const bool drawPill = (tierIndex != 0);
			// Pill width is based strictly on base text (never widened just for the '+')
			const float pillW = std::max(pillH * 3.35f, mainW + pillH * 1.42f);
			const int pad = std::max(4, static_cast<int>(std::ceil(pillH * 0.12f)));
			const int bmpW = static_cast<int>(std::ceil(pillW)) + pad * 2;
			const int bmpH = static_cast<int>(std::ceil(pillH)) + pad * 2;

			// Rasterize white text onto black DIB for glyph alpha mask
			BITMAPINFO bmi{};
			bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
			bmi.bmiHeader.biWidth = bmpW;
			bmi.bmiHeader.biHeight = -bmpH;
			bmi.bmiHeader.biPlanes = 1;
			bmi.bmiHeader.biBitCount = 32;
			bmi.bmiHeader.biCompression = BI_RGB;

			void* bits = nullptr;
			HBITMAP hBmp = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
			if (!hBmp || !bits)
			{
				SelectObject(hdc, oldFont);
				DeleteObject(hFont);
				DeleteDC(hdc);
				return false;
			}

			HGDIOBJ oldBmp = SelectObject(hdc, hBmp);
			std::memset(bits, 0, static_cast<size_t>(bmpW) * static_cast<size_t>(bmpH) * 4);
			SetBkMode(hdc, TRANSPARENT);
			SetTextColor(hdc, RGB(255, 255, 255));

			const float cx = static_cast<float>(bmpW) * 0.5f;
			const float cy = static_cast<float>(bmpH) * 0.5f;
			const float startX = cx - mainW * 0.5f + pillH * 0.04f;
			const float textCenterY = cy;
			const int drawLeft = static_cast<int>(std::round(startX));
			const int drawTop = static_cast<int>(std::round(textCenterY - mainH * 0.5f));
			RECT drawRc = { drawLeft, drawTop, bmpW, bmpH };
			DrawTextW(hdc, wMain.c_str(), static_cast<int>(wMain.size()), &drawRc, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);
			GdiFlush();

			std::vector<float> textMask(static_cast<size_t>(bmpW) * static_cast<size_t>(bmpH), 0.0f);
			const uint8_t* src = static_cast<const uint8_t*>(bits);
			for (size_t i = 0; i < textMask.size(); ++i)
			{
				uint8_t lum = std::max({ src[i * 4 + 0], src[i * 4 + 1], src[i * 4 + 2] });
				textMask[i] = static_cast<float>(lum) / 255.0f;
			}

			SelectObject(hdc, oldBmp);
			SelectObject(hdc, oldFont);
			DeleteObject(hBmp);
			DeleteObject(hFont);
			DeleteDC(hdc);

			// Build dilated outline mask for crisp tier-colored stroke around text
			const float outlineR = std::max(1.5f, static_cast<float>(mainFontPx) * 0.095f);
			const int radI = static_cast<int>(std::ceil(outlineR));
			std::vector<float> outlineMask(textMask.size(), 0.0f);
			for (int y = 0; y < bmpH; ++y)
			{
				for (int x = 0; x < bmpW; ++x)
				{
					float m = 0.0f;
					for (int dy = -radI; dy <= radI; ++dy)
					{
						int sy = y + dy;
						if (sy < 0 || sy >= bmpH) continue;
						for (int dx = -radI; dx <= radI; ++dx)
						{
							int sx = x + dx;
							if (sx < 0 || sx >= bmpW) continue;
							float d = std::sqrt(static_cast<float>(dx * dx + dy * dy));
							if (d <= outlineR + 0.75f)
							{
								float falloff = std::clamp(outlineR + 0.75f - d, 0.0f, 1.0f);
								m = std::max(m, textMask[static_cast<size_t>(sy) * bmpW + sx] * falloff);
							}
						}
					}
					outlineMask[static_cast<size_t>(y) * bmpW + x] = m;
				}
			}

			// Tier color definitions (1=Easy, 2=Normal, 3=Hard, 4=Expert, 5=Special)
			std::vector<EnstarsPillStop> stops;
			bool verticalGrad = true;
			float borderR, borderG, borderB, borderA;
			float strokeR, strokeG, strokeB, strokeA;
			float sparkR, sparkG, sparkB, sparkA;

			switch (tierIndex)
			{
			case 1: // Easy
				stops = { {0.0f, 106, 216, 255}, {0.5f, 71, 194, 248}, {1.0f, 43, 168, 232} };
				verticalGrad = true;
				borderR = 135 / 255.f; borderG = 195 / 255.f; borderB = 225 / 255.f; borderA = 0.90f;
				strokeR =  26 / 255.f; strokeG = 110 / 255.f; strokeB = 168 / 255.f; strokeA = 0.92f;
				sparkR  = 1.0f; sparkG = 1.0f; sparkB = 1.0f; sparkA = 0.85f;
				break;
			case 2: // Normal
				stops = { {0.0f, 255, 212, 82}, {0.5f, 255, 179, 28}, {1.0f, 240, 144, 14} };
				verticalGrad = true;
				borderR = 218 / 255.f; borderG = 178 / 255.f; borderB = 108 / 255.f; borderA = 0.90f;
				strokeR = 168 / 255.f; strokeG =  92 / 255.f; strokeB =   0 / 255.f; strokeA = 0.92f;
				sparkR  = 1.0f; sparkG = 252 / 255.f; sparkB = 230 / 255.f; sparkA = 0.88f;
				break;
			case 3: // Hard
				stops = { {0.0f, 255, 82, 116}, {0.5f, 242, 39, 82}, {1.0f, 217, 18, 62} };
				verticalGrad = true;
				borderR = 210 / 255.f; borderG = 128 / 255.f; borderB = 148 / 255.f; borderA = 0.90f;
				strokeR = 142 / 255.f; strokeG =  11 / 255.f; strokeB =  44 / 255.f; strokeA = 0.92f;
				sparkR  = 1.0f; sparkG = 238 / 255.f; sparkB = 242 / 255.f; sparkA = 0.85f;
				break;
			case 5: // Special
				stops = { {0.0f, 255, 196, 120}, {0.28f, 255, 150, 174}, {0.55f, 255, 237, 241}, {0.80f, 255, 163, 196}, {1.0f, 255, 138, 168} };
				verticalGrad = false;
				borderR = 212 / 255.f; borderG = 138 / 255.f; borderB = 154 / 255.f; borderA = 0.90f;
				strokeR = 184 / 255.f; strokeG =  56 / 255.f; strokeB =  88 / 255.f; strokeA = 0.92f;
				sparkR  = 1.0f; sparkG = 248 / 255.f; sparkB = 225 / 255.f; sparkA = 0.92f;
				break;
			case 4: // Expert (default)
			default:
				stops = { {0.0f, 255, 244, 184}, {0.28f, 216, 250, 242}, {0.56f, 244, 241, 255}, {0.82f, 245, 204, 240}, {1.0f, 255, 189, 216} };
				verticalGrad = false;
				borderR = 145 / 255.f; borderG = 152 / 255.f; borderB = 178 / 255.f; borderA = 0.88f;
				strokeR =  72 / 255.f; strokeG = 102 / 255.f; strokeB = 148 / 255.f; strokeA = 0.92f;
				sparkR  = 1.0f; sparkG = 1.0f; sparkB = 1.0f; sparkA = 0.88f;
				break;
			}

			auto sampleGrad = [&](float u, float& r, float& g, float& b) {
				u = std::clamp(u, 0.0f, 1.0f);
				for (size_t i = 0; i + 1 < stops.size(); ++i)
				{
					if (u >= stops[i].t && u <= stops[i + 1].t)
					{
						float f = (u - stops[i].t) / std::max(1e-5f, stops[i + 1].t - stops[i].t);
						r = (stops[i].r + (stops[i + 1].r - stops[i].r) * f) / 255.0f;
						g = (stops[i].g + (stops[i + 1].g - stops[i].g) * f) / 255.0f;
						b = (stops[i].b + (stops[i + 1].b - stops[i].b) * f) / 255.0f;
						return;
					}
				}
				r = stops.back().r / 255.0f;
				g = stops.back().g / 255.0f;
				b = stops.back().b / 255.0f;
			};

			auto sdSegment = [](float px, float py, float ax, float ay, float bx, float by) -> float {
				float pax = px - ax, pay = py - ay;
				float bax = bx - ax, bay = by - ay;
				float denom = std::max(1e-6f, bax * bax + bay * bay);
				float h = std::clamp((pax * bax + pay * bay) / denom, 0.0f, 1.0f);
				float dx = pax - bax * h;
				float dy = pay - bay * h;
				return std::sqrt(dx * dx + dy * dy);
			};

			// 4-point sparkle coverage
			auto sparkleAlpha = [](float px, float py, float sx, float sy, float r) -> float {
				float dx = std::abs(px - sx);
				float dy = std::abs(py - sy);
				if (dx > r + 1.5f || dy > r + 1.5f) return 0.0f;
				// Concave 4-point star metric: (dx/r)^0.6 + (dy/r)^0.6 <= 1
				float v = std::pow(dx / std::max(0.5f, r), 0.62f) + std::pow(dy / std::max(0.5f, r), 0.62f);
				return std::clamp((1.0f - v) * (r * 0.45f) + 0.5f, 0.0f, 1.0f);
			};

			const float rx = cx - pillW * 0.5f;
			const float ry = cy - pillH * 0.5f;
			const float pillRadius = pillH * 0.5f;
			const float halfSegX = std::max(0.0f, pillW * 0.5f - pillRadius);
			const float borderW = std::max(1.6f, pillH * 0.062f);

			// Superscript '+' geometry (matching approved preview)
			const float plusSize = static_cast<float>(mainFontPx) * 0.52f;
			const float plusGap = static_cast<float>(mainFontPx) * 0.08f;
			const float pCx = startX + mainW + plusGap + plusSize * 0.36f;
			const float pCy = textCenterY - static_cast<float>(mainFontPx) * 0.42f;
			const float plusArm = plusSize * 0.5f;
			const float plusHalfStroke = std::max(1.0f, static_cast<float>(mainFontPx) * 0.0625f);
			const float plusHalfOutline = plusHalfStroke + std::max(1.3f, static_cast<float>(mainFontPx) * 0.082f);

			const float sp1X = rx + pillH * 0.42f, sp1Y = cy - pillH * 0.04f, sp1R = pillH * 0.22f;
			const float sp2X = rx + pillH * 0.62f, sp2Y = cy + pillH * 0.16f, sp2R = pillH * 0.11f;

			std::vector<uint8_t> rgba(static_cast<size_t>(bmpW) * static_cast<size_t>(bmpH) * 4, 0);

			for (int y = 0; y < bmpH; ++y)
			{
				const float py = static_cast<float>(y) + 0.5f;
				for (int x = 0; x < bmpW; ++x)
				{
					const float px = static_cast<float>(x) + 0.5f;

					// Signed distance to pill capsule (< 0 inside)
					float dCap = sdSegment(px, py, cx - halfSegX, cy, cx + halfSegX, cy) - pillRadius;
					float fillCov = std::clamp(0.5f - dCap, 0.0f, 1.0f);

					float outR = 0.0f, outG = 0.0f, outB = 0.0f, outA = 0.0f;
					auto blendOver = [&](float sr, float sg, float sb, float sa) {
						if (sa <= 0.0005f) return;
						float inv = 1.0f - sa;
						outR = sr * sa + outR * inv;
						outG = sg * sa + outG * inv;
						outB = sb * sa + outB * inv;
						outA = sa + outA * inv;
					};

					if (drawPill)
					{
						if (fillCov > 0.001f)
						{
							float gu = verticalGrad
								? (py - ry) / std::max(1.0f, pillH)
								: ((px - rx) / std::max(1.0f, pillW) * 0.85f + (py - ry) / std::max(1.0f, pillH) * 0.15f);
							float gr, gg, gb;
							sampleGrad(gu, gr, gg, gb);
							blendOver(gr, gg, gb, fillCov);

							// Glossy top highlight inside pill
							if (py < ry + pillH * 0.44f)
								blendOver(1.0f, 1.0f, 1.0f, 0.22f * fillCov);

							// Left sparkle cluster clipped inside pill
							float sp = std::max(sparkleAlpha(px, py, sp1X, sp1Y, sp1R), sparkleAlpha(px, py, sp2X, sp2Y, sp2R));
							if (sp > 0.001f)
								blendOver(sparkR, sparkG, sparkB, sp * sparkA * fillCov);
						}

						// Outer border centered on pill edge
						float dBorder = std::abs(dCap) - borderW * 0.5f;
						float borderCov = std::clamp(0.5f - dBorder, 0.0f, 1.0f);
						if (borderCov > 0.001f)
							blendOver(borderR, borderG, borderB, borderA * borderCov);
					}

					// Text outline (only when pill is drawn) + white text fill
					size_t maskIdx = static_cast<size_t>(y) * static_cast<size_t>(bmpW) + static_cast<size_t>(x);
					if (drawPill)
					{
						float oCov = outlineMask[maskIdx];
						if (oCov > 0.001f)
							blendOver(strokeR, strokeG, strokeB, strokeA * oCov);
					}

					float tCov = textMask[maskIdx];
					if (tCov > 0.001f)
						blendOver(1.0f, 1.0f, 1.0f, tCov);

					// Superscript '+' cross
					if (hasPlus)
					{
						float dH = sdSegment(px, py, pCx - plusArm, pCy, pCx + plusArm, pCy);
						float dV = sdSegment(px, py, pCx, pCy - plusArm, pCx, pCy + plusArm);
						float dPlus = std::min(dH, dV);
						if (drawPill)
						{
							float pOutCov = std::clamp(0.5f - (dPlus - plusHalfOutline), 0.0f, 1.0f);
							if (pOutCov > 0.001f)
								blendOver(strokeR, strokeG, strokeB, strokeA * pOutCov);
						}
						float pFillCov = std::clamp(0.5f - (dPlus - plusHalfStroke), 0.0f, 1.0f);
						if (pFillCov > 0.001f)
							blendOver(1.0f, 1.0f, 1.0f, pFillCov);
					}

					size_t idx = maskIdx * 4;
					if (outA > 0.0005f)
					{
						rgba[idx + 0] = static_cast<uint8_t>(std::clamp(outR / outA, 0.0f, 1.0f) * 255.0f);
						rgba[idx + 1] = static_cast<uint8_t>(std::clamp(outG / outA, 0.0f, 1.0f) * 255.0f);
						rgba[idx + 2] = static_cast<uint8_t>(std::clamp(outB / outA, 0.0f, 1.0f) * 255.0f);
						rgba[idx + 3] = static_cast<uint8_t>(std::clamp(outA, 0.0f, 1.0f) * 255.0f);
					}
				}
			}

			outTex = Texture("export_intro_enstars_pill", rgba.data(), bmpW, bmpH);
			return outTex.getID() != 0;
		}
#else
		bool bakeTextToTexture(const std::string&, int, int, int, bool, bool, const std::string&, Texture&) { return false; }
		bool bakeIntroStampTextTexture(const std::string&, float, Texture&) { return false; }
		bool bakeEnstarsSpotlightTexture(int, int, Texture&) { return false; }
		bool bakeEnstarsLevelPillTexture(const std::string&, bool, int, float, Texture&) { return false; }
#endif

		void drawGLTriangle(Renderer& r, const Texture& whiteTex, const Vector2& a, const Vector2& b, const Vector2& c, const Color& col, int z)
		{
			r.drawQuad(a, b, c, c, whiteTex, 0.0f, 1.0f, 0.0f, 1.0f, col, z);
		}

		void drawGLLine(Renderer& r, const Texture& whiteTex, const Vector2& a, const Vector2& b, float thickness, const Color& col, int z)
		{
			float dx = b.x - a.x;
			float dy = b.y - a.y;
			float len = std::sqrt(dx * dx + dy * dy);
			if (len <= 1e-4f || thickness <= 0.0f)
				return;
			float nx = (-dy / len) * (thickness * 0.5f);
			float ny = ( dx / len) * (thickness * 0.5f);
			Vector2 bl{ a.x + nx, a.y + ny };
			Vector2 br{ b.x + nx, b.y + ny };
			Vector2 tl{ a.x - nx, a.y - ny };
			Vector2 tr{ b.x - nx, b.y - ny };
			r.drawQuad(bl, br, tl, tr, whiteTex, 0.0f, 1.0f, 0.0f, 1.0f, col, z);
		}

		// Mixes music (aligned with musicOffset, with optional pre-start fade-in) + all chart note hit SFX & hold connector SFX
		// into a 48kHz stereo 16-bit PCM WAV covering chart time [chartStartT, chartEndT].
		// Notes/SFX with time < suppressBeforeTime are omitted (for pre-start delay / intro slide).
		bool buildMixedExportAudioWav(
			const ScoreContext& context,
			float chartStartT,
			float chartEndT,
			float suppressBeforeTime,
			float musicFadeStartChartT,
			float musicFadeEndChartT,
			bool includeMusic,
			bool includeSfx,
			const std::string& outWavPath,
			float globalFadeOutSec = 0.0f)
		{
			constexpr uint32_t OUT_RATE = 48000;
			constexpr uint16_t OUT_CH = 2;
			const double dur = std::max(0.1, static_cast<double>(chartEndT) - static_cast<double>(chartStartT));
			const size_t totalFrames = static_cast<size_t>(std::ceil(dur * static_cast<double>(OUT_RATE)));
			if (totalFrames == 0)
				return false;

			std::vector<float> mix(totalFrames * OUT_CH, 0.0f);

			auto sampleBufferStereo = [](const Audio::SoundBuffer& sb, double srcFrame, float& outL, float& outR) {
				if (srcFrame < 0.0 || sb.frameCount == 0 || !sb.samples)
				{
					outL = outR = 0.0f;
					return;
				}
				const size_t i0 = static_cast<size_t>(srcFrame);
				if (i0 >= static_cast<size_t>(sb.frameCount))
				{
					outL = outR = 0.0f;
					return;
				}
				const size_t i1 = std::min(i0 + 1, static_cast<size_t>(sb.frameCount - 1));
				const float frac = static_cast<float>(srcFrame - static_cast<double>(i0));
				constexpr float INV_S16 = 1.0f / 32768.0f;
				const uint32_t ch = sb.channelCount;
				if (ch == 1)
				{
					float v = std::lerp(static_cast<float>(sb.samples[i0]), static_cast<float>(sb.samples[i1]), frac) * INV_S16;
					outL = outR = v;
				}
				else
				{
					outL = std::lerp(static_cast<float>(sb.samples[i0 * ch]),     static_cast<float>(sb.samples[i1 * ch]),     frac) * INV_S16;
					outR = std::lerp(static_cast<float>(sb.samples[i0 * ch + 1]), static_cast<float>(sb.samples[i1 * ch + 1]), frac) * INV_S16;
				}
			};

			const float masterVol = std::clamp(config.masterVolume, 0.0f, 1.0f);

			// 1. Mix background music (already decoded in context.audio.musicBuffer)
			if (includeMusic && context.audio.musicBuffer.isValid())
			{
				const Audio::SoundBuffer& mb = context.audio.musicBuffer;
				const float bgmGain = std::clamp(config.bgmVolume, 0.0f, 1.0f) * masterVol;
				if (bgmGain > 1e-4f)
				{
					const double musicOffsetSec = static_cast<double>(context.workingData.musicOffset) / 1000.0;
					const bool hasFadeWindow = (musicFadeEndChartT > musicFadeStartChartT + 1e-4f);
					for (size_t f = 0; f < totalFrames; ++f)
					{
						double chartT = static_cast<double>(chartStartT) + static_cast<double>(f) / static_cast<double>(OUT_RATE);
						float fadeMul = 1.0f;
						if (chartT < static_cast<double>(musicFadeStartChartT))
						{
							continue; // Silent before fade window (e.g. during intro slide before delay)
						}
						if (hasFadeWindow && chartT < static_cast<double>(musicFadeEndChartT))
						{
							fadeMul = static_cast<float>(std::clamp(
								(chartT - static_cast<double>(musicFadeStartChartT)) /
								static_cast<double>(musicFadeEndChartT - musicFadeStartChartT),
								0.0, 1.0));
						}

						double musicT = chartT - musicOffsetSec;
						if (musicT < 0.0)
							continue;
						double srcF = musicT * static_cast<double>(mb.sampleRate);
						if (srcF >= static_cast<double>(mb.frameCount))
							break;
						float sL = 0.0f, sR = 0.0f;
						sampleBufferStereo(mb, srcF, sL, sR);
						mix[f * 2 + 0] += sL * bgmGain * fadeMul;
						mix[f * 2 + 1] += sR * bgmGain * fadeMul;
					}
				}
			}

			// 2. Mix chart sound effects (note hits + hold connector loops) matching ScoreEditorTimeline::updateNoteSE()
			if (includeSfx)
			{
				const float seMasterGain = std::clamp(config.seVolume, 0.0f, 1.0f) * masterVol;
				if (seMasterGain > 1e-4f)
				{
					std::string packName = "01";
					size_t profIdx = context.audio.getSoundEffectsProfileIndex();
					if (profIdx < Audio::soundEffectsProfileNames.size())
						packName = Audio::soundEffectsProfileNames[profIdx];
					else if (!Audio::soundEffectsProfileNames.empty())
						packName = Audio::soundEffectsProfileNames[0];

					const std::string seDir = Application::getAppDir() + "res\\sound\\" + packName + "\\";
					std::unordered_map<std::string, std::unique_ptr<Audio::SoundBuffer>> seCache;
					auto getSeBuffer = [&](const std::string& name) -> const Audio::SoundBuffer* {
						if (name.empty())
							return nullptr;
						auto it = seCache.find(name);
						if (it != seCache.end())
							return (it->second && it->second->isValid()) ? it->second.get() : nullptr;

						auto sb = std::make_unique<Audio::SoundBuffer>();
						std::string file = seDir + name + ".mp3";
						// Sounds that a custom pack lacks are taken from the first pack
						if (!IO::File::exists(file) && !Audio::soundEffectsProfileNames.empty())
							file = Application::getAppDir() + "res\\sound\\" + Audio::soundEffectsProfileNames[0] + "\\" + name + ".mp3";
						Audio::decodeAudioFile(file, *sb);
						const Audio::SoundBuffer* ptr = sb->isValid() ? sb.get() : nullptr;
						seCache.emplace(name, std::move(sb));
						return ptr;
					};

					const Score& score = context.score;

					// 2a. Single note hit SFX (deduplicated per tick + seName)
					std::unordered_set<std::string> triggeredHits;
					for (const auto& [id, note] : score.notes)
					{
						std::string_view seView = note.getSE(score);
						if (seView.empty())
							continue;

						double noteTime = static_cast<double>(accumulateDuration(note.tick, TICKS_PER_BEAT, score.tempoChanges));
						if (noteTime < static_cast<double>(suppressBeforeTime) - EPS)
							continue;

						std::string seName(seView);
						std::string dedupKey = std::to_string(note.tick) + "-" + seName;
						if (!triggeredHits.insert(dedupKey).second)
							continue;

						double relStart = noteTime - static_cast<double>(chartStartT);
						const Audio::SoundBuffer* sb = getSeBuffer(seName);
						if (!sb)
							continue;

						const double clipDur = static_cast<double>(sb->frameCount) / static_cast<double>(sb->sampleRate);
						if (relStart >= dur || relStart + clipDur <= 0.0)
							continue;

						const float gain = getBaseSeVolume(seName) * seMasterGain;
						const size_t outBegin = (relStart > 0.0) ? static_cast<size_t>(std::floor(relStart * OUT_RATE)) : 0;
						const size_t outEnd = std::min(totalFrames, static_cast<size_t>(std::ceil((relStart + clipDur) * OUT_RATE)));
						for (size_t f = outBegin; f < outEnd; ++f)
						{
							double localT = (static_cast<double>(f) / static_cast<double>(OUT_RATE)) - relStart;
							if (localT < 0.0)
								continue;
							double srcF = localT * static_cast<double>(sb->sampleRate);
							if (srcF >= static_cast<double>(sb->frameCount))
								break;
							float sL = 0.0f, sR = 0.0f;
							sampleBufferStereo(*sb, srcF, sL, sR);
							mix[f * 2 + 0] += sL * gain;
							mix[f * 2 + 1] += sR * gain;
						}
					}

					// 2b. Hold connector looping SFX (merge overlapping intervals per connectSE like EXTENDABLE pool)
					std::unordered_map<std::string, std::vector<std::pair<double, double>>> connectIntervals;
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
							if (step.step_type == HoldStepType::Skip)
								continue;
							auto sIt = score.notes.find(step.ID);
							if (sIt != score.notes.end())
								chain.push_back(&sIt->second);
						}
						chain.push_back(&endIt->second);

						for (size_t i = 0; i + 1 < chain.size(); ++i)
						{
							const Note* n1 = chain[i];
							const Note* n2 = chain[i + 1];
							const char* connectSE = n2->connectorSfx == CustomSoundEffect::Alt2   ? SE_CONNECT2
							                      : n2->connectorSfx == CustomSoundEffect::Alt3   ? SE_CONNECT3
							                      : n2->connectorSfx == CustomSoundEffect::Alt4   ? SE_CONNECT4
							                      : n2->connectorSfx == CustomSoundEffect::Mute   ? SE_NONE
							                                                                      : SE_CONNECT;
							if (!connectSE || connectSE[0] == '\0')
								continue;

							double t1 = static_cast<double>(accumulateDuration(n1->tick, TICKS_PER_BEAT, score.tempoChanges));
							double t2 = static_cast<double>(accumulateDuration(n2->tick, TICKS_PER_BEAT, score.tempoChanges));
							if (t2 <= t1 + 1e-4)
								continue;
							if (t2 <= static_cast<double>(suppressBeforeTime) + EPS)
								continue;
							t1 = std::max(t1, static_cast<double>(suppressBeforeTime));
							if (t2 <= static_cast<double>(chartStartT) || t1 >= static_cast<double>(chartEndT))
								continue;
							connectIntervals[connectSE].emplace_back(t1, t2);
						}
					}

					for (auto& [seName, intervals] : connectIntervals)
					{
						const Audio::SoundBuffer* sb = getSeBuffer(seName);
						if (!sb || sb->frameCount < 16)
							continue;

						std::sort(intervals.begin(), intervals.end());
						std::vector<std::pair<double, double>> merged;
						for (const auto& iv : intervals)
						{
							if (merged.empty() || iv.first > merged.back().second + 0.005)
								merged.push_back(iv);
							else
								merged.back().second = std::max(merged.back().second, iv.second);
						}

						const double loopStart = (sb->frameCount > 8000) ? 3000.0 : 0.0;
						const double loopEnd = (sb->frameCount > 8000) ? static_cast<double>(sb->frameCount - 3000) : static_cast<double>(sb->frameCount);
						const double loopLen = std::max(1.0, loopEnd - loopStart);
						const float gain = getBaseSeVolume(seName) * seMasterGain;

						for (const auto& [t1, t2] : merged)
						{
							double rel1 = t1 - static_cast<double>(chartStartT);
							double rel2 = t2 - static_cast<double>(chartStartT);
							const size_t outBegin = (rel1 > 0.0) ? static_cast<size_t>(std::floor(rel1 * OUT_RATE)) : 0;
							const size_t outEnd = std::min(totalFrames, static_cast<size_t>(std::ceil(rel2 * OUT_RATE)));
							for (size_t f = outBegin; f < outEnd; ++f)
							{
								double outT = static_cast<double>(f) / static_cast<double>(OUT_RATE);
								double localT = outT - rel1;
								if (localT < 0.0)
									continue;
								double srcF = localT * static_cast<double>(sb->sampleRate);
								if (srcF >= loopEnd)
								{
									srcF = loopStart + std::fmod(srcF - loopStart, loopLen);
								}
								float env = 1.0f;
								double remT = rel2 - outT;
								if (remT < 0.005)
									env = static_cast<float>(std::clamp(remT / 0.005, 0.0, 1.0));

								float sL = 0.0f, sR = 0.0f;
								sampleBufferStereo(*sb, srcF, sL, sR);
								mix[f * 2 + 0] += sL * gain * env;
								mix[f * 2 + 1] += sR * gain * env;
							}
						}
					}

					for (auto& [_, sb] : seCache)
					{
						if (sb)
							sb->dispose();
					}
					seCache.clear();
				}
			}

			// 2b. Optional global audio fade-out (fades overall BGM + SFX mix smoothly to silence at the end)
			if (globalFadeOutSec > 0.0005f)
			{
				const double fadeDur = std::min(dur, static_cast<double>(globalFadeOutSec));
				const double fadeStartT = std::max(0.0, dur - fadeDur);
				const size_t startFrame = static_cast<size_t>(std::floor(fadeStartT * static_cast<double>(OUT_RATE)));
				for (size_t f = startFrame; f < totalFrames; ++f)
				{
					const double tSec = static_cast<double>(f) / static_cast<double>(OUT_RATE);
					const float gain = static_cast<float>(std::clamp((dur - tSec) / std::max(1e-6, fadeDur), 0.0, 1.0));
					mix[f * 2 + 0] *= gain;
					mix[f * 2 + 1] *= gain;
				}
			}

			// 3. Write 16-bit PCM stereo WAV file
			std::vector<int16_t> pcm(totalFrames * OUT_CH);
			for (size_t i = 0; i < mix.size(); ++i)
			{
				float s = mix[i];
				// Soft-clip peaks > 0.90 to avoid harsh digital clipping when many SFX stack
				if (std::abs(s) > 0.90f)
					s = std::copysign(0.90f + 0.10f * std::tanh((std::abs(s) - 0.90f) * 5.0f), s);
				s = std::clamp(s, -1.0f, 1.0f);
				pcm[i] = static_cast<int16_t>(std::lrintf(s * 32767.0f));
			}

			std::ofstream ofs(std::filesystem::path(IO::mbToWideStr(outWavPath)), std::ios::binary);
			if (!ofs.is_open())
				return false;

			const uint32_t dataBytes = static_cast<uint32_t>(pcm.size() * sizeof(int16_t));
			const uint32_t riffSize = 36 + dataBytes;
			const uint32_t fmtSize = 16;
			const uint16_t audioFmt = 1; // PCM
			const uint16_t bitsPerSample = 16;
			const uint32_t byteRate = OUT_RATE * OUT_CH * (bitsPerSample / 8);
			const uint16_t blockAlign = OUT_CH * (bitsPerSample / 8);

			ofs.write("RIFF", 4);
			ofs.write(reinterpret_cast<const char*>(&riffSize), 4);
			ofs.write("WAVE", 4);
			ofs.write("fmt ", 4);
			ofs.write(reinterpret_cast<const char*>(&fmtSize), 4);
			ofs.write(reinterpret_cast<const char*>(&audioFmt), 2);
			ofs.write(reinterpret_cast<const char*>(&OUT_CH), 2);
			ofs.write(reinterpret_cast<const char*>(&OUT_RATE), 4);
			ofs.write(reinterpret_cast<const char*>(&byteRate), 4);
			ofs.write(reinterpret_cast<const char*>(&blockAlign), 2);
			ofs.write(reinterpret_cast<const char*>(&bitsPerSample), 2);
			ofs.write("data", 4);
			ofs.write(reinterpret_cast<const char*>(&dataBytes), 4);
			ofs.write(reinterpret_cast<const char*>(pcm.data()), static_cast<std::streamsize>(dataBytes));
			ofs.flush();
			return ofs.good();
		}
	}

	void ScorePreviewWindow::renderStage(
		ImDrawList* dl,
		const Score& score,
		float currentTime,
		const ImVec2& origin,
		const ImVec2& avail,
		std::unique_ptr<Renderer>& renderer,
		std::vector<std::unique_ptr<Framebuffer>>& fboPool,
		std::unordered_map<uint64_t, GroupTimeline>* externalGroupCache,
		const StageRenderOptions* opts)
	{
		float noteSpeed = std::clamp(config.previewNoteSpeed, 1.0f, 20.0f);
		float noteSizeScale = std::clamp(config.previewNoteSize, 0.5f, 2.0f);
		float particleSizeScale = std::clamp(config.previewParticleSize, 0.25f, 2.0f);
		float laneBallSizeScale = std::clamp(config.previewLaneBallSize, 0.25f, 2.0f);
		float starSprayDistScale = std::clamp(config.previewStarSprayDistance, 0.25f, 2.0f);
		float connBaseOpacity = std::clamp(config.previewConnectorOpacity, 0.0f, 1.0f);
		const float suppressBefore = opts ? opts->suppressNotesBeforeTime : -1e9f;

		StageLayout stage = computeStageLayout(origin, avail);
		dl->PushClipRect(stage.canvasMin, stage.canvasMax, true);

		// 1. Background (transparent when compositing over a video bg, override image for export, or editor default)
		const bool transparentBg = opts && opts->transparentBg;
		if (!transparentBg)
		{
			dl->AddRectFilled(stage.canvasMin, stage.canvasMax, IM_COL32(0, 0, 0, 255));
			const Texture* bgTex = nullptr;
			Color bgMask = config.previewBackgroundMask;
			if (opts && opts->useOverrideBg)
			{
				bgTex = opts->overrideBgTex;
				bgMask = opts->overrideMask;
			}
			else if (config.previewDrawBackground && hasLoadedBgTex)
			{
				bgTex = &previewBgTex;
			}

			if (bgTex && bgTex->getID() != 0 && bgTex->getWidth() > 0 && bgTex->getHeight() > 0)
			{
				float imgAspect = static_cast<float>(bgTex->getWidth()) / static_cast<float>(bgTex->getHeight());
				float canW = stage.canvasMax.x - stage.canvasMin.x;
				float canH = stage.canvasMax.y - stage.canvasMin.y;
				float canAspect = canW / std::max(1.0f, canH);

				// Cover-fit image without stretching
				float drawW = canW, drawH = canH;
				if (canAspect > imgAspect)
				{
					drawW = canW;
					drawH = canW / imgAspect;
				}
				else
				{
					drawH = canH;
					drawW = canH * imgAspect;
				}
				ImVec2 bgMin(stage.canvasMin.x + (canW - drawW) * 0.5f, stage.canvasMin.y + (canH - drawH) * 0.5f);
				ImVec2 bgMax(bgMin.x + drawW, bgMin.y + drawH);
				dl->AddImage(static_cast<ImTextureID>(bgTex->getID()), bgMin, bgMax,
				             ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 255));

				if (bgMask.a > 0.001f)
				{
					dl->AddRectFilled(stage.canvasMin, stage.canvasMax,
					                  colorToImU32(bgMask, bgMask.a));
				}
			}
		}

		float pxScale = stage.stageH / 720.0f;

		auto getStageskinTex = [](std::initializer_list<const char*> candidates) -> const Texture* {
			for (const char* name : candidates)
			{
				int idx = ResourceManager::getStageskinTexture(name);
				if (idx >= 0 && idx < static_cast<int>(ResourceManager::stageskin_textures.size()) &&
				    ResourceManager::stageskin_textures[idx].getID() != 0)
				{
					return &ResourceManager::stageskin_textures[idx];
				}
			}
			return nullptr;
		};

		const Texture* stageOverlayTex = getStageskinTex({ "stage", "stage_cover" });
		const Texture* stageArcTex     = getStageskinTex({ "arc", "judgment_line", "judgeline" });
		const Texture* stageReceptorTex = getStageskinTex({ "receptor", "lane_ball", "judgment" });
		const Texture* stagePortalTex  = getStageskinTex({ "portal", "spawn", "note_spawn" });

		// 2. Stage / Curved white judgment arc spanning the 9 main receptors (-4..+4)
		if (stageOverlayTex)
		{
			dl->AddImage(
				static_cast<ImTextureID>(stageOverlayTex->getID()),
				stage.stageMin,
				ImVec2(stage.stageMin.x + stage.stageW, stage.stageMin.y + stage.stageH),
				ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 255));
		}
		else if (stageArcTex)
		{
			// Sonolus-style bent ribbon: stretch a single vertical cross-section sprite (e.g. 1x32)
			// smoothly along the entire curved judgment arc (-4..+4)
			constexpr int ARC_SEGMENTS = 64;
			const float arcTexH = static_cast<float>(std::max(1, stageArcTex->getHeight()));
			const float halfThick = 0.5f * arcTexH * pxScale;
			ImVec2 prevIn{}, prevOut{};
			float prevU = 0.0f;
			for (int i = 0; i <= ARC_SEGMENTS; ++i)
			{
				float u = static_cast<float>(i) / static_cast<float>(ARC_SEGMENTS);
				float lane = -4.0f + 8.0f * u;
				float angle = lane * LANE_ANGLE_RAD;
				float nx = std::sin(angle);
				float ny = std::cos(angle);
				ImVec2 center = stage.receptorPos(lane);
				ImVec2 ptIn(center.x - nx * halfThick, center.y - ny * halfThick);
				ImVec2 ptOut(center.x + nx * halfThick, center.y + ny * halfThick);
				if (i > 0)
				{
					dl->AddImageQuad(
						static_cast<ImTextureID>(stageArcTex->getID()),
						prevIn, ptIn, ptOut, prevOut,
						ImVec2(prevU, 0.0f), ImVec2(u, 0.0f), ImVec2(u, 1.0f), ImVec2(prevU, 1.0f),
						IM_COL32(255, 255, 255, 255));
				}
				prevIn = ptIn;
				prevOut = ptOut;
				prevU = u;
			}
		}
		else
		{
			constexpr int ARC_SEGMENTS = 64;
			std::vector<ImVec2> arcPoints;
			arcPoints.reserve(ARC_SEGMENTS + 1);
			for (int i = 0; i <= ARC_SEGMENTS; ++i)
			{
				float lane = -4.0f + 8.0f * (static_cast<float>(i) / static_cast<float>(ARC_SEGMENTS));
				arcPoints.push_back(stage.receptorPos(lane));
			}
			dl->AddPolyline(arcPoints.data(), static_cast<int>(arcPoints.size()), IM_COL32(140, 225, 255, 55), 0, 10.0f * pxScale);
			dl->AddPolyline(arcPoints.data(), static_cast<int>(arcPoints.size()), IM_COL32(235, 245, 255, 220), 0, 3.5f * pxScale);
		}

		// 3. Draw 9 glowing receptors (scaled independently by Lane Balls Size, unaffected by Note Size)
		const float laneBallR = stage.receptorRadius * laneBallSizeScale;
		for (int rIdx = -4; rIdx <= 4; ++rIdx)
		{
			ImVec2 pt = stage.receptorPos(static_cast<float>(rIdx));
			if (config.previewShowGuides)
			{
				dl->AddLine(stage.portal, pt, IM_COL32(150, 200, 255, 36), 1.5f * pxScale);
			}
			if (stageReceptorTex)
			{
				// 50% bigger than previous 1.25x (1.875x) and scaled proportionally by resolution (200x200 = 1.0x)
				const float resScaleX = static_cast<float>(std::max(1, stageReceptorTex->getWidth())) / 200.0f;
				const float resScaleY = static_cast<float>(std::max(1, stageReceptorTex->getHeight())) / 200.0f;
				const float halfW = laneBallR * 1.875f * resScaleX;
				const float halfH = laneBallR * 1.875f * resScaleY;
				dl->AddImage(
					static_cast<ImTextureID>(stageReceptorTex->getID()),
					ImVec2(pt.x - halfW, pt.y - halfH),
					ImVec2(pt.x + halfW, pt.y + halfH),
					ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 255));
			}
			else
			{
				dl->AddCircleFilled(pt, laneBallR * 1.25f, IM_COL32(220, 240, 255, 26), 32);
				dl->AddCircle(pt, laneBallR, IM_COL32(245, 250, 255, 195), 32, 2.8f * pxScale);
				dl->AddCircleFilled(pt, laneBallR * 0.48f, IM_COL32(255, 255, 240, 235), 24);
				dl->AddCircleFilled(pt, laneBallR * 0.68f, IM_COL32(255, 255, 230, 72), 24);
			}
		}

		// 4. Compile GroupTimelines for all active (layer_id, sublayer_id) pairs
		std::unordered_map<uint64_t, GroupTimeline> localGroupCache;
		auto& groupCache = externalGroupCache ? *externalGroupCache : localGroupCache;
		auto getGroup = [&](int layerId, int sublayerId) -> const GroupTimeline& {
			uint64_t key = makeGroupKey(layerId, sublayerId);
			auto it = groupCache.find(key);
			if (it == groupCache.end())
			{
				it = groupCache.emplace(key, buildGroupTimeline(score, layerId, sublayerId)).first;
			}
			return it->second;
		};

		struct ComputedNote
		{
			const Note* note;
			float noteTime;
			float noteScaled;
			float sonolusLane;
			float progress;
			float distFrac;
			float alpha;
			ImVec2 pos;
			float radius;
		};

		std::unordered_map<int, ComputedNote> computedNotes;
		computedNotes.reserve(score.notes.size());

		int currentCombo = 0;

		struct HitEffect
		{
			ImVec2 pos;
			float age;
			int noteId;
			bool isFlick;
			FlickType flickDir;
			bool isHold;
			bool isHoldTick;
		};
		std::vector<HitEffect> hitEffects;

		constexpr float BASE_EFFECT_DURATION = 0.38f;
		constexpr float TICK_EFFECT_DURATION = 0.30f;
		constexpr float SLICE_EFFECT_DURATION = 0.30f;
		constexpr float MAX_EFFECT_AGE = BASE_EFFECT_DURATION;

		for (const auto& [id, note] : score.notes)
		{
			const bool isHidden = (note.getStepType() == HoldStepType::Hidden);
			float noteTime = accumulateDuration(note.tick, TICKS_PER_BEAT, score.tempoChanges);

			if (noteTime < suppressBefore - EPS)
				continue;

			if (!isHidden)
			{
				if (noteTime <= currentTime + EPS)
				{
					++currentCombo;
					float age = currentTime - noteTime;
					if (age >= 0.0f && age <= MAX_EFFECT_AGE)
					{
						float effLane = editorLaneToSonolusLane(getEffectiveNoteLane(note, score));
						bool isHoldTick = ((note.getType() == NoteType::HoldMid || note.getType() == NoteType::HoldEnd) && !note.isFlick());
						hitEffects.push_back({
							stage.receptorPos(effLane),
							age,
							id,
							note.isFlick(),
							note.flick,
							note.isHold(score.holdNotes),
							isHoldTick
						});
					}
				}
			}

			const auto& group = getGroup(note.layer_id, note.sublayer_id);
			float noteApproachTime = getLayerApproachTime(score, note.layer_id, noteSpeed);
			float noteScaled = group.evaluateScaledTime(noteTime, true);
			float currScaled = group.evaluateScaledTime(currentTime, false);
			float scaledRemaining = noteScaled - currScaled;
			float progress = 1.0f - (scaledRemaining / noteApproachTime);

			float effLane = editorLaneToSonolusLane(getEffectiveNoteLane(note, score));
			float distFrac = approachDistanceFactor(progress);
			float alpha = group.evaluateOpacity(currentTime, false);
			ImVec2 pos = stage.pointAt(effLane, distFrac);
			float radius = approachNoteRadius(progress, stage.baseNoteRadius, noteSizeScale);

			computedNotes.emplace(id, ComputedNote{ &note, noteTime, noteScaled, effLane, progress, distFrac, alpha, pos, radius });
		}

		// 5. Draw exact Sonolus Particles.scp 5-sprite Hit Effects
		const unsigned int texStar      = getParticleTexID("particle_star");
		const unsigned int texSlice     = getParticleTexID("particle_slice");
		const unsigned int texRingThin  = getParticleTexID("particle_ring_thin");
		const unsigned int texGlowOrb   = getParticleTexID("particle_glow_orb");
		const unsigned int texRingThick = getParticleTexID("particle_ring_thick");
		const Color WHITE_COL{ 1.0f, 1.0f, 1.0f, 1.0f };

		for (const auto& fx : hitEffects)
		{
			const ParticleColorSet& ps =
				fx.isFlick ? (fx.flickDir == FlickType::Left  ? config.previewParticles.flickLeft
				            : fx.flickDir == FlickType::Right ? config.previewParticles.flickRight
				            : fx.flickDir == FlickType::Up    ? config.previewParticles.flickUp
				                                              : config.previewParticles.flickDown)
				: (fx.isHold ? config.previewParticles.hold : config.previewParticles.tap);

			const float tickScale = fx.isHoldTick ? 0.60f : 1.0f;
			const float unitR = stage.particleBaseUnit * tickScale * particleSizeScale;
			const float effectDur = fx.isHoldTick ? TICK_EFFECT_DURATION : BASE_EFFECT_DURATION;
			const float t = fx.age / effectDur;

			if (t >= 0.0f && t <= 1.0f)
			{
				const float sizeEase = fx.isFlick ? easeOutExpo(t) : easeOutCubic(t);

				if (texGlowOrb != 0)
				{
					float halfSz = std::lerp(0.432f, 1.62f, sizeEase) * unitR;
					float alpha = 1.0f - t;
					dl->AddImage(static_cast<ImTextureID>(texGlowOrb),
					             ImVec2(fx.pos.x - halfSz, fx.pos.y - halfSz),
					             ImVec2(fx.pos.x + halfSz, fx.pos.y + halfSz),
					             ImVec2(0, 0), ImVec2(1, 1),
					             colorToImU32(WHITE_COL, alpha));
				}

				if (texRingThick != 0)
				{
					float halfSz = std::lerp(0.7812f, 2.9295f, sizeEase) * unitR;
					float alpha = 1.0f - easeInOutSine(t);
					dl->AddImage(static_cast<ImTextureID>(texRingThick),
					             ImVec2(fx.pos.x - halfSz, fx.pos.y - halfSz),
					             ImVec2(fx.pos.x + halfSz, fx.pos.y + halfSz),
					             ImVec2(0, 0), ImVec2(1, 1),
					             colorToImU32(ps.ring, alpha));
				}

				if (texRingThin != 0)
				{
					float halfSz = std::lerp(0.60984f, 2.2869f, sizeEase) * unitR;
					float alpha = 1.0f - easeInOutSine(t);
					dl->AddImage(static_cast<ImTextureID>(texRingThin),
					             ImVec2(fx.pos.x - halfSz, fx.pos.y - halfSz),
					             ImVec2(fx.pos.x + halfSz, fx.pos.y + halfSz),
					             ImVec2(0, 0), ImVec2(1, 1),
					             colorToImU32(WHITE_COL, alpha));
				}

				if (texStar != 0)
				{
					const float distEase = easeOutQuad(t);
					const float starAlpha = 1.0f - easeInCubic(t);
					const int copyCount = fx.isHoldTick ? 1 : 2;

					for (int grp = 0; grp < 2; ++grp)
					{
						const Color& starCol = (grp == 0) ? ps.star2 : ps.star1;
						for (int copy = 0; copy < copyCount; ++copy)
						{
							for (int p = 0; p < 4; ++p)
							{
								uint32_t seed = static_cast<uint32_t>(fx.noteId * 977 + grp * 131 + copy * 37 + p * 13 + 1);
								float ang = hash01(seed) * 2.0f * PI;
								float rSize = 0.35f + 0.65f * hash01(seed + 7919u);
								float d0 = 1.0f + 0.3f * static_cast<float>(p);
								float d1 = d0 + 2.0f;
								float dist = std::lerp(d0, d1, distEase) * unitR * starSprayDistScale;
								float halfSz = 0.25f * rSize * unitR;

								ImVec2 spPos(fx.pos.x + std::cos(ang) * dist, fx.pos.y + std::sin(ang) * dist);
								dl->AddImage(static_cast<ImTextureID>(texStar),
								             ImVec2(spPos.x - halfSz, spPos.y - halfSz),
								             ImVec2(spPos.x + halfSz, spPos.y + halfSz),
								             ImVec2(0, 0), ImVec2(1, 1),
								             colorToImU32(starCol, starAlpha));
							}
						}
					}
				}
			}

			if (fx.isFlick && texSlice != 0)
			{
				const float ts = fx.age / SLICE_EFFECT_DURATION;
				if (ts >= 0.0f && ts <= 1.0f)
				{
					float sliceEase = easeOutQuart(ts);
					float halfW = std::lerp(2.0f, 6.0f, sliceEase) * stage.particleBaseUnit * particleSizeScale;
					float halfH = std::lerp(0.10f, 0.30f, sliceEase) * stage.particleBaseUnit * particleSizeScale;
					float alpha = 1.0f - easeInQuad(ts);
					float rot = (fx.flickDir == FlickType::Up || fx.flickDir == FlickType::Down) ? (PI * 0.5f) : 0.0f;
					drawRotatedImage(dl, texSlice, fx.pos, halfW, halfH, rot, colorToImU32(WHITE_COL, alpha));
				}
			}
		}

		// 6. FBO-Fused Hold Connectors (all segments + rounded balls fused at 100% solid white per layer/sublayer, then composited ONCE with transparency -> ZERO overlaps, ZERO bowties, ZERO seams!)
		struct ConnectorCapsule
		{
			ImVec2 a;
			float ra;
			ImVec2 b;
			float rb;
		};
		struct ConnectorGroupBatch
		{
			float alpha{ 1.0f };
			std::vector<ConnectorCapsule> capsules;
		};
		std::unordered_map<uint64_t, ConnectorGroupBatch> connectorBatches;

		constexpr float SPRAY_INTERVAL = 0.065f; // Lively continuous stream of spraying stars
		constexpr float SPRAY_LIFETIME = 0.28f;  // Faster in-game spray travel speed

		struct ActiveHoldSpray
		{
			int holdId;
			float holdStartTime;
			float holdEndTime;
			std::vector<const ComputedNote*> chain;
		};
		std::vector<ActiveHoldSpray> activeHoldSprays;

		for (const auto& [holdId, hold] : score.holdNotes)
		{
			auto startIt = computedNotes.find(hold.hold_start.ID);
			auto endIt = computedNotes.find(hold.hold_end.ID);
			if (startIt == computedNotes.end() || endIt == computedNotes.end())
				continue;

			const float holdStartTime = startIt->second.noteTime;
			const float holdEndTime = endIt->second.noteTime;

			std::vector<const ComputedNote*> chain;
			chain.push_back(&startIt->second);
			for (const auto& step : hold.steps)
			{
				if (step.step_type == HoldStepType::Skip)
					continue;
				auto sIt = computedNotes.find(step.ID);
				if (sIt != computedNotes.end())
					chain.push_back(&sIt->second);
			}
			chain.push_back(&endIt->second);

			for (size_t i = 0; i + 1 < chain.size(); ++i)
			{
				const ComputedNote* c1 = chain[i];
				const ComputedNote* c2 = chain[i + 1];

				// Match note despawn & hit-effect cutoff (currentTime + EPS) and eliminate the exact-equality
				// crack where c2->noteTime == currentTime fell through both skip and isActive checks
				const float hitCutoff = currentTime + EPS;
				if (c1->noteTime <= hitCutoff && c2->noteTime <= hitCutoff)
					continue;

				const int l1 = c1->note->layer_id;
				const int s1 = c1->note->sublayer_id;
				const int l2 = c2->note->layer_id;
				const int s2 = c2->note->sublayer_id;
				const auto& group1 = getGroup(l1, s1);
				float rawVis = group1.evaluateOpacity(currentTime, true);
				const bool sameGroup = (l1 == l2 && s1 == s2);
				if (!sameGroup)
				{
					const auto& group2 = getGroup(l2, s2);
					rawVis *= group2.evaluateOpacity(currentTime, true);
				}

				float pA = c1->progress;
				float lA = c1->sonolusLane;
				float pB = c2->progress;
				float lB = c2->sonolusLane;

				const bool isActive = (c1->noteTime <= hitCutoff && c2->noteTime > hitCutoff);
				if (isActive)
				{
					// Anchor active hold connector on the judgment arc using SCALED TIME
					// so TimeSkips / speed changes match Sonolus Aurora HoldConnector exactly!
					if (sameGroup)
					{
						float currScaled1 = group1.evaluateScaledTime(currentTime, false);
						float dScaled = c2->noteScaled - c1->noteScaled;
						if (std::abs(dScaled) > EPS)
						{
							float scaledFrac = std::clamp((currScaled1 - c1->noteScaled) / dScaled, 0.0f, 1.0f);
							lA = std::lerp(c1->sonolusLane, c2->sonolusLane, scaledFrac);
						}
						else
						{
							lA = c1->sonolusLane;
						}
					}
					else if (std::abs(pB - pA) > EPS)
					{
						float progFrac = std::clamp((1.0f - pA) / (pB - pA), 0.0f, 1.0f);
						lA = std::lerp(c1->sonolusLane, c2->sonolusLane, progFrac);
					}
					else
					{
						float timeFrac = std::clamp((currentTime - c1->noteTime) / std::max(EPS, c2->noteTime - c1->noteTime), 0.0f, 1.0f);
						lA = std::lerp(c1->sonolusLane, c2->sonolusLane, timeFrac);
					}
					pA = 1.0f;
				}

				float connAlpha = rawVis * connBaseOpacity;
				if (connAlpha <= 0.01f)
					continue;

				constexpr float MAX_CONN_PROGRESS = 1.80f;

				// Skip segments completely behind portal or completely offscreen behind judgment arc (reverse notes)
				if (pA <= 0.0f && pB <= 0.0f)
					continue;
				if (pA >= MAX_CONN_PROGRESS && pB >= MAX_CONN_PROGRESS)
					continue;

				// Clip against portal (p = 0.0)
				if (pA < 0.0f && pB > 0.0f)
				{
					float frac = (0.0f - pA) / (pB - pA);
					pA = 0.0f;
					lA = std::lerp(lA, lB, frac);
				}
				else if (pB < 0.0f && pA > 0.0f)
				{
					float frac = (0.0f - pB) / (pA - pB);
					pB = 0.0f;
					lB = std::lerp(lB, lA, frac);
				}

				// Clip against far reverse boundary (p = MAX_CONN_PROGRESS) so reverse holds approach smoothly from behind
				if (pA > MAX_CONN_PROGRESS && pB < MAX_CONN_PROGRESS)
				{
					float frac = (MAX_CONN_PROGRESS - pA) / (pB - pA);
					pA = MAX_CONN_PROGRESS;
					lA = std::lerp(lA, lB, frac);
				}
				else if (pB > MAX_CONN_PROGRESS && pA < MAX_CONN_PROGRESS)
				{
					float frac = (MAX_CONN_PROGRESS - pB) / (pA - pB);
					pB = MAX_CONN_PROGRESS;
					lB = std::lerp(lB, lA, frac);
				}

				pA = std::clamp(pA, 0.0f, MAX_CONN_PROGRESS);
				pB = std::clamp(pB, 0.0f, MAX_CONN_PROGRESS);
				if (std::abs(pA - pB) < 1e-4f && std::abs(lA - lB) < 1e-4f)
					continue;

				uint64_t gKey = sameGroup
					? makeGroupKey(l1, s1)
					: (makeGroupKey(l1, s1) ^ (makeGroupKey(l2, s2) * 0x9E3779B97F4A7C15ULL + 0xBF58476D1CE4E5B9ULL));
				auto& batch = connectorBatches[gKey];
				batch.alpha = connAlpha;

				bool isStraight = std::abs(lA - lB) < 1e-3f;
				int subdivs = isStraight ? 4 : 18;

				ImVec2 prevPt{};
				float prevW = 0.0f;
				for (int s = 0; s <= subdivs; ++s)
				{
					float u = static_cast<float>(s) / static_cast<float>(subdivs);
					float ps = std::lerp(pA, pB, u);
					float ls = std::lerp(lA, lB, u);
					float ds = approachDistanceFactor(ps);
					ImVec2 pt = stage.pointAt(ls, ds);
					// Connector width tied directly to Note Size (75% of previous ratio)
					float hw = approachNoteRadius(ps, stage.baseNoteRadius, noteSizeScale) * DEFAULT_CONNECTOR_WIDTH_RATIO;

					if (s > 0)
					{
						batch.capsules.push_back({ prevPt, prevW, pt, hw });
					}
					prevPt = pt;
					prevW = hw;
				}
			}

			// Keep holds active for spraying while currently held OR while recently-spawned stars finish flying out
			if (currentTime >= holdStartTime - EPS && currentTime <= holdEndTime + SPRAY_LIFETIME + EPS)
			{
				activeHoldSprays.push_back({ holdId, holdStartTime, holdEndTime, std::move(chain) });
			}
		}

		// Render each (layer, sublayer) connector batch into its own solid-white FBO and composite ONCE!
		const int whiteTexIdx = ResourceManager::getTexture("white");
		if (renderer && whiteTexIdx != -1 && !ResourceManager::app_shaders.empty() && !connectorBatches.empty())
		{
			const Texture& whiteTex = ResourceManager::app_textures[whiteTexIdx];
			unsigned int fboW = std::max(64u, static_cast<unsigned int>(stage.stageW));
			unsigned int fboH = std::max(64u, static_cast<unsigned int>(stage.stageH));

			GLint prevFbo = 0;
			GLint prevVp[4] = { 0, 0, 0, 0 };
			GLboolean prevBlend = glIsEnabled(GL_BLEND);
			GLboolean prevSrgb = glIsEnabled(GL_FRAMEBUFFER_SRGB);
			GLboolean prevDepth = glIsEnabled(GL_DEPTH_TEST);
			GLboolean prevScissor = glIsEnabled(GL_SCISSOR_TEST);
			GLboolean prevCull = glIsEnabled(GL_CULL_FACE);
			glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
			glGetIntegerv(GL_VIEWPORT, prevVp);

			Shader* const shader = ResourceManager::app_shaders[0];
			shader->use();
			shader->setMatrix4("projection",
				previewCamera.getOffCenterOrthographicProjection(
					stage.stageMin.x, stage.stageMin.x + stage.stageW,
					stage.stageMin.y, stage.stageMin.y + stage.stageH));

			size_t fboIdx = 0;
			for (const auto& [gKey, batch] : connectorBatches)
			{
				if (batch.capsules.empty())
					continue;

				while (fboPool.size() <= fboIdx)
				{
					fboPool.push_back(std::make_unique<Framebuffer>(fboW, fboH));
				}
				Framebuffer& fbo = *fboPool[fboIdx++];
				if (fbo.getWidth() != fboW || fbo.getHeight() != fboH)
				{
					fbo.resize(fboW, fboH);
				}

				fbo.bind();
				glDisable(GL_FRAMEBUFFER_SRGB);
				glDisable(GL_BLEND);
				glDisable(GL_DEPTH_TEST);
				glDisable(GL_SCISSOR_TEST);
				glDisable(GL_CULL_FACE);
				glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
				glClear(GL_COLOR_BUFFER_BIT);

				renderer->beginBatch();
				for (const auto& cap : batch.capsules)
				{
					drawSolidSegmentToFBO(*renderer, whiteTex, cap.a, cap.ra, cap.b, cap.rb);
				}
				renderer->endBatch();

				// Composite fused silhouette ONCE with exact uniform color & opacity!
				// OpenGL FBO stores NDC y=+1 (up=stageMin.y) at v=1 and NDC y=-1 (down=stageMax.y) at v=0,
				// so uv0=(0,1) -> uv1=(1,0) aligns screen Y upright!
				dl->AddImage(
					static_cast<ImTextureID>(fbo.getTexture()),
					stage.stageMin,
					ImVec2(stage.stageMin.x + stage.stageW, stage.stageMin.y + stage.stageH),
					ImVec2(0, 1), ImVec2(1, 0),
					colorToImU32(config.previewConnectorColor, batch.alpha));
			}

			if (prevBlend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
			if (prevSrgb) glEnable(GL_FRAMEBUFFER_SRGB); else glDisable(GL_FRAMEBUFFER_SRGB);
			if (prevDepth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
			if (prevScissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
			if (prevCull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
			glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
			glViewport(prevVp[0], prevVp[1], prevVp[2], prevVp[3]);
		}

		// 6b. Top-center spawn portal (drawn ABOVE hold connectors, BELOW notes & simlines)
		if (stagePortalTex)
		{
			// Scale proportionally by resolution treating 200x200 as default (e.g. 450x450 = 2.25x for outer glow)
			const float resScaleX = static_cast<float>(std::max(1, stagePortalTex->getWidth())) / 200.0f;
			const float resScaleY = static_cast<float>(std::max(1, stagePortalTex->getHeight())) / 200.0f;
			const float halfW = stage.portalRadius * 1.42f * resScaleX;
			const float halfH = stage.portalRadius * 1.42f * resScaleY;
			dl->AddImage(
				static_cast<ImTextureID>(stagePortalTex->getID()),
				ImVec2(stage.portal.x - halfW, stage.portal.y - halfH),
				ImVec2(stage.portal.x + halfW, stage.portal.y + halfH),
				ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 255));
		}
		else
		{
			dl->AddCircleFilled(stage.portal, stage.portalRadius * 1.42f, IM_COL32(200, 225, 255, 32), 40);
			dl->AddCircle(stage.portal, stage.portalRadius * 1.24f, IM_COL32(215, 230, 250, 140), 40, 2.0f * pxScale);
			dl->AddCircleFilled(stage.portal, stage.portalRadius, IM_COL32(5, 8, 16, 255), 40);
			dl->AddCircle(stage.portal, stage.portalRadius, IM_COL32(245, 250, 255, 235), 40, 3.5f * pxScale);
			dl->AddCircle(stage.portal, stage.portalRadius * 0.82f, IM_COL32(190, 220, 255, 120), 36, 1.8f * pxScale);
		}

		// Draw independent Sonolus #NOTE_LINEAR_HOLD_GREEN spraying stars from each particle's own spawn position
		// at emitTime, aiming roughly toward the center of the top sphere so zigzag holds don't drag flying stars sideways!
		if (texStar != 0 && !activeHoldSprays.empty())
		{
			const float sprayUnit = stage.particleBaseUnit * 0.72f * particleSizeScale;
			const ParticleColorSet& holdPs = config.previewParticles.hold;

			for (const auto& sp : activeHoldSprays)
			{
				if (sp.chain.size() < 2)
					continue;

				int firstSlot = static_cast<int>(std::floor((currentTime - SPRAY_LIFETIME) / SPRAY_INTERVAL));
				int lastSlot  = static_cast<int>(std::floor(currentTime / SPRAY_INTERVAL));
				for (int slot = firstSlot; slot <= lastSlot; ++slot)
				{
					float emitTime = static_cast<float>(slot) * SPRAY_INTERVAL;
					if (emitTime < sp.holdStartTime - EPS || emitTime > sp.holdEndTime + EPS)
						continue;
					float age = currentTime - emitTime;
					if (age < 0.0f || age > SPRAY_LIFETIME)
						continue;

					// Evaluate the hold's exact judgment-arc position at emitTime (independent of current zigzag position)
					float spawnLane = sp.chain.front()->sonolusLane;
					for (size_t ci = 0; ci + 1 < sp.chain.size(); ++ci)
					{
						const ComputedNote* c1 = sp.chain[ci];
						const ComputedNote* c2 = sp.chain[ci + 1];
						if (emitTime >= c1->noteTime - EPS && emitTime <= c2->noteTime + EPS)
						{
							const bool sameGrp = (c1->note->layer_id == c2->note->layer_id &&
							                      c1->note->sublayer_id == c2->note->sublayer_id);
							if (sameGrp)
							{
								const auto& grp = getGroup(c1->note->layer_id, c1->note->sublayer_id);
								float emitScaled = grp.evaluateScaledTime(emitTime, false);
								float dScaled = c2->noteScaled - c1->noteScaled;
								if (std::abs(dScaled) > EPS)
								{
									float frac = std::clamp((emitScaled - c1->noteScaled) / dScaled, 0.0f, 1.0f);
									spawnLane = std::lerp(c1->sonolusLane, c2->sonolusLane, frac);
								}
								else
								{
									spawnLane = c1->sonolusLane;
								}
							}
							else
							{
								float frac = std::clamp((emitTime - c1->noteTime) / std::max(EPS, c2->noteTime - c1->noteTime), 0.0f, 1.0f);
								spawnLane = std::lerp(c1->sonolusLane, c2->sonolusLane, frac);
							}
							break;
						}
					}

					ImVec2 spawnPos = stage.receptorPos(spawnLane);
					float toPortalX = stage.portal.x - spawnPos.x;
					float toPortalY = stage.portal.y - spawnPos.y;
					float toPortalLen = std::max(1.0f, std::sqrt(toPortalX * toPortalX + toPortalY * toPortalY));
					float baseDirX = toPortalX / toPortalLen;
					float baseDirY = toPortalY / toPortalLen;
					float basePerpX = -baseDirY;
					float basePerpY = baseDirX;
					float baseAngle = std::atan2(baseDirY, baseDirX);

					float u = age / SPRAY_LIFETIME;
					// Almost linear travel (subtle 20% easeOutQuad blend) so stars stay fast instead of stalling near the end
					float moveEase = 0.80f * u + 0.20f * easeOutQuad(u);
					float fadeEase = easeInCubic(u);
					float alpha = 1.0f - fadeEase;

					for (int p = 0; p < 2; ++p)
					{
						const Color& starCol = (p == 0) ? holdPs.star2 : holdPs.star1;
						uint32_t seed = static_cast<uint32_t>(sp.holdId * 1301 + slot * 97 + p * 31 + 7);
						float r1 = hash01(seed);
						float r2 = hash01(seed + 1013u);
						float r3 = hash01(seed + 2719u);
						float r4 = 0.35f + 0.65f * hash01(seed + 4999u);
						float r5 = hash01(seed + 7103u);

						// Independent ballistic spray from a wider spawn area at the receptor, moving almost linearly toward top portal
						float starAngle = baseAngle + (-0.14f + 0.28f * r5);
						float dirX = std::cos(starAngle);
						float dirY = std::sin(starAngle);
						float offPerp  = (-2.2f + 4.4f * r1) * sprayUnit;
						float offAlong = std::lerp(-1.5f * r2, (6.0f + 3.0f * r3) * starSprayDistScale, moveEase) * sprayUnit;
						float halfSz   = std::lerp(0.25f, 0.10f, fadeEase) * r4 * stage.particleBaseUnit * particleSizeScale;

						ImVec2 starPos(
							spawnPos.x + basePerpX * offPerp + dirX * offAlong,
							spawnPos.y + basePerpY * offPerp + dirY * offAlong
						);
						dl->AddImage(static_cast<ImTextureID>(texStar),
						             ImVec2(starPos.x - halfSz, starPos.y - halfSz),
						             ImVec2(starPos.x + halfSz, starPos.y + halfSz),
						             ImVec2(0, 0), ImVec2(1, 1),
						             colorToImU32(starCol, alpha));
					}
				}
			}
		}

		// 7. Draw Simultaneous Lines (curved white concentric arcs between simultaneous notes)
		auto isSimlineActive = [&score](const Note& n) {
			const bool isDefault = n.isSimlineDefault(score.holdNotes);
			return n.hasLine ? isDefault : !isDefault;
		};

		std::vector<const ComputedNote*> visibleNotes;
		visibleNotes.reserve(computedNotes.size());
		for (const auto& [id, cn] : computedNotes)
		{
			if (cn.note->getStepType() == HoldStepType::Hidden)
				continue;
			// Despawn on the exact frame the note hits & triggers particles/combo (noteTime <= currentTime + EPS)
			if (cn.noteTime <= currentTime + EPS)
				continue;
			// Allow progress up to 1.80 so negative-speed (reverse) notes fly smoothly in from behind the arc
			if (cn.progress < 0.0f || cn.progress > 1.80f)
				continue;
			if (cn.alpha <= 0.01f)
				continue;
			visibleNotes.push_back(&cn);
		}

		std::vector<const ComputedNote*> simCandidates;
		for (const ComputedNote* cn : visibleNotes)
		{
			if (isSimlineActive(*cn->note))
				simCandidates.push_back(cn);
		}
		std::sort(simCandidates.begin(), simCandidates.end(), [](const ComputedNote* a, const ComputedNote* b) {
			if (a->note->tick != b->note->tick) return a->note->tick < b->note->tick;
			if (a->note->layer_id != b->note->layer_id) return a->note->layer_id < b->note->layer_id;
			if (a->note->sublayer_id != b->note->sublayer_id) return a->note->sublayer_id < b->note->sublayer_id;
			return a->sonolusLane < b->sonolusLane;
		});

		for (size_t i = 0; i + 1 < simCandidates.size(); ++i)
		{
			const ComputedNote* a = simCandidates[i];
			const ComputedNote* b = simCandidates[i + 1];
			if (a->note->tick == b->note->tick &&
			    a->note->layer_id == b->note->layer_id &&
			    a->note->sublayer_id == b->note->sublayer_id)
			{
				float simAlpha = std::min(a->alpha, b->alpha);
				ImU32 simCol = IM_COL32(255, 255, 255, static_cast<int>(235 * simAlpha));
				constexpr int SIM_SEGS = 24;
				std::vector<ImVec2> simPts;
				simPts.reserve(SIM_SEGS + 1);
				for (int s = 0; s <= SIM_SEGS; ++s)
				{
					float l = std::lerp(a->sonolusLane, b->sonolusLane, static_cast<float>(s) / SIM_SEGS);
					simPts.push_back(stage.pointAt(l, a->distFrac));
				}
				float thickness = (2.0f + 2.8f * a->distFrac) * pxScale;
				dl->AddPolyline(simPts.data(), static_cast<int>(simPts.size()), simCol, 0, thickness);
			}
		}

		// 8. Draw Notes using Preview Noteskin (Hold Mids AND Hold Ends both downsized to 0.70x!)
		std::sort(visibleNotes.begin(), visibleNotes.end(), [](const ComputedNote* a, const ComputedNote* b) {
			return a->progress < b->progress;
		});

		for (const ComputedNote* cn : visibleNotes)
		{
			const Note& note = *cn->note;
			int alphaByte = static_cast<int>(std::clamp(cn->alpha, 0.0f, 1.0f) * 255.0f);
			ImU32 tint = IM_COL32(255, 255, 255, alphaByte);
			bool isSmallHoldNote = ((note.getType() == NoteType::HoldMid || note.getType() == NoteType::HoldEnd) && !note.isFlick());

			const Texture& tex = resolvePreviewNoteTexture(note);
			if (tex.getID() != 0)
			{
				float halfSz = cn->radius * (isSmallHoldNote ? HOLD_TICK_SIZE_FACTOR : 1.0f);
				ImVec2 pMin(cn->pos.x - halfSz, cn->pos.y - halfSz);
				ImVec2 pMax(cn->pos.x + halfSz, cn->pos.y + halfSz);
				dl->AddImage(static_cast<ImTextureID>(tex.getID()), pMin, pMax, ImVec2(0, 0), ImVec2(1, 1), tint);
			}
			else
			{
				float r = cn->radius * (isSmallHoldNote ? HOLD_TICK_SIZE_FACTOR : 0.85f);
				if (note.isFlick())
				{
					float dirAngle = 0.0f;
					if (note.flick == FlickType::Down) dirAngle = PI;
					else if (note.flick == FlickType::Left) dirAngle = -PI * 0.5f;
					else if (note.flick == FlickType::Right) dirAngle = PI * 0.5f;

					auto rotPt = [&](float lx, float ly) {
						float c = std::cos(dirAngle), s = std::sin(dirAngle);
						return ImVec2(cn->pos.x + lx * c - ly * s, cn->pos.y + lx * s + ly * c);
					};
					ImVec2 p1 = rotPt(0.0f, -r * 1.15f);
					ImVec2 p2 = rotPt(-r * 0.95f, r * 0.85f);
					ImVec2 p3 = rotPt(r * 0.95f, r * 0.85f);
					dl->AddTriangleFilled(p1, p2, p3, IM_COL32(245, 55, 110, alphaByte));
					dl->AddTriangle(p1, p2, p3, IM_COL32(255, 235, 242, alphaByte), 2.5f * pxScale);
				}
				else if (note.isHold(score.holdNotes))
				{
					dl->AddCircleFilled(cn->pos, r, IM_COL32(40, 210, 155, alphaByte), 28);
					dl->AddCircle(cn->pos, r, IM_COL32(235, 255, 245, alphaByte), 28, 2.8f * pxScale);
				}
				else
				{
					dl->AddCircleFilled(cn->pos, r, IM_COL32(35, 140, 255, alphaByte), 28);
					dl->AddCircle(cn->pos, r, IM_COL32(235, 245, 255, alphaByte), 28, 3.0f * pxScale);
				}
			}
		}

		// 9. HUD: Current Segment Name (top-left) + Large Combo Display (upper-right)
		{
			ImFont* font = ImGui::GetFont();

			// Current segment name at top-left (where HP used to be)
			const bool showWaypoints = opts ? opts->showWaypointTitles : true;
			if (showWaypoints && !score.waypoints.empty())
			{
				const Waypoint* activeWp = nullptr;
				for (const auto& wp : score.waypoints)
				{
					float wpTime = accumulateDuration(wp.tick, TICKS_PER_BEAT, score.tempoChanges);
					if (wpTime <= currentTime + EPS)
						activeWp = &wp;
				}
				if (activeWp && !activeWp->waypoint_name.empty())
				{
					float segFontSize = std::max(14.0f, 22.0f * pxScale);
					ImVec2 segSz = font->CalcTextSizeA(segFontSize, FLT_MAX, 0.0f, activeWp->waypoint_name.c_str());
					ImVec2 segPos(stage.stageMin.x + 22.0f * pxScale, stage.stageMin.y + 20.0f * pxScale);
					float padX = 12.0f * pxScale;
					float padY = 6.0f * pxScale;
					dl->AddRectFilled(
						ImVec2(segPos.x - padX, segPos.y - padY),
						ImVec2(segPos.x + segSz.x + padX, segPos.y + segSz.y + padY),
						IM_COL32(10, 16, 28, 175), 6.0f * pxScale
					);
					dl->AddRect(
						ImVec2(segPos.x - padX, segPos.y - padY),
						ImVec2(segPos.x + segSz.x + padX, segPos.y + segSz.y + padY),
						IM_COL32(180, 215, 255, 95), 6.0f * pxScale, 0, 1.2f * pxScale
					);
					dl->AddText(font, segFontSize, ImVec2(segPos.x + 1.5f * pxScale, segPos.y + 1.5f * pxScale), IM_COL32(0, 0, 0, 165), activeWp->waypoint_name.c_str());
					dl->AddText(font, segFontSize, segPos, IM_COL32(242, 248, 255, 245), activeWp->waypoint_name.c_str());
				}
			}

			// Large Combo Display on upper-right
			if (currentCombo > 0)
			{
				float comboNumSize = std::max(28.0f, 64.0f * pxScale);
				float comboLblSize = std::max(13.0f, 20.0f * pxScale);

				char comboNumBuf[32];
				std::snprintf(comboNumBuf, sizeof(comboNumBuf), "%d", currentCombo);
				const char* comboLbl = "COMBO";

				ImVec2 numSz = font->CalcTextSizeA(comboNumSize, FLT_MAX, 0.0f, comboNumBuf);
				ImVec2 lblSz = font->CalcTextSizeA(comboLblSize, FLT_MAX, 0.0f, comboLbl);

				float comboCenterX = stage.stageMin.x + stage.stageW * 0.87f;
				float comboTopY = stage.stageMin.y + stage.stageH * 0.14f;

				ImVec2 numPos(comboCenterX - numSz.x * 0.5f, comboTopY);
				ImVec2 lblPos(comboCenterX - lblSz.x * 0.5f, comboTopY + numSz.y * 0.92f);

				dl->AddText(font, comboNumSize, ImVec2(numPos.x + 2.5f * pxScale, numPos.y + 2.5f * pxScale), IM_COL32(0, 0, 0, 175), comboNumBuf);
				dl->AddText(font, comboNumSize, numPos, IM_COL32(248, 252, 255, 245), comboNumBuf);

				dl->AddText(font, comboLblSize, ImVec2(lblPos.x + 1.5f * pxScale, lblPos.y + 1.5f * pxScale), IM_COL32(0, 0, 0, 165), comboLbl);
				dl->AddText(font, comboLblSize, lblPos, IM_COL32(215, 232, 255, 225), comboLbl);
			}
		}

		dl->PopClipRect();
	}

	void ScorePreviewWindow::renderIntroSlideGL(
		std::unique_ptr<Renderer>& renderer,
		float videoTime,
		float introDur,
		float width,
		float height)
	{
		if (!renderer || ResourceManager::app_shaders.empty() || introDur <= 0.05f || videoTime < 0.0f || videoTime >= introDur)
			return;

		const int whiteTexIdx = ResourceManager::getTexture("white");
		if (whiteTexIdx == -1)
			return;
		const Texture& whiteTex = ResourceManager::app_textures[whiteTexIdx];

		StageLayout stage = computeStageLayout(ImVec2(0.0f, 0.0f), ImVec2(width, height));
		const float pxScale = stage.stageH / 720.0f;

		const bool isEnstarsIntro = (videoExport.introSlideType == decltype(videoExport.introSlideType)::EnsembleStars);
		const float inDur = std::min(0.48f, introDur * 0.25f);
		const float outDur = std::min(0.55f, introDur * 0.25f);
		const float inT = std::clamp(videoTime / std::max(0.01f, inDur), 0.0f, 1.0f);
		const float outT = std::clamp((videoTime - (introDur - outDur)) / std::max(0.01f, outDur), 0.0f, 1.0f);
		const float eIn = easeOutCubic(inT);
		const float eOut = easeInCubic(outT);
		const float masterAlpha = std::clamp(eIn * (1.0f - eOut), 0.0f, 1.0f);
		if (!isEnstarsIntro && masterAlpha <= 0.005f)
			return;

		const float triInT = std::clamp((videoTime - 0.10f) / 0.42f, 0.0f, 1.0f);
		const float triEase = easeOutCubic(triInT) * (1.0f - eOut);
		const float textInT = std::clamp((videoTime - 0.08f) / 0.44f, 0.0f, 1.0f);
		const float textEase = easeOutCubic(textInT);
		const float stampInT = std::clamp((videoTime - 0.05f) / 0.38f, 0.0f, 1.0f);
		const float stampEase = easeOutCubic(stampInT);
		const float stampScale = 1.0f + (1.0f - stampEase) * 0.28f;

		// Save GL state and configure pure-OpenGL 2D orthographic rendering onto the currently bound exportFBO
		GLboolean prevBlend = glIsEnabled(GL_BLEND);
		GLboolean prevSrgb = glIsEnabled(GL_FRAMEBUFFER_SRGB);
		GLboolean prevDepth = glIsEnabled(GL_DEPTH_TEST);
		GLboolean prevScissor = glIsEnabled(GL_SCISSOR_TEST);
		GLboolean prevCull = glIsEnabled(GL_CULL_FACE);

		glDisable(GL_FRAMEBUFFER_SRGB);
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_SCISSOR_TEST);
		glDisable(GL_CULL_FACE);
		glEnable(GL_BLEND);
		glBlendEquation(GL_FUNC_ADD);
		glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
		glActiveTexture(GL_TEXTURE0);
		glViewport(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height));

		Shader* const shader = ResourceManager::app_shaders[0];
		shader->use();
		shader->setMatrix4("projection", previewCamera.getOffCenterOrthographicProjection(0.0f, width, 0.0f, height));

		Renderer& r = *renderer;
		r.beginBatch();

		const Color accent = videoExport.introAccentColor;

		if (videoExport.introSlideType == decltype(videoExport.introSlideType)::EnsembleStars)
		{
			auto clamp01 = [](float v) { return std::clamp(v, 0.0f, 1.0f); };
			auto easeInOutQuad = [](float u) {
				return (u < 0.5f) ? (2.0f * u * u) : (1.0f - std::pow(-2.0f * u + 2.0f, 2.0f) * 0.5f);
			};

			// Scale phases smoothly with introDur (at default 3.0s: 0.42s fade-in, 0.58s->1.48s triangle slide, 2.55s->3.00s fade-out)
			const float fadeInDur     = std::min(0.42f, introDur * 0.16f);
			const float triStart      = std::min(0.58f, introDur * 0.20f);
			const float triDur        = std::min(0.90f, introDur * 0.30f);
			const float fadeOutDur    = std::min(0.45f, introDur * 0.18f);
			const float fadeOutStart  = std::max(triStart + 0.15f, introDur - fadeOutDur);
			const float bgFadeOutDur  = std::max(0.05f, fadeOutDur * 0.44f);
			const float triFadeOutDur = std::max(0.04f, fadeOutDur * 0.27f);

			const float fadeIn = easeInOutQuad(clamp01(videoTime / std::max(0.01f, fadeInDur)));
			const float bgAlpha = 1.0f - clamp01((videoTime - fadeOutStart) / bgFadeOutDur);
			const float fgOutProgress = clamp01((videoTime - fadeOutStart) / std::max(0.01f, fadeOutDur));
			const float fgAlpha = fadeIn * (1.0f - easeInOutQuad(fgOutProgress));
			const float coverWhiteMix = easeOutCubic(clamp01(fgOutProgress * 1.4f)) * 0.72f;

			const float triSlide = easeOutCubic(clamp01((videoTime - triStart) / std::max(0.01f, triDur)));
			const float triOut = 1.0f - clamp01((videoTime - fadeOutStart) / triFadeOutDur);
			const float triAlpha = (videoTime >= triStart ? 1.0f : 0.0f) * triOut;

			// 1. Solid black backdrop covering the gameplay stage
			if (bgAlpha > 0.002f)
			{
				r.drawRectangle({ 0.0f, 0.0f }, { width, height }, whiteTex, 0.0f, 1.0f, 0.0f, 1.0f,
				                Color{ 0.0f, 0.0f, 0.0f, bgAlpha }, 0);
			}

			// 2. Diffuse top-center stage spotlight
			const float spotAlpha = fadeIn * bgAlpha;
			if (spotAlpha > 0.002f && videoExport.hasIntroSpotlightTex && videoExport.introSpotlightTex.getID() != 0)
			{
				const float sw = static_cast<float>(videoExport.introSpotlightTex.getWidth());
				const float sh = static_cast<float>(videoExport.introSpotlightTex.getHeight());
				r.drawRectangle({ 0.0f, 0.0f }, { width, height }, videoExport.introSpotlightTex,
				                0.0f, sw, 0.0f, sh, Color{ 1.0f, 1.0f, 1.0f, spotAlpha }, 1);
			}

			// Layout geometry (matched to 16:9 in-game Ensemble Stars proportions)
			const float coverSz = height * 0.412f;
			const float coverX = (width - coverSz) * 0.5f;
			const float coverY = height * 0.158f;

			// 3. Colored right triangle behind cover (bottom-left -> top-left -> top-right), sliding diagonally up-left
			if (triAlpha > 0.002f && triSlide > 0.001f)
			{
				const float shift = coverSz * 0.066f * triSlide;
				const float tx = coverX - shift;
				const float ty = coverY - shift;
				drawGLTriangle(r, whiteTex,
				               { tx, ty + coverSz },
				               { tx, ty },
				               { tx + coverSz, ty },
				               Color{ accent.r, accent.g, accent.b, triAlpha }, 2);
			}

			// 4. Square album cover + white wash on fade-out
			if (fgAlpha > 0.002f)
			{
				if (videoExport.hasIntroCoverTex && videoExport.introCoverTex.getID() != 0)
				{
					const float iw = static_cast<float>(videoExport.introCoverTex.getWidth());
					const float ih = static_cast<float>(videoExport.introCoverTex.getHeight());
					float sx1 = 0.0f, sx2 = iw, sy1 = 0.0f, sy2 = ih;
					if (iw > ih)
					{
						float margin = (iw - ih) * 0.5f;
						sx1 = margin;
						sx2 = iw - margin;
					}
					else if (ih > iw)
					{
						float margin = (ih - iw) * 0.5f;
						sy1 = margin;
						sy2 = ih - margin;
					}
					r.drawRectangle({ coverX, coverY }, { coverSz, coverSz }, videoExport.introCoverTex,
					                sx1, sx2, sy1, sy2, Color{ 1.0f, 1.0f, 1.0f, fgAlpha }, 3);
				}
				else
				{
					r.drawRectangle({ coverX, coverY }, { coverSz, coverSz }, whiteTex, 0.0f, 1.0f, 0.0f, 1.0f,
					                Color{ 24.0f / 255.0f, 30.0f / 255.0f, 46.0f / 255.0f, fgAlpha }, 3);
					drawGLTriangle(r, whiteTex,
					               { coverX, coverY + coverSz },
					               { coverX + coverSz, coverY + coverSz },
					               { coverX + coverSz, coverY + coverSz * 0.35f },
					               Color{ accent.r, accent.g, accent.b, 0.45f * fgAlpha }, 3);
				}

				if (coverWhiteMix > 0.002f)
				{
					r.drawRectangle({ coverX, coverY }, { coverSz, coverSz }, whiteTex, 0.0f, 1.0f, 0.0f, 1.0f,
					                Color{ 1.0f, 1.0f, 1.0f, coverWhiteMix * fgAlpha }, 4);
				}

				// 5. Difficulty tier pill badge ("Level <N>" with optional superscript '+')
				if (videoExport.hasIntroPillTex && videoExport.introPillTex.getID() != 0)
				{
					const float pw = static_cast<float>(videoExport.introPillTex.getWidth());
					const float ph = static_cast<float>(videoExport.introPillTex.getHeight());
					const float px = (width - pw) * 0.5f;
					const float py = height * 0.646f - ph * 0.5f;
					r.drawRectangle({ px, py }, { pw, ph }, videoExport.introPillTex,
					                0.0f, pw, 0.0f, ph, Color{ 1.0f, 1.0f, 1.0f, fgAlpha }, 5);
				}

				// 6. Centered Song Title
				const bool hasPill = (videoExport.hasIntroPillTex && videoExport.introPillTex.getID() != 0);
				if (videoExport.hasIntroTitleTex && videoExport.introTitleTex.getID() != 0)
				{
					const float tw = static_cast<float>(videoExport.introTitleTex.getWidth());
					const float th = static_cast<float>(videoExport.introTitleTex.getHeight());
					const float tx = (width - tw) * 0.5f;
					const float ty = height * (hasPill ? 0.722f : 0.676f) - th * 0.5f;
					r.drawRectangle({ tx, ty }, { tw, th }, videoExport.introTitleTex,
					                0.0f, tw, 0.0f, th, Color{ 1.0f, 1.0f, 1.0f, fgAlpha }, 6);
				}

				// 7. Centered Artist / Charter Credits
				if (videoExport.hasIntroExtraTex && videoExport.introExtraTex.getID() != 0)
				{
					const float ew = static_cast<float>(videoExport.introExtraTex.getWidth());
					const float eh = static_cast<float>(videoExport.introExtraTex.getHeight());
					const float ex = (width - ew) * 0.5f;
					const float ey = height * (hasPill ? 0.794f : 0.748f);
					const float clipH = std::min(eh, std::max(0.0f, height * 0.96f - ey));
					if (clipH > 2.0f)
					{
						r.drawRectangle({ ex, ey }, { ew, clipH }, videoExport.introExtraTex,
						                0.0f, ew, 0.0f, clipH,
						                Color{ 245.0f / 255.0f, 245.0f / 255.0f, 250.0f / 255.0f, 0.95f * fgAlpha }, 7);
					}
				}
			}

			r.endBatch();

			if (prevBlend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
			if (prevSrgb) glEnable(GL_FRAMEBUFFER_SRGB); else glDisable(GL_FRAMEBUFFER_SRGB);
			if (prevDepth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
			if (prevScissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
			if (prevCull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
			return;
		}

		// 1. Sleek full-frame dark veil + horizontal center ribbon
		r.drawRectangle({ 0.0f, 0.0f }, { width, height }, whiteTex, 0.0f, 1.0f, 0.0f, 1.0f,
		                Color{ 6.0f / 255.0f, 10.0f / 255.0f, 18.0f / 255.0f, (145.0f / 255.0f) * masterAlpha }, 0);

		const float bandHalfH = stage.stageH * 0.21f;
		const float centerY = stage.stageMin.y + stage.stageH * 0.50f;
		const float bandTop = centerY - bandHalfH;
		const float bandBot = centerY + bandHalfH;
		r.drawRectangle({ 0.0f, bandTop }, { width, bandBot - bandTop }, whiteTex, 0.0f, 1.0f, 0.0f, 1.0f,
		                Color{ 10.0f / 255.0f, 14.0f / 255.0f, 24.0f / 255.0f, (210.0f / 255.0f) * masterAlpha }, 1);
		drawGLLine(r, whiteTex, { 0.0f, bandTop }, { width, bandTop }, 2.5f * pxScale,
		           Color{ accent.r, accent.g, accent.b, 0.85f * masterAlpha }, 2);
		drawGLLine(r, whiteTex, { 0.0f, bandBot }, { width, bandBot }, 2.5f * pxScale,
		           Color{ accent.r, accent.g, accent.b, 0.85f * masterAlpha }, 2);

		// 2. Cover art anchor coordinates
		const float coverSz = stage.stageH * 0.29f;
		const float coverSlideX = (1.0f - eIn) * (-75.0f * pxScale) + eOut * (90.0f * pxScale);
		const float coverX = stage.stageMin.x + stage.stageW * 0.115f + coverSlideX;
		const float coverY = centerY - coverSz * 0.5f;

		// 3. Colored triangle popping out from UNDER the cover art
		if (triEase > 0.005f)
		{
			const float popOut = triEase * (coverSz * 0.44f);
			Vector2 triA{ coverX + coverSz * 0.08f, coverY + coverSz * 0.22f };
			Vector2 triB{ coverX - popOut * 0.72f, coverY + coverSz + popOut * 0.62f };
			Vector2 triC{ coverX + coverSz + popOut * 0.92f, coverY + coverSz + popOut * 0.26f };
			drawGLTriangle(r, whiteTex, triA, triB, triC, Color{ accent.r, accent.g, accent.b, 0.94f * masterAlpha }, 3);
			drawGLLine(r, whiteTex, triB, triC, 2.0f * pxScale, Color{ 1.0f, 1.0f, 1.0f, (190.0f / 255.0f) * masterAlpha }, 4);

			const float shardOut = triEase * (coverSz * 0.22f);
			Vector2 shA{ coverX + coverSz * 0.55f, coverY + coverSz * 0.15f };
			Vector2 shB{ coverX + coverSz + shardOut * 0.85f, coverY - shardOut * 0.52f };
			Vector2 shC{ coverX + coverSz + shardOut * 0.35f, coverY + coverSz * 0.48f };
			drawGLTriangle(r, whiteTex, shA, shB, shC, Color{ accent.r, accent.g, accent.b, 0.62f * masterAlpha }, 3);
		}

		// 4. Album Cover Art drawn ON TOP of the triangle's base (drop shadow + image + crisp white border)
		const float shadowOff = 8.0f * pxScale;
		r.drawRectangle({ coverX + shadowOff, coverY + shadowOff }, { coverSz, coverSz }, whiteTex, 0.0f, 1.0f, 0.0f, 1.0f,
		                Color{ 0.0f, 0.0f, 0.0f, (150.0f / 255.0f) * masterAlpha }, 5);

		if (videoExport.hasIntroCoverTex && videoExport.introCoverTex.getID() != 0 &&
		    videoExport.introCoverTex.getWidth() > 0 && videoExport.introCoverTex.getHeight() > 0)
		{
			const float iw = static_cast<float>(videoExport.introCoverTex.getWidth());
			const float ih = static_cast<float>(videoExport.introCoverTex.getHeight());
			float sx1 = 0.0f, sx2 = iw, sy1 = 0.0f, sy2 = ih;
			if (iw > ih)
			{
				float margin = (iw - ih) * 0.5f;
				sx1 = margin;
				sx2 = iw - margin;
			}
			else if (ih > iw)
			{
				float margin = (ih - iw) * 0.5f;
				sy1 = margin;
				sy2 = ih - margin;
			}
			r.drawRectangle({ coverX, coverY }, { coverSz, coverSz }, videoExport.introCoverTex,
			                sx1, sx2, sy1, sy2, Color{ 1.0f, 1.0f, 1.0f, masterAlpha }, 6);
		}
		else
		{
			r.drawRectangle({ coverX, coverY }, { coverSz, coverSz }, whiteTex, 0.0f, 1.0f, 0.0f, 1.0f,
			                Color{ 22.0f / 255.0f, 28.0f / 255.0f, 42.0f / 255.0f, (245.0f / 255.0f) * masterAlpha }, 6);
			drawGLTriangle(r, whiteTex,
			               { coverX, coverY + coverSz },
			               { coverX + coverSz, coverY + coverSz },
			               { coverX + coverSz, coverY + coverSz * 0.35f },
			               Color{ accent.r, accent.g, accent.b, 0.45f * masterAlpha }, 6);
		}
		const Color borderCol{ 1.0f, 1.0f, 1.0f, (240.0f / 255.0f) * masterAlpha };
		const float borderW = 3.0f * pxScale;
		drawGLLine(r, whiteTex, { coverX, coverY }, { coverX + coverSz, coverY }, borderW, borderCol, 7);
		drawGLLine(r, whiteTex, { coverX + coverSz, coverY }, { coverX + coverSz, coverY + coverSz }, borderW, borderCol, 7);
		drawGLLine(r, whiteTex, { coverX + coverSz, coverY + coverSz }, { coverX, coverY + coverSz }, borderW, borderCol, 7);
		drawGLLine(r, whiteTex, { coverX, coverY + coverSz }, { coverX, coverY }, borderW, borderCol, 7);

		// 5. Middle Slanted Level Stamp (pure OpenGL quad + GPU-scaled baked text texture — zero dynamic font baking!)
		const float baseStampTextW = videoExport.hasIntroStampTextTex ? static_cast<float>(videoExport.introStampTextTex.getWidth()) : (80.0f * pxScale);
		const float baseStampTextH = videoExport.hasIntroStampTextTex ? static_cast<float>(videoExport.introStampTextTex.getHeight()) : (60.0f * pxScale);
		const float stampW = std::max(106.0f * pxScale, baseStampTextW + 26.0f * pxScale) * stampScale;
		const float stampH = std::max(84.0f * pxScale, baseStampTextH + 18.0f * pxScale) * stampScale;
		const float stampSkew = 14.0f * pxScale * stampScale;
		const float stampBaseX = coverX + coverSz + 30.0f * pxScale + (1.0f - stampEase) * (25.0f * pxScale);
		const float stampY = centerY - stampH * 0.5f;

		Vector2 stTL{ stampBaseX + stampSkew, stampY };
		Vector2 stTR{ stampBaseX + stampW + stampSkew, stampY };
		Vector2 stBR{ stampBaseX + stampW, stampY + stampH };
		Vector2 stBL{ stampBaseX, stampY + stampH };
		const float stSh = 5.0f * pxScale;
		r.drawQuad({ stBL.x + stSh, stBL.y + stSh }, { stBR.x + stSh, stBR.y + stSh },
		           { stTL.x + stSh, stTL.y + stSh }, { stTR.x + stSh, stTR.y + stSh },
		           whiteTex, 0.0f, 1.0f, 0.0f, 1.0f, Color{ 0.0f, 0.0f, 0.0f, (130.0f / 255.0f) * masterAlpha }, 8);
		r.drawQuad(stBL, stBR, stTL, stTR, whiteTex, 0.0f, 1.0f, 0.0f, 1.0f,
		           Color{ accent.r, accent.g, accent.b, 0.96f * masterAlpha }, 9);

		const Color stBorderCol{ 1.0f, 1.0f, 1.0f, (235.0f / 255.0f) * masterAlpha };
		const float stBorderW = 2.2f * pxScale;
		drawGLLine(r, whiteTex, stTL, stTR, stBorderW, stBorderCol, 10);
		drawGLLine(r, whiteTex, stTR, stBR, stBorderW, stBorderCol, 10);
		drawGLLine(r, whiteTex, stBR, stBL, stBorderW, stBorderCol, 10);
		drawGLLine(r, whiteTex, stBL, stTL, stBorderW, stBorderCol, 10);

		const float accentLuma = 0.299f * accent.r + 0.587f * accent.g + 0.114f * accent.b;
		const Color lvlTextCol = (accentLuma > 0.72f)
			? Color{ 15.0f / 255.0f, 20.0f / 255.0f, 30.0f / 255.0f, masterAlpha }
			: Color{ 1.0f, 1.0f, 1.0f, masterAlpha };

		if (videoExport.hasIntroStampTextTex && videoExport.introStampTextTex.getID() != 0)
		{
			const float tw = static_cast<float>(videoExport.introStampTextTex.getWidth());
			const float th = static_cast<float>(videoExport.introStampTextTex.getHeight());
			const float drawW = tw * stampScale;
			const float drawH = th * stampScale;
			const float cx = stampBaseX + (stampW + stampSkew) * 0.5f;
			const float tx = cx - drawW * 0.5f;
			const float ty = centerY - drawH * 0.5f;
			if (accentLuma <= 0.72f)
			{
				r.drawRectangle({ tx + 2.0f * pxScale, ty + 2.0f * pxScale }, { drawW, drawH },
				                videoExport.introStampTextTex, 0.0f, tw, 0.0f, th,
				                Color{ 0.0f, 0.0f, 0.0f, (160.0f / 255.0f) * masterAlpha }, 11);
			}
			r.drawRectangle({ tx, ty }, { drawW, drawH }, videoExport.introStampTextTex,
			                0.0f, tw, 0.0f, th, lvlTextCol, 12);
		}

		// 6. Right Text Block (Song Title + Accent Bar + Additional User Text — all baked textures!)
		const float textSlideX = (1.0f - textEase) * (65.0f * pxScale) + eOut * (90.0f * pxScale);
		const float settledStampW = std::max(106.0f * pxScale, baseStampTextW + 26.0f * pxScale);
		const float textX = coverX + coverSz + 30.0f * pxScale + settledStampW + 14.0f * pxScale + 28.0f * pxScale + textSlideX;
		const float maxTextW = std::max(140.0f, (stage.stageMin.x + stage.stageW * 0.94f) - textX);

		const float titleW = videoExport.hasIntroTitleTex ? static_cast<float>(videoExport.introTitleTex.getWidth()) : (240.0f * pxScale);
		const float titleH = videoExport.hasIntroTitleTex ? static_cast<float>(videoExport.introTitleTex.getHeight()) : (52.0f * pxScale);
		const float titleBlockTop = (!videoExport.hasIntroExtraTex)
			? (centerY - (titleH + 16.0f * pxScale) * 0.5f)
			: (coverY + 8.0f * pxScale);

		if (videoExport.hasIntroTitleTex && videoExport.introTitleTex.getID() != 0)
		{
			r.drawRectangle({ textX + 2.5f * pxScale, titleBlockTop + 2.5f * pxScale }, { titleW, titleH },
			                videoExport.introTitleTex, 0.0f, titleW, 0.0f, titleH,
			                Color{ 0.0f, 0.0f, 0.0f, (190.0f / 255.0f) * masterAlpha }, 13);
			r.drawRectangle({ textX, titleBlockTop }, { titleW, titleH },
			                videoExport.introTitleTex, 0.0f, titleW, 0.0f, titleH,
			                Color{ 1.0f, 1.0f, 1.0f, masterAlpha }, 14);
		}

		const float barY = titleBlockTop + titleH + 8.0f * pxScale;
		const float barW = std::min(maxTextW, std::max(titleW, stage.stageW * 0.30f)) * textEase;
		r.drawRectangle({ textX, barY }, { barW, 3.5f * pxScale }, whiteTex, 0.0f, 1.0f, 0.0f, 1.0f,
		                Color{ accent.r, accent.g, accent.b, 0.95f * masterAlpha }, 15);

		if (videoExport.hasIntroExtraTex && videoExport.introExtraTex.getID() != 0)
		{
			const float exW = static_cast<float>(videoExport.introExtraTex.getWidth());
			const float exH = static_cast<float>(videoExport.introExtraTex.getHeight());
			const float exY = barY + 12.0f * pxScale;
			const float clipH = std::min(exH, std::max(0.0f, (bandBot - 6.0f * pxScale) - exY));
			if (clipH > 2.0f)
			{
				r.drawRectangle({ textX + 1.5f * pxScale, exY + 1.5f * pxScale }, { exW, clipH },
				                videoExport.introExtraTex, 0.0f, exW, 0.0f, clipH,
				                Color{ 0.0f, 0.0f, 0.0f, (175.0f / 255.0f) * masterAlpha }, 16);
				r.drawRectangle({ textX, exY }, { exW, clipH },
				                videoExport.introExtraTex, 0.0f, exW, 0.0f, clipH,
				                Color{ 232.0f / 255.0f, 240.0f / 255.0f, 252.0f / 255.0f, (240.0f / 255.0f) * masterAlpha }, 17);
			}
		}

		r.endBatch();

		if (prevBlend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
		if (prevSrgb) glEnable(GL_FRAMEBUFFER_SRGB); else glDisable(GL_FRAMEBUFFER_SRGB);
		if (prevDepth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
		if (prevScissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
		if (prevCull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
	}

	bool ScorePreviewWindow::startVideoExport(const ScoreContext& context, float totalDuration)
	{
		stopVideoExport(true);

		std::string ffmpegPath = findFFmpegExecutable();
		if (ffmpegPath.empty())
		{
			videoExport.finished = true;
			videoExport.succeeded = false;
			videoExport.statusMessage = "FFmpeg not found. Install FFmpeg (in PATH) or place ffmpeg.exe next to MikuMikuWorld.exe.";
			return false;
		}

		IO::FileDialog saveDlg("Export Preview Video", Application::windowState.windowHandle);
		std::string baseName = context.workingData.filename.empty()
			? "preview"
			: IO::File::getFilenameWithoutExtension(context.workingData.filename);
		saveDlg.inputFilename = baseName + ".mp4";
		saveDlg.defaultExtension = ".mp4";
		if (saveDlg.saveFile() != IO::FileDialogResult::OK || saveDlg.outputFilename.empty())
			return false;

		videoExport.outputPath = saveDlg.outputFilename;
		videoExport.width  = (videoExport.resolutionIndex == 1) ? 1920 : 1280;
		videoExport.height = (videoExport.resolutionIndex == 1) ? 1080 : 720;
		if (videoExport.fpsIndex == 0)
			videoExport.fps = 30;
		else if (videoExport.fpsIndex == 1)
			videoExport.fps = 60;
		else if (videoExport.fpsIndex == 2)
			videoExport.fps = 120;
		else
			videoExport.fps = std::clamp(videoExport.customFps, 1, 240);

		float startT = videoExport.useCustomRange ? std::clamp(videoExport.rangeStart, 0.0f, totalDuration) : 0.0f;
		float endT   = videoExport.useCustomRange ? std::clamp(videoExport.rangeEnd, startT + 0.1f, totalDuration) : totalDuration;
		videoExport.rangeStart = startT;
		videoExport.rangeEnd = endT;

		const float introDur = videoExport.includeIntroSlide ? std::clamp(videoExport.introDurationSec, 1.0f, 10.0f) : 0.0f;
		const float preDelay = videoExport.usePreStartDelay ? std::clamp(videoExport.preStartDelaySec, 0.0f, 15.0f) : 0.0f;
		videoExport.activeIntroDurSec = introDur;
		videoExport.effectiveLeadInSec = introDur + preDelay;
		videoExport.suppressBeforeTime = (videoExport.effectiveLeadInSec > 0.001f) ? startT : -1e9f;

		const float chartStartT = startT - videoExport.effectiveLeadInSec;
		const float totalVideoDur = std::max(0.1f, endT - chartStartT);
		videoExport.totalFrames = std::max(1, static_cast<int>(std::ceil(totalVideoDur * static_cast<float>(videoExport.fps))));
		videoExport.currentFrame = 0;

		// Prepare optional session-only Intro Cover + pure-OpenGL baked text textures (zero ImGui font atlas overhead at 1080p+)
		if (videoExport.includeIntroSlide)
		{
			if (!videoExport.introCoverPath.empty() && IO::File::exists(videoExport.introCoverPath))
			{
				videoExport.hasIntroCoverTex = loadImageFileToTexture(
					videoExport.introCoverPath, "export_intro_cover", 0.0f, 1024, videoExport.introCoverTex);
			}

			StageLayout introStage = computeStageLayout(
				ImVec2(0.0f, 0.0f),
				ImVec2(static_cast<float>(videoExport.width), static_cast<float>(videoExport.height)));
			const float introPxScale = introStage.stageH / 720.0f;
			const std::string titleStr = videoExport.introTitle.empty() ? std::string("Untitled Chart") : videoExport.introTitle;

			if (videoExport.introSlideType == decltype(videoExport.introSlideType)::EnsembleStars)
			{
				videoExport.hasIntroSpotlightTex = bakeEnstarsSpotlightTexture(
					videoExport.width, videoExport.height, videoExport.introSpotlightTex);

				const bool hasLevelBadge = (videoExport.introDifficultyTier != decltype(videoExport.introDifficultyTier)::None)
					|| !videoExport.introLevel.empty();
				if (hasLevelBadge)
				{
					const float pillH = static_cast<float>(videoExport.height) * 0.056f;
					videoExport.hasIntroPillTex = bakeEnstarsLevelPillTexture(
						videoExport.introLevel,
						videoExport.introLevelPlus,
						static_cast<int>(videoExport.introDifficultyTier),
						pillH,
						videoExport.introPillTex);
				}

				const int maxTextW = std::max(240, static_cast<int>(std::floor(static_cast<float>(videoExport.width) * 0.86f)));
				const int titlePx = std::max(24, static_cast<int>(std::round(static_cast<float>(videoExport.height) * 0.055f)));
				videoExport.hasIntroTitleTex = bakeTextToTexture(
					titleStr, titlePx, 700, maxTextW, false, true, "export_intro_title", videoExport.introTitleTex);

				if (!videoExport.introExtraText.empty())
				{
					const int extraPx = std::max(14, static_cast<int>(std::round(static_cast<float>(videoExport.height) * 0.032f)));
					videoExport.hasIntroExtraTex = bakeTextToTexture(
						videoExport.introExtraText, extraPx, 600, maxTextW, true, true, "export_intro_extra", videoExport.introExtraTex);
				}
			}
			else
			{
				videoExport.hasIntroStampTextTex = bakeIntroStampTextTexture(
					videoExport.introLevel, introPxScale, videoExport.introStampTextTex);

				const float coverSz = introStage.stageH * 0.29f;
				const float coverX = introStage.stageMin.x + introStage.stageW * 0.115f;
				const float stampTexW = videoExport.hasIntroStampTextTex
					? static_cast<float>(videoExport.introStampTextTex.getWidth())
					: (80.0f * introPxScale);
				const float settledStampW = std::max(106.0f * introPxScale, stampTexW + 26.0f * introPxScale);
				const float textX = coverX + coverSz + 30.0f * introPxScale + settledStampW + 14.0f * introPxScale + 28.0f * introPxScale;
				const int maxTextW = std::max(140, static_cast<int>(std::floor((introStage.stageMin.x + introStage.stageW * 0.94f) - textX)));

				const int titlePx = std::max(24, static_cast<int>(std::round(48.0f * introPxScale)));
				videoExport.hasIntroTitleTex = bakeTextToTexture(
					titleStr, titlePx, 700, maxTextW, false, false, "export_intro_title", videoExport.introTitleTex);

				if (!videoExport.introExtraText.empty())
				{
					const int extraPx = std::max(14, static_cast<int>(std::round(24.0f * introPxScale)));
					videoExport.hasIntroExtraTex = bakeTextToTexture(
						videoExport.introExtraText, extraPx, 600, maxTextW, true, false, "export_intro_extra", videoExport.introExtraTex);
				}
			}
		}

		// Prepare optional session-only Custom Export Background (Image OR Video!)
		videoExport.usingVideoBg = false;
		if (videoExport.useCustomExportBg && !videoExport.customExportBgPath.empty() && IO::File::exists(videoExport.customExportBgPath))
		{
			if (isVideoFileExtension(videoExport.customExportBgPath))
			{
				videoExport.usingVideoBg = true;
			}
			else
			{
				videoExport.hasExportBgTex = loadImageFileToTexture(
					videoExport.customExportBgPath, "export_custom_bg", videoExport.customExportBgBlur, videoExport.width, videoExport.exportBgTex);
			}
		}

		// Mix music (with pre-start fade-in if preDelay > 0) + chart note/hold SFX into exact-duration WAV
		const bool hasMusicLoaded = context.audio.musicBuffer.isValid();
		const bool wantMusic = videoExport.includeAudio && hasMusicLoaded;
		const bool wantSfx = videoExport.includeSfx;
		bool useMixedAudio = false;
		videoExport.tempAudioPath.clear();
		videoExport.tempLogPath.clear();

		std::string tempBase;
		try
		{
			auto tmpDir = std::filesystem::temp_directory_path();
			std::string stamp = std::to_string(static_cast<long long>(ImGui::GetTime() * 1000.0));
			tempBase = IO::wideStringToMb((tmpDir / (L"mmw4a_export_" + IO::mbToWideStr(stamp))).wstring());
		}
		catch (...)
		{
			tempBase = videoExport.outputPath + ".tmp";
		}

		const float activeGlobalFadeOut = videoExport.useGlobalFadeOut
			? std::min(totalVideoDur, std::clamp(videoExport.globalFadeOutSec, 0.1f, 30.0f))
			: 0.0f;

		if (wantMusic || wantSfx)
		{
			videoExport.tempAudioPath = tempBase + ".wav";
			// During pre-start delay [startT - preDelay, startT), music fades in 0% -> 100%; before that (during intro slide), music is silent
			const float fadeStartChartT = startT - preDelay;
			const float fadeEndChartT = startT;
			useMixedAudio = buildMixedExportAudioWav(
				context, chartStartT, endT, videoExport.suppressBeforeTime,
				fadeStartChartT, fadeEndChartT, wantMusic, wantSfx, videoExport.tempAudioPath,
				activeGlobalFadeOut);
			if (!useMixedAudio)
			{
				videoExport.tempAudioPath.clear();
			}
		}
		videoExport.tempLogPath = tempBase + ".log";

		std::ostringstream cmd;
		cmd << std::fixed << std::setprecision(4);
		const char* rawPixFmt = videoExport.usingVideoBg ? "rgba" : "rgb24";
		cmd << "\"" << ffmpegPath << "\" -y -loglevel error"
		    << " -f rawvideo -pix_fmt " << rawPixFmt << " -s " << videoExport.width << "x" << videoExport.height
		    << " -r " << videoExport.fps << " -i pipe:0";

		// Compute effective background video start position at frame 0 (negative = delay with black frames, positive = seek)
		const double rangeStartForVideo = (videoExport.useCustomRange && videoExport.applyCustomRangeToVideo)
			? static_cast<double>(startT) : 0.0;
		const double musicOffsetForVideo = videoExport.syncVideoWithMusicOffset
			? (static_cast<double>(context.workingData.musicOffset) / 1000.0) : 0.0;
		const double vidStartPos = rangeStartForVideo
			- static_cast<double>(videoExport.effectiveLeadInSec)
			- musicOffsetForVideo
			+ static_cast<double>(videoExport.customExportBgVideoOffset);
		const int vidPadFrames = (vidStartPos < -0.0005)
			? std::max(0, static_cast<int>(std::llround((-vidStartPos) * static_cast<double>(videoExport.fps))))
			: 0;
		const double actualVidDelaySec = static_cast<double>(vidPadFrames) / static_cast<double>(videoExport.fps);

		int audioInputIdx = 1;
		if (videoExport.usingVideoBg)
		{
			cmd << " -stream_loop -1";
			if (vidStartPos > 0.0005)
				cmd << " -ss " << vidStartPos;
			cmd << " -i \"" << videoExport.customExportBgPath << "\"";
			audioInputIdx = 2;
		}

		if (useMixedAudio)
		{
			cmd << " -i \"" << videoExport.tempAudioPath << "\"";
		}

		if (videoExport.usingVideoBg)
		{
			// Cover-fit background video + optional blur + optional RGBA mask + optional delay (tpad) + optional fade-in/out,
			// then composite premultiplied RGBA stage overlay.
			// IMPORTANT: setpts=PTS-STARTPTS must NEVER follow fps=<fps> because setpts clears frame_rate to 0/1,
			// which causes tpad to compute 0 padded frames and 0 frame duration!
			// Place setpts BEFORE fps (only when not using -ss) so fps sets a valid frame_rate & time_base for tpad.
			cmd << " -filter_complex \"[1:v]scale=" << videoExport.width << ":" << videoExport.height
			    << ":force_original_aspect_ratio=increase,crop=" << videoExport.width << ":" << videoExport.height;
			if (vidStartPos <= 0.0005)
			{
				cmd << ",setpts=PTS-STARTPTS";
			}
			cmd << ",fps=" << videoExport.fps;

			if (videoExport.customExportBgBlur > 0.01f)
			{
				int blurRad = std::clamp(static_cast<int>(std::round(videoExport.customExportBgBlur * 28.0f)), 1, 28);
				cmd << ",boxblur=" << blurRad << ":2";
			}
			if (videoExport.customExportBgMask.a > 0.005f)
			{
				int mr = std::clamp(static_cast<int>(std::round(videoExport.customExportBgMask.r * 255.0f)), 0, 255);
				int mg = std::clamp(static_cast<int>(std::round(videoExport.customExportBgMask.g * 255.0f)), 0, 255);
				int mb = std::clamp(static_cast<int>(std::round(videoExport.customExportBgMask.b * 255.0f)), 0, 255);
				char hexBuf[16];
				std::snprintf(hexBuf, sizeof(hexBuf), "0x%02X%02X%02X", mr, mg, mb);
				cmd << ",drawbox=x=0:y=0:w=" << videoExport.width << ":h=" << videoExport.height
				    << ":color=" << hexBuf << "@" << std::clamp(videoExport.customExportBgMask.a, 0.0f, 1.0f) << ":t=fill";
			}
			if (vidPadFrames > 0)
			{
				cmd << ",tpad=start=" << vidPadFrames << ":start_mode=add:color=black";
			}
			if (videoExport.customExportBgFadeIn > 0.0005f)
			{
				cmd << ",fade=t=in:st=" << actualVidDelaySec << ":d=" << videoExport.customExportBgFadeIn << ":color=black";
			}
			if (videoExport.customExportBgFadeOut > 0.0005f)
			{
				const double fadeOutStart = std::max(actualVidDelaySec, static_cast<double>(totalVideoDur) - static_cast<double>(videoExport.customExportBgFadeOut));
				cmd << ",fade=t=out:st=" << fadeOutStart << ":d=" << videoExport.customExportBgFadeOut << ":color=black";
			}
			const double globalFadeStart = std::max(0.0, static_cast<double>(totalVideoDur) - static_cast<double>(activeGlobalFadeOut));
			cmd << "[bg];[0:v]vflip[fg];[bg][fg]overlay=0:0:shortest=1:alpha=premultiplied";
			if (activeGlobalFadeOut > 0.0005f)
			{
				cmd << ",fade=t=out:st=" << globalFadeStart << ":d=" << activeGlobalFadeOut << ":color=black";
			}
			cmd << ",format=yuv420p[outv]\""
			    << " -map \"[outv]\"";
		}
		else
		{
			if (activeGlobalFadeOut > 0.0005f)
			{
				const double globalFadeStart = std::max(0.0, static_cast<double>(totalVideoDur) - static_cast<double>(activeGlobalFadeOut));
				cmd << " -vf \"vflip,fade=t=out:st=" << globalFadeStart << ":d=" << activeGlobalFadeOut << ":color=black\" -map 0:v:0";
			}
			else
			{
				cmd << " -vf vflip -map 0:v:0";
			}
		}

		if (useMixedAudio)
		{
			cmd << " -map " << audioInputIdx << ":a:0 -c:a aac -b:a 192k";
		}
		if (videoExport.codecIndex == 1)
		{
			cmd << " -c:v libx265 -preset fast -crf 20 -x265-params log-level=error -pix_fmt yuv420p -tag:v hvc1 -movflags +faststart"
			    << " \"" << videoExport.outputPath << "\"";
		}
		else
		{
			cmd << " -c:v libx264 -preset fast -crf 18 -pix_fmt yuv420p -movflags +faststart"
			    << " \"" << videoExport.outputPath << "\"";
		}

#ifdef _WIN32
		SECURITY_ATTRIBUTES sa{};
		sa.nLength = sizeof(sa);
		sa.bInheritHandle = TRUE;
		sa.lpSecurityDescriptor = nullptr;

		HANDLE hReadPipe = nullptr;
		HANDLE hWritePipe = nullptr;
		if (!CreatePipe(&hReadPipe, &hWritePipe, &sa, 16 * 1024 * 1024))
		{
			videoExport.finished = true;
			videoExport.succeeded = false;
			videoExport.statusMessage = "Failed to create pipe for FFmpeg.";
			return false;
		}
		SetHandleInformation(hWritePipe, HANDLE_FLAG_INHERIT, 0);

		HANDLE hNul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE | FILE_SHARE_READ, &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		HANDLE hErrLog = CreateFileW(IO::mbToWideStr(videoExport.tempLogPath).c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (hErrLog == INVALID_HANDLE_VALUE)
			hErrLog = hNul;

		STARTUPINFOW si{};
		si.cb = sizeof(si);
		si.dwFlags = STARTF_USESTDHANDLES;
		si.hStdInput = hReadPipe;
		si.hStdOutput = hNul;
		si.hStdError = hErrLog;

		PROCESS_INFORMATION pi{};
		std::wstring wCmd = IO::mbToWideStr(cmd.str());
		std::vector<wchar_t> cmdBuf(wCmd.begin(), wCmd.end());
		cmdBuf.push_back(L'\0');

		BOOL ok = CreateProcessW(
			nullptr,
			cmdBuf.data(),
			nullptr,
			nullptr,
			TRUE,
			CREATE_NO_WINDOW,
			nullptr,
			nullptr,
			&si,
			&pi
		);

		CloseHandle(hReadPipe);
		if (hErrLog != INVALID_HANDLE_VALUE && hErrLog != hNul)
			CloseHandle(hErrLog);
		if (hNul != INVALID_HANDLE_VALUE)
			CloseHandle(hNul);

		if (!ok)
		{
			CloseHandle(hWritePipe);
			videoExport.finished = true;
			videoExport.succeeded = false;
			videoExport.statusMessage = "Failed to launch FFmpeg process.";
			return false;
		}

		CloseHandle(pi.hThread);
		videoExport.pipeWriteHandle = hWritePipe;
		videoExport.processHandle = pi.hProcess;
#else
		FILE* pipe = popen(cmd.str().c_str(), "w");
		if (!pipe)
		{
			videoExport.finished = true;
			videoExport.succeeded = false;
			videoExport.statusMessage = "Failed to launch FFmpeg process.";
			return false;
		}
		videoExport.pipeWriteHandle = pipe;
#endif

		videoExport.groupCache.clear();
		videoExport.exportFBO = std::make_unique<Framebuffer>(
			static_cast<unsigned int>(videoExport.width),
			static_cast<unsigned int>(videoExport.height));
		const size_t bytesPerPixel = videoExport.usingVideoBg ? 4 : 3;
		videoExport.frameBuffer.resize(static_cast<size_t>(videoExport.width) * static_cast<size_t>(videoExport.height) * bytesPerPixel);
		videoExport.active = true;
		videoExport.finished = false;
		videoExport.succeeded = false;
		videoExport.statusMessage = "Rendering preview video...";
		videoExport.startWallTime = ImGui::GetTime();
		return true;
	}

	void ScorePreviewWindow::stepVideoExport(const Score& score, std::unique_ptr<Renderer>& renderer)
	{
		if (!videoExport.active || !videoExport.exportFBO)
			return;

		// Render a bounded batch per UI tick (~30ms) so the window stays responsive even at 1080p 120 FPS
		const double batchStart = ImGui::GetTime();
		const int maxFramesPerTick = (videoExport.width >= 1920) ? 2 : 4;
		int framesThisTick = 0;

		GLint prevFbo = 0;
		GLint prevVp[4] = { 0, 0, 0, 0 };
		GLint prevScissorBox[4] = { 0, 0, 0, 0 };
		GLint prevPackAlign = 4;
		GLint prevActiveTex = GL_TEXTURE0;
		GLint prevTex2D = 0;
		GLint prevProgram = 0;
		GLint prevVao = 0;
		GLint prevArrayBuf = 0;
		GLint prevElemBuf = 0;
		GLboolean prevScissor = glIsEnabled(GL_SCISSOR_TEST);
		glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
		glGetIntegerv(GL_VIEWPORT, prevVp);
		glGetIntegerv(GL_SCISSOR_BOX, prevScissorBox);
		glGetIntegerv(GL_PACK_ALIGNMENT, &prevPackAlign);
		glGetIntegerv(GL_ACTIVE_TEXTURE, &prevActiveTex);
		glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex2D);
		glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
		glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prevVao);
		glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prevArrayBuf);
		glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &prevElemBuf);

		ImDrawList exportDl(ImGui::GetDrawListSharedData());

		StageRenderOptions stageOpts{};
		stageOpts.transparentBg = videoExport.usingVideoBg;
		stageOpts.useOverrideBg = (!videoExport.usingVideoBg && videoExport.useCustomExportBg && videoExport.hasExportBgTex);
		stageOpts.overrideBgTex = stageOpts.useOverrideBg ? &videoExport.exportBgTex : nullptr;
		stageOpts.overrideMask = videoExport.customExportBgMask;
		stageOpts.suppressNotesBeforeTime = videoExport.suppressBeforeTime;
		stageOpts.showWaypointTitles = videoExport.includeWaypointTitles;

		while (videoExport.active && videoExport.currentFrame < videoExport.totalFrames && framesThisTick < maxFramesPerTick)
		{
			const float videoTime = static_cast<float>(videoExport.currentFrame) / static_cast<float>(videoExport.fps);
			const float chartTime = (videoExport.rangeStart - videoExport.effectiveLeadInSec) + videoTime;
			const ImVec2 exportAvail(static_cast<float>(videoExport.width), static_cast<float>(videoExport.height));

			exportDl._ResetForNewFrame();
			// ImGui 1.92+: use Fonts->TexRef (NOT TexID) and attach PlatformIO.Textures so dynamically baked font sizes upload safely!
			exportDl.PushTexture(ImGui::GetIO().Fonts->TexRef);
			exportDl.PushClipRect(ImVec2(0.0f, 0.0f), exportAvail);

			renderStage(
				&exportDl,
				score,
				chartTime,
				ImVec2(0.0f, 0.0f),
				exportAvail,
				renderer,
				exportConnectorFBOs,
				&videoExport.groupCache,
				&stageOpts
			);

			// Upload any newly created/updated ImGui font atlas textures before rendering exportDl,
			// while deferring WantDestroy to the main ImGui::Render() pass so neither exportDl nor the
			// open main UI frame ever dereferences a prematurely destroyed ImTextureData (TexID == 0).
			ImTextureRef currentFontTexRef = ImGui::GetIO().Fonts->TexRef;
			for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
			{
				if (tex && (tex->Status == ImTextureStatus_WantCreate || tex->Status == ImTextureStatus_WantUpdates))
				{
					ImGui_ImplOpenGL3_UpdateTexture(tex);
				}
			}
			// Standalone exportDl is not tracked by ImGui's viewport drawlist list, so if ImFontAtlas grew
			// mid-frame during renderStage(), rebind any font-atlas DrawCmds to the current live TexRef.
			if (currentFontTexRef._TexData != nullptr)
			{
				for (ImDrawCmd& cmd : exportDl.CmdBuffer)
				{
					if (cmd.TexRef._TexData != nullptr)
					{
						cmd.TexRef = currentFontTexRef;
					}
				}
			}

			ImDrawData drawData{};
			drawData.Valid = true;
			drawData.DisplayPos = ImVec2(0.0f, 0.0f);
			drawData.DisplaySize = exportAvail;
			drawData.FramebufferScale = ImVec2(1.0f, 1.0f);
			drawData.Textures = nullptr; // Handled manually above (WantCreate/WantUpdates only)
			drawData.AddDrawList(&exportDl);

			videoExport.exportFBO->bind();
			glDisable(GL_SCISSOR_TEST);
			glClearColor(0.0f, 0.0f, 0.0f, videoExport.usingVideoBg ? 0.0f : 1.0f);
			glClear(GL_COLOR_BUFFER_BIT);

			if (drawData.CmdListsCount > 0)
			{
				ImGui_ImplOpenGL3_RenderDrawData(&drawData);
			}

			// Render Intro Slide directly via OpenGL (bypasses Dear ImGui completely — safe at 1080p/4K/120+ FPS)
			if (videoExport.activeIntroDurSec > 0.05f && videoTime < videoExport.activeIntroDurSec)
			{
				videoExport.exportFBO->bind();
				renderIntroSlideGL(renderer, videoTime, videoExport.activeIntroDurSec,
				                   static_cast<float>(videoExport.width), static_cast<float>(videoExport.height));
			}

			videoExport.exportFBO->bind();
			glPixelStorei(GL_PACK_ALIGNMENT, 1);
			glReadPixels(0, 0, videoExport.width, videoExport.height,
			             videoExport.usingVideoBg ? GL_RGBA : GL_RGB,
			             GL_UNSIGNED_BYTE, videoExport.frameBuffer.data());

			// Write raw frame to FFmpeg stdin
			bool writeOk = false;
#ifdef _WIN32
			HANDLE hWrite = static_cast<HANDLE>(videoExport.pipeWriteHandle);
			HANDLE hProc = static_cast<HANDLE>(videoExport.processHandle);
			const uint8_t* ptr = videoExport.frameBuffer.data();
			size_t remaining = videoExport.frameBuffer.size();
			writeOk = (hWrite != nullptr) && (hProc == nullptr || WaitForSingleObject(hProc, 0) != WAIT_OBJECT_0);
			while (writeOk && remaining > 0)
			{
				DWORD written = 0;
				DWORD chunk = static_cast<DWORD>(std::min<size_t>(remaining, 1024 * 1024));
				if (!WriteFile(hWrite, ptr, chunk, &written, nullptr) || written == 0)
				{
					writeOk = false;
					break;
				}
				ptr += written;
				remaining -= written;
			}
#else
			FILE* pipe = static_cast<FILE*>(videoExport.pipeWriteHandle);
			writeOk = (fwrite(videoExport.frameBuffer.data(), 1, videoExport.frameBuffer.size(), pipe) == videoExport.frameBuffer.size());
#endif

			if (!writeOk)
			{
				std::string errMsg = "FFmpeg pipe closed unexpectedly during export.";
				stopVideoExport(true);
				videoExport.finished = true;
				videoExport.succeeded = false;
				if (videoExport.statusMessage == "Export cancelled.")
					videoExport.statusMessage = errMsg;
				break;
			}

			++videoExport.currentFrame;
			++framesThisTick;

			if (ImGui::GetTime() - batchStart > 0.030)
				break;
		}

		glPixelStorei(GL_PACK_ALIGNMENT, prevPackAlign);
		glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
		glViewport(prevVp[0], prevVp[1], prevVp[2], prevVp[3]);
		glScissor(prevScissorBox[0], prevScissorBox[1], prevScissorBox[2], prevScissorBox[3]);
		if (prevScissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
		glUseProgram(static_cast<GLuint>(prevProgram));
		glBindVertexArray(static_cast<GLuint>(prevVao));
		glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(prevArrayBuf));
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLuint>(prevElemBuf));
		glActiveTexture(static_cast<GLenum>(prevActiveTex));
		glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prevTex2D));

		if (videoExport.active && videoExport.currentFrame >= videoExport.totalFrames)
		{
			stopVideoExport(false);
		}
	}

	void ScorePreviewWindow::stopVideoExport(bool cancelled)
	{
		bool wasActive = videoExport.active;
		videoExport.active = false;
		videoExport.groupCache.clear();
		videoExport.exportFBO.reset();
		videoExport.frameBuffer.clear();
		if (videoExport.hasExportBgTex)
		{
			videoExport.exportBgTex.dispose();
			videoExport.hasExportBgTex = false;
		}
		if (videoExport.hasIntroCoverTex)
		{
			videoExport.introCoverTex.dispose();
			videoExport.hasIntroCoverTex = false;
		}
		if (videoExport.hasIntroStampTextTex)
		{
			videoExport.introStampTextTex.dispose();
			videoExport.hasIntroStampTextTex = false;
		}
		if (videoExport.hasIntroTitleTex)
		{
			videoExport.introTitleTex.dispose();
			videoExport.hasIntroTitleTex = false;
		}
		if (videoExport.hasIntroExtraTex)
		{
			videoExport.introExtraTex.dispose();
			videoExport.hasIntroExtraTex = false;
		}
		if (videoExport.hasIntroSpotlightTex)
		{
			videoExport.introSpotlightTex.dispose();
			videoExport.hasIntroSpotlightTex = false;
		}
		if (videoExport.hasIntroPillTex)
		{
			videoExport.introPillTex.dispose();
			videoExport.hasIntroPillTex = false;
		}

#ifdef _WIN32
		if (videoExport.pipeWriteHandle)
		{
			CloseHandle(static_cast<HANDLE>(videoExport.pipeWriteHandle));
			videoExport.pipeWriteHandle = nullptr;
		}
		if (videoExport.processHandle)
		{
			HANDLE hProc = static_cast<HANDLE>(videoExport.processHandle);
			if (cancelled)
			{
				if (WaitForSingleObject(hProc, 2000) == WAIT_TIMEOUT)
					TerminateProcess(hProc, 1);
			}
			else
			{
				WaitForSingleObject(hProc, 60000);
			}
			DWORD exitCode = 0;
			GetExitCodeProcess(hProc, &exitCode);
			CloseHandle(hProc);
			videoExport.processHandle = nullptr;

			std::string ffmpegErr;
			if (!videoExport.tempLogPath.empty())
			{
				try
				{
					std::ifstream ifs(std::filesystem::path(IO::mbToWideStr(videoExport.tempLogPath)));
					if (ifs.is_open())
					{
						std::ostringstream ss;
						ss << ifs.rdbuf();
						ffmpegErr = ss.str();
						while (!ffmpegErr.empty() && (ffmpegErr.back() == '\n' || ffmpegErr.back() == '\r' || ffmpegErr.back() == ' '))
							ffmpegErr.pop_back();
					}
				}
				catch (...) {}
			}

			if (wasActive)
			{
				videoExport.finished = true;
				if (cancelled)
				{
					videoExport.succeeded = false;
					videoExport.statusMessage = ffmpegErr.empty() ? "Export cancelled." : ("Export failed: " + ffmpegErr);
					if (!videoExport.outputPath.empty())
					{
						try { std::filesystem::remove(IO::mbToWideStr(videoExport.outputPath)); } catch (...) {}
					}
				}
				else if (exitCode == 0)
				{
					videoExport.succeeded = true;
					videoExport.statusMessage = "Export complete: " + videoExport.outputPath;
				}
				else
				{
					videoExport.succeeded = false;
					videoExport.statusMessage = ffmpegErr.empty()
						? ("FFmpeg exited with code " + std::to_string(exitCode) + ".")
						: ("FFmpeg error: " + ffmpegErr);
				}
			}
		}
#else
		if (videoExport.pipeWriteHandle)
		{
			int rc = pclose(static_cast<FILE*>(videoExport.pipeWriteHandle));
			videoExport.pipeWriteHandle = nullptr;
			if (wasActive)
			{
				videoExport.finished = true;
				videoExport.succeeded = (!cancelled && rc == 0);
				videoExport.statusMessage = cancelled ? "Export cancelled." : (rc == 0 ? ("Export complete: " + videoExport.outputPath) : "FFmpeg failed.");
			}
		}
#endif

		if (!videoExport.tempAudioPath.empty())
		{
			try { std::filesystem::remove(IO::mbToWideStr(videoExport.tempAudioPath)); } catch (...) {}
			videoExport.tempAudioPath.clear();
		}
		if (!videoExport.tempLogPath.empty())
		{
			try { std::filesystem::remove(IO::mbToWideStr(videoExport.tempLogPath)); } catch (...) {}
			videoExport.tempLogPath.clear();
		}
	}

	void ScorePreviewWindow::drawExportVideoModal(ScoreContext& context, float currentTime, float totalDuration)
	{
		if (videoExport.openModal)
		{
			ImGui::OpenPopup("Export Preview Video###preview_export_modal");
			videoExport.openModal = false;
			if (!videoExport.active)
			{
				videoExport.finished = false;
				videoExport.statusMessage.clear();
				if (videoExport.rangeEnd <= videoExport.rangeStart || videoExport.rangeEnd > totalDuration)
				{
					videoExport.rangeStart = 0.0f;
					videoExport.rangeEnd = totalDuration;
				}
				if (context.workingData.filename != videoExport.introChartFilename)
				{
					videoExport.introChartFilename = context.workingData.filename;
					videoExport.introTitleInitialized = false;
					videoExport.introLevelInitialized = false;
				}
				if (!videoExport.introTitleInitialized)
				{
					videoExport.introTitle = context.workingData.filename.empty()
						? std::string()
						: IO::File::getFilenameWithoutExtension(context.workingData.filename);
					videoExport.introTitleInitialized = true;
				}
				if (!videoExport.introLevelInitialized)
				{
					float avgDiff = context.scoreStats.avg_diff;
					if (avgDiff <= 0.0f && !context.score.notes.empty())
					{
						ScoreStats freshStats;
						freshStats.calculateStats(context.score, 0);
						avgDiff = freshStats.avg_diff;
					}
					const int roundedLevel = std::max(1, static_cast<int>(std::lround(avgDiff)));
					videoExport.introLevel = std::to_string(roundedLevel);
					videoExport.introLevelInitialized = true;
				}
				if (!videoExport.customBgDefaultsSynced)
				{
					videoExport.customExportBgBlur = config.previewBackgroundBlur;
					videoExport.customExportBgMask = config.previewBackgroundMask;
					videoExport.customBgDefaultsSynced = true;
				}
			}
		}

		// Pin modal to main viewport with fixed 2-column layout so all fields are visible from open (greyed out when disabled)
		// and the popup stays cleanly centered without growing off-screen as checkboxes are toggled.
		const ImGuiViewport* mainVp = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(mainVp->GetWorkCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		const float modalW = videoExport.active ? 520.0f : std::min(920.0f, mainVp->WorkSize.x * 0.92f);
		ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, std::max(440.0f, mainVp->WorkSize.y * 0.90f)));
		ImGui::SetNextWindowViewport(mainVp->ID);

		if (ImGui::BeginPopupModal("Export Preview Video###preview_export_modal", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize))
		{
			if (videoExport.active)
			{
				float pct = (videoExport.totalFrames > 0)
					? static_cast<float>(videoExport.currentFrame) / static_cast<float>(videoExport.totalFrames)
					: 0.0f;
				double elapsed = std::max(0.01, ImGui::GetTime() - videoExport.startWallTime);
				double eta = (pct > 0.005f) ? (elapsed * (1.0 - pct) / pct) : 0.0;

				const char* codecLabel = (videoExport.codecIndex == 1) ? "H.265" : "H.264";
				ImGui::Text("Rendering %dx%d @ %d FPS (%s)...", videoExport.width, videoExport.height, videoExport.fps, codecLabel);
				char overlay[96];
				std::snprintf(overlay, sizeof(overlay), "Frame %d / %d (%.1f%%)",
				              videoExport.currentFrame, videoExport.totalFrames, pct * 100.0f);
				ImGui::ProgressBar(pct, ImVec2(-1.0f, 0.0f), overlay);
				ImGui::Text("Elapsed: %.1fs   ETA: %.1fs", elapsed, eta);
				ImGui::Spacing();
				if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)))
				{
					stopVideoExport(true);
				}
			}
			else
			{
				if (ImGui::BeginTable("##export_layout_table", 2, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp))
				{
					ImGui::TableSetupColumn("Left", ImGuiTableColumnFlags_WidthStretch, 0.44f);
					ImGui::TableSetupColumn("Right", ImGuiTableColumnFlags_WidthStretch, 0.56f);
					ImGui::TableNextRow();

					// ==================== LEFT COLUMN: Video/Audio/Timing ====================
					ImGui::TableSetColumnIndex(0);

					ImGui::TextUnformatted("Resolution");
					ImGui::RadioButton("1280 x 720 (720p)", &videoExport.resolutionIndex, 0);
					ImGui::SameLine(0.0f, 14.0f);
					ImGui::RadioButton("1920 x 1080 (1080p)", &videoExport.resolutionIndex, 1);

					ImGui::Spacing();
					ImGui::TextUnformatted("Frame Rate");
					ImGui::RadioButton("30", &videoExport.fpsIndex, 0);
					ImGui::SameLine(0.0f, 12.0f);
					ImGui::RadioButton("60", &videoExport.fpsIndex, 1);
					ImGui::SameLine(0.0f, 12.0f);
					ImGui::RadioButton("120", &videoExport.fpsIndex, 2);
					ImGui::SameLine(0.0f, 12.0f);
					ImGui::RadioButton("Custom", &videoExport.fpsIndex, 3);

					ImGui::BeginDisabled(videoExport.fpsIndex != 3);
					ImGui::SetNextItemWidth(130.0f);
					ImGui::InputInt("Custom FPS (1-240)", &videoExport.customFps, 1, 10);
					videoExport.customFps = std::clamp(videoExport.customFps, 1, 240);
					ImGui::EndDisabled();

					ImGui::Spacing();
					ImGui::TextUnformatted("Video Codec");
					ImGui::RadioButton("H.264 (MP4)", &videoExport.codecIndex, 0);
					ImGui::SameLine(0.0f, 14.0f);
					ImGui::RadioButton("H.265 / HEVC (MP4)", &videoExport.codecIndex, 1);

					ImGui::Spacing();
					ImGui::Separator();
					ImGui::Spacing();

					bool hasAudio = context.audio.musicBuffer.isValid();
					ImGui::BeginDisabled(!hasAudio);
					ImGui::Checkbox("Include Music Audio", &videoExport.includeAudio);
					ImGui::EndDisabled();
					if (!hasAudio)
					{
						ImGui::SameLine();
						ImGui::TextDisabled("(No music)");
					}
					ImGui::Checkbox("Include Sound Effects", &videoExport.includeSfx);

					ImGui::Spacing();
					ImGui::Separator();
					ImGui::Spacing();

					// Pre-Start Delay (always visible, greyed out when unchecked)
					ImGui::Checkbox("Pre-Start Delay", &videoExport.usePreStartDelay);
					ImGui::BeginDisabled(!videoExport.usePreStartDelay);
					ImGui::Indent(16.0f);
					ImGui::SetNextItemWidth(135.0f);
					ImGui::InputFloat("Delay (s)", &videoExport.preStartDelaySec, 0.1f, 1.0f, "%.3f");
					videoExport.preStartDelaySec = std::clamp(videoExport.preStartDelaySec, 0.0f, 15.0f);
					ImGui::TextDisabled("Hides early notes/SFX and fades music in.");
					ImGui::Unindent(16.0f);
					ImGui::EndDisabled();

					ImGui::Spacing();
					ImGui::Separator();
					ImGui::Spacing();

					// Custom Time Range (always visible, greyed out when unchecked)
					ImGui::Checkbox("Custom Time Range", &videoExport.useCustomRange);
					ImGui::BeginDisabled(!videoExport.useCustomRange);
					ImGui::SameLine(0.0f, 12.0f);
					ImGui::Checkbox("Also applies to video", &videoExport.applyCustomRangeToVideo);
					ImGui::Indent(16.0f);
					ImGui::SetNextItemWidth(125.0f);
					ImGui::InputFloat("Start (s)", &videoExport.rangeStart, 0.5f, 5.0f, "%.3f");
					ImGui::SameLine();
					if (ImGui::Button("Use Current##start"))
						videoExport.rangeStart = currentTime;

					ImGui::SetNextItemWidth(125.0f);
					ImGui::InputFloat("End (s)", &videoExport.rangeEnd, 0.5f, 5.0f, "%.3f");
					ImGui::SameLine();
					if (ImGui::Button("Use Current##end"))
						videoExport.rangeEnd = currentTime;

					videoExport.rangeStart = std::clamp(videoExport.rangeStart, 0.0f, totalDuration);
					videoExport.rangeEnd = std::clamp(videoExport.rangeEnd, videoExport.rangeStart + 0.1f, totalDuration);
					ImGui::Unindent(16.0f);
					ImGui::EndDisabled();

					ImGui::Spacing();
					ImGui::Separator();
					ImGui::Spacing();

					// Global Fade Out (fades entire composited video to black + overall audio to 0%)
					ImGui::Checkbox("Global Fade Out", &videoExport.useGlobalFadeOut);
					ImGui::BeginDisabled(!videoExport.useGlobalFadeOut);
					ImGui::Indent(16.0f);
					ImGui::SetNextItemWidth(125.0f);
					ImGui::InputFloat("Duration (s)##global_fade_out", &videoExport.globalFadeOutSec, 0.25f, 1.0f, "%.3f");
					videoExport.globalFadeOutSec = std::clamp(videoExport.globalFadeOutSec, 0.1f, 30.0f);
					ImGui::TextDisabled("Fades full video to black & overall audio to 0%%");
					ImGui::Unindent(16.0f);
					ImGui::EndDisabled();

					// ==================== RIGHT COLUMN: Intro Slide & Background ====================
					ImGui::TableSetColumnIndex(1);

					// Waypoint Titles (disabled by default for clean social-media exports)
					ImGui::Checkbox("Include Waypoint Titles", &videoExport.includeWaypointTitles);

					// Intro Slide (always visible, greyed out when unchecked)
					ImGui::Checkbox("Include Intro Slide", &videoExport.includeIntroSlide);
					ImGui::BeginDisabled(!videoExport.includeIntroSlide);
					ImGui::Indent(16.0f);

					{
						const char* introTypeItems[] = { "Classic", "Ensemble Stars" };
						int curType = static_cast<int>(videoExport.introSlideType);
						ImGui::SetNextItemWidth(155.0f);
						if (ImGui::Combo("Intro Type##intro_type", &curType, introTypeItems, IM_ARRAYSIZE(introTypeItems)))
							videoExport.introSlideType = static_cast<decltype(videoExport.introSlideType)>(curType);

						const bool isEnstars = (videoExport.introSlideType == decltype(videoExport.introSlideType)::EnsembleStars);
						ImGui::SameLine(0.0f, 12.0f);
						ImGui::BeginDisabled(!isEnstars);
						const char* tierItems[] = { "None", "Easy", "Normal", "Hard", "Expert", "Special" };
						int curTier = static_cast<int>(videoExport.introDifficultyTier);
						ImGui::SetNextItemWidth(105.0f);
						if (ImGui::Combo("Tier##intro_tier", &curTier, tierItems, IM_ARRAYSIZE(tierItems)))
							videoExport.introDifficultyTier = static_cast<decltype(videoExport.introDifficultyTier)>(curTier);
						ImGui::EndDisabled();
					}

					ImGui::SetNextItemWidth(275.0f);
					ImGui::InputText("##intro_cover_path", &videoExport.introCoverPath, ImGuiInputTextFlags_ReadOnly);
					ImGui::SameLine();
					if (ImGui::Button("Browse##intro_cover"))
					{
						IO::FileDialog dlg("Open Image File", Application::windowState.windowHandle);
						dlg.title = "Select Album Cover";
						dlg.filters = { { "Image Files", "*.png;*.jpg;*.jpeg;*.webp;*.bmp" }, { "All Files", "*.*" } };
						if (dlg.openFile() == IO::FileDialogResult::OK && !dlg.outputFilename.empty())
							videoExport.introCoverPath = dlg.outputFilename;
					}
					ImGui::SameLine();
					if (ImGui::Button("Clear##intro_cover"))
						videoExport.introCoverPath.clear();
					ImGui::SameLine();
					ImGui::TextDisabled("Cover");

					ImGui::SetNextItemWidth(335.0f);
					ImGui::InputText("Title##intro_title", &videoExport.introTitle);

					const bool isEnstars = (videoExport.introSlideType == decltype(videoExport.introSlideType)::EnsembleStars);
					ImGui::SetNextItemWidth(76.0f);
					ImGui::InputText("Level##intro_level", &videoExport.introLevel);
					ImGui::SameLine(0.0f, 8.0f);
					ImGui::BeginDisabled(!isEnstars);
					ImGui::Checkbox("+##intro_level_plus", &videoExport.introLevelPlus);
					if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
						ImGui::SetTooltip("Show superscript '+' (Ensemble Stars intro only)");
					ImGui::EndDisabled();
					ImGui::SameLine(0.0f, 12.0f);
					ImGui::SetNextItemWidth(105.0f);
					ImGui::InputFloat("Duration (s)##intro_dur", &videoExport.introDurationSec, 0.25f, 1.0f, "%.3f");
					videoExport.introDurationSec = std::clamp(videoExport.introDurationSec, 1.0f, 10.0f);

					float accentCol[3] = { videoExport.introAccentColor.r, videoExport.introAccentColor.g, videoExport.introAccentColor.b };
					ImGui::SetNextItemWidth(190.0f);
					if (ImGui::ColorEdit3("Triangle Color##intro_accent", accentCol, ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_InputRGB))
					{
						videoExport.introAccentColor.r = accentCol[0];
						videoExport.introAccentColor.g = accentCol[1];
						videoExport.introAccentColor.b = accentCol[2];
						videoExport.introAccentColor.a = 1.0f;
					}

					ImGui::TextUnformatted("Additional Text (Artist / Charter / Credits)");
					ImGui::InputTextMultiline("##intro_extra_text", &videoExport.introExtraText, ImVec2(-1.0f, 46.0f));

					ImGui::Unindent(16.0f);
					ImGui::EndDisabled();

					ImGui::Spacing();
					ImGui::Separator();
					ImGui::Spacing();

					// Custom Export Background (Image / Video) — always visible, greyed out when unchecked
					ImGui::Checkbox("Custom Export Background (Image / Video)", &videoExport.useCustomExportBg);
					ImGui::BeginDisabled(!videoExport.useCustomExportBg);
					ImGui::Indent(16.0f);

					ImGui::SetNextItemWidth(275.0f);
					ImGui::InputText("##export_bg_path", &videoExport.customExportBgPath, ImGuiInputTextFlags_ReadOnly);
					ImGui::SameLine();
					if (ImGui::Button("Browse##export_bg"))
					{
						IO::FileDialog dlg("Open Image File", Application::windowState.windowHandle);
						dlg.title = "Select Export Background (Image or Video)";
						dlg.filters = {
							{ "Images & Videos", "*.png;*.jpg;*.jpeg;*.webp;*.bmp;*.mp4;*.mkv;*.webm;*.mov;*.avi;*.m4v" },
							{ "Videos", "*.mp4;*.mkv;*.webm;*.mov;*.avi;*.m4v" },
							{ "Images", "*.png;*.jpg;*.jpeg;*.webp;*.bmp" },
							{ "All Files", "*.*" }
						};
						if (dlg.openFile() == IO::FileDialogResult::OK && !dlg.outputFilename.empty())
							videoExport.customExportBgPath = dlg.outputFilename;
					}
					ImGui::SameLine();
					if (ImGui::Button("Clear##export_bg"))
						videoExport.customExportBgPath.clear();

					const bool isVidBg = isVideoFileExtension(videoExport.customExportBgPath);
					ImGui::SameLine();
					ImGui::TextDisabled(videoExport.customExportBgPath.empty() ? "[None]" : (isVidBg ? "[Video]" : "[Image]"));

					float blurPct = videoExport.customExportBgBlur * 100.0f;
					ImGui::SetNextItemWidth(200.0f);
					if (ImGui::SliderFloat("Background Blur##export_bg_blur", &blurPct, 0.0f, 100.0f, "%.0f%%"))
					{
						videoExport.customExportBgBlur = std::clamp(blurPct / 100.0f, 0.0f, 1.0f);
					}

					float maskCol[4] = {
						videoExport.customExportBgMask.r,
						videoExport.customExportBgMask.g,
						videoExport.customExportBgMask.b,
						videoExport.customExportBgMask.a
					};
					ImGui::SetNextItemWidth(240.0f);
					if (ImGui::ColorEdit4("Background Mask##export_bg_mask", maskCol, ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf))
					{
						videoExport.customExportBgMask = Color{ maskCol[0], maskCol[1], maskCol[2], maskCol[3] };
					}

					// Video-only background controls (always visible, greyed out unless a video file is selected)
					ImGui::BeginDisabled(!isVidBg);
					ImGui::Checkbox("Sync Video with Chart Music Offset", &videoExport.syncVideoWithMusicOffset);
					ImGui::SetNextItemWidth(135.0f);
					ImGui::InputFloat("Video Offset (s)##export_vid_off", &videoExport.customExportBgVideoOffset, 0.1f, 1.0f, "%.3f");
					videoExport.customExportBgVideoOffset = std::clamp(videoExport.customExportBgVideoOffset, -600.0f, 3600.0f);

					// Show exact computed start behavior including custom range, intro slide, pre-start delay, and music offset
					const float previewStartT = videoExport.useCustomRange ? videoExport.rangeStart : 0.0f;
					const float previewLeadIn = (videoExport.includeIntroSlide ? std::clamp(videoExport.introDurationSec, 1.0f, 10.0f) : 0.0f)
					                          + (videoExport.usePreStartDelay ? std::clamp(videoExport.preStartDelaySec, 0.0f, 15.0f) : 0.0f);
					const double rangeForVid = (videoExport.useCustomRange && videoExport.applyCustomRangeToVideo) ? static_cast<double>(previewStartT) : 0.0;
					const double mOff = static_cast<double>(context.workingData.musicOffset) / 1000.0;
					const double mOffForVid = videoExport.syncVideoWithMusicOffset ? mOff : 0.0;
					const double effPos = rangeForVid - static_cast<double>(previewLeadIn) - mOffForVid + static_cast<double>(videoExport.customExportBgVideoOffset);
					if (effPos < -0.0005)
						ImGui::TextDisabled("Music offset: %.3fs | Video starts after %.3fs delay (black)", mOff, -effPos);
					else if (effPos > 0.0005)
						ImGui::TextDisabled("Music offset: %.3fs | Video seeks to %.3fs at frame 0", mOff, effPos);
					else
						ImGui::TextDisabled("Music offset: %.3fs | Video starts at 0.000s", mOff);

					ImGui::SetNextItemWidth(115.0f);
					ImGui::InputFloat("Fade In (s)##export_vid_fi", &videoExport.customExportBgFadeIn, 0.1f, 0.5f, "%.3f");
					videoExport.customExportBgFadeIn = std::clamp(videoExport.customExportBgFadeIn, 0.0f, 30.0f);
					ImGui::SameLine(0.0f, 10.0f);
					ImGui::SetNextItemWidth(115.0f);
					ImGui::InputFloat("Fade Out (s)##export_vid_fo", &videoExport.customExportBgFadeOut, 0.1f, 0.5f, "%.3f");
					videoExport.customExportBgFadeOut = std::clamp(videoExport.customExportBgFadeOut, 0.0f, 30.0f);
					ImGui::EndDisabled();

					ImGui::Unindent(16.0f);
					ImGui::EndDisabled();

					ImGui::EndTable();
				}

				if (videoExport.finished && !videoExport.statusMessage.empty())
				{
					ImGui::Separator();
					ImVec4 col = videoExport.succeeded ? ImVec4(0.45f, 0.95f, 0.55f, 1.0f) : ImVec4(1.0f, 0.45f, 0.45f, 1.0f);
					ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + modalW - 40.0f);
					ImGui::TextColored(col, "%s", videoExport.statusMessage.c_str());
					ImGui::PopTextWrapPos();
				}

				ImGui::Separator();
				if (ImGui::Button("Render & Save MP4", ImVec2(160.0f, 0.0f)))
				{
					startVideoExport(context, totalDuration);
				}
				ImGui::SameLine();
				if (ImGui::Button("Close", ImVec2(100.0f, 0.0f)))
				{
					ImGui::CloseCurrentPopup();
				}
			}

			ImGui::EndPopup();
		}
	}

	bool ScorePreviewWindow::exportScreenshotPNG(const ScoreContext& context, float currentTime, std::unique_ptr<Renderer>& renderer)
	{
		int outW = 1920;
		int outH = 1080;
		switch (screenshotExport.resolutionIndex)
		{
		case 0: outW = 1280; outH = 720; break;
		case 1: outW = 1920; outH = 1080; break;
		case 2: outW = 2560; outH = 1440; break;
		case 3: outW = 3840; outH = 2160; break;
		case 4:
			outW = std::clamp(screenshotExport.customWidth, 64, 7680);
			outH = std::clamp(screenshotExport.customHeight, 64, 4320);
			screenshotExport.customWidth = outW;
			screenshotExport.customHeight = outH;
			break;
		default:
			break;
		}

		IO::FileDialog saveDlg("Open Image File", Application::windowState.windowHandle);
		saveDlg.title = "Save Screenshot";
		saveDlg.filters = { { "PNG Image (*.png)", "*.png" }, { "All Files", "*.*" } };
		std::string baseName = context.workingData.filename.empty()
			? "preview"
			: IO::File::getFilenameWithoutExtension(context.workingData.filename);
		saveDlg.inputFilename = baseName + "_screenshot.png";
		saveDlg.defaultExtension = ".png";
		if (saveDlg.saveFile() != IO::FileDialogResult::OK || saveDlg.outputFilename.empty())
			return false;

		std::string outPath = saveDlg.outputFilename;
		std::string lowerExt = IO::File::getFileExtension(outPath);
		std::transform(lowerExt.begin(), lowerExt.end(), lowerExt.begin(),
			[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		if (lowerExt != ".png")
			outPath += ".png";

		GLint prevFbo = 0;
		GLint prevVp[4] = { 0, 0, 0, 0 };
		GLint prevScissorBox[4] = { 0, 0, 0, 0 };
		GLint prevPackAlign = 4;
		GLint prevActiveTex = GL_TEXTURE0;
		GLint prevTex2D = 0;
		GLint prevProgram = 0;
		GLint prevVao = 0;
		GLint prevArrayBuf = 0;
		GLint prevElemBuf = 0;
		GLboolean prevScissor = glIsEnabled(GL_SCISSOR_TEST);
		glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
		glGetIntegerv(GL_VIEWPORT, prevVp);
		glGetIntegerv(GL_SCISSOR_BOX, prevScissorBox);
		glGetIntegerv(GL_PACK_ALIGNMENT, &prevPackAlign);
		glGetIntegerv(GL_ACTIVE_TEXTURE, &prevActiveTex);
		glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex2D);
		glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
		glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prevVao);
		glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prevArrayBuf);
		glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &prevElemBuf);

		const size_t stride = static_cast<size_t>(outW) * 3;
		std::vector<uint8_t> bottomUp(stride * static_cast<size_t>(outH));

		{
			Framebuffer shotFBO(static_cast<unsigned int>(outW), static_cast<unsigned int>(outH));
			std::vector<std::unique_ptr<Framebuffer>> shotConnectorFBOs;
			ImDrawList shotDl(ImGui::GetDrawListSharedData());
			const ImVec2 shotAvail(static_cast<float>(outW), static_cast<float>(outH));

			shotDl._ResetForNewFrame();
			shotDl.PushTexture(ImGui::GetIO().Fonts->TexRef);
			shotDl.PushClipRect(ImVec2(0.0f, 0.0f), shotAvail);

			StageRenderOptions shotOpts{};
			shotOpts.showWaypointTitles = screenshotExport.includeWaypointTitles;

			renderStage(
				&shotDl,
				context.score,
				currentTime,
				ImVec2(0.0f, 0.0f),
				shotAvail,
				renderer,
				shotConnectorFBOs,
				nullptr,
				&shotOpts
			);

			ImTextureRef currentFontTexRef = ImGui::GetIO().Fonts->TexRef;
			for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
			{
				if (tex && (tex->Status == ImTextureStatus_WantCreate || tex->Status == ImTextureStatus_WantUpdates))
				{
					ImGui_ImplOpenGL3_UpdateTexture(tex);
				}
			}
			if (currentFontTexRef._TexData != nullptr)
			{
				for (ImDrawCmd& cmd : shotDl.CmdBuffer)
				{
					if (cmd.TexRef._TexData != nullptr)
					{
						cmd.TexRef = currentFontTexRef;
					}
				}
			}

			ImDrawData drawData{};
			drawData.Valid = true;
			drawData.DisplayPos = ImVec2(0.0f, 0.0f);
			drawData.DisplaySize = shotAvail;
			drawData.FramebufferScale = ImVec2(1.0f, 1.0f);
			drawData.Textures = nullptr;
			drawData.AddDrawList(&shotDl);

			shotFBO.bind();
			glDisable(GL_SCISSOR_TEST);
			glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
			glClear(GL_COLOR_BUFFER_BIT);

			if (drawData.CmdListsCount > 0)
			{
				ImGui_ImplOpenGL3_RenderDrawData(&drawData);
			}

			shotFBO.bind();
			glPixelStorei(GL_PACK_ALIGNMENT, 1);
			glReadPixels(0, 0, outW, outH, GL_RGB, GL_UNSIGNED_BYTE, bottomUp.data());
		}

		glPixelStorei(GL_PACK_ALIGNMENT, prevPackAlign);
		glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
		glViewport(prevVp[0], prevVp[1], prevVp[2], prevVp[3]);
		glScissor(prevScissorBox[0], prevScissorBox[1], prevScissorBox[2], prevScissorBox[3]);
		if (prevScissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
		glUseProgram(static_cast<GLuint>(prevProgram));
		glBindVertexArray(static_cast<GLuint>(prevVao));
		glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(prevArrayBuf));
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLuint>(prevElemBuf));
		glActiveTexture(static_cast<GLenum>(prevActiveTex));
		glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prevTex2D));

		// Flip bottom-up OpenGL framebuffer rows to top-down PNG layout
		std::vector<uint8_t> topDown(bottomUp.size());
		for (int y = 0; y < outH; ++y)
		{
			const uint8_t* srcRow = bottomUp.data() + static_cast<size_t>(outH - 1 - y) * stride;
			uint8_t* dstRow = topDown.data() + static_cast<size_t>(y) * stride;
			std::memcpy(dstRow, srcRow, stride);
		}

		std::ofstream ofs(std::filesystem::path(IO::mbToWideStr(outPath)), std::ios::binary);
		bool ok = false;
		if (ofs.is_open())
		{
			struct WriteCtx { std::ofstream* stream; bool failed; } writeCtx{ &ofs, false };
			auto writeFn = [](void* ctxPtr, void* data, int size) {
				auto* c = static_cast<WriteCtx*>(ctxPtr);
				if (!c->failed && size > 0)
				{
					c->stream->write(static_cast<const char*>(data), size);
					if (!(*c->stream))
						c->failed = true;
				}
			};
			int writeRes = stbi_write_png_to_func(writeFn, &writeCtx, outW, outH, 3, topDown.data(), static_cast<int>(stride));
			ofs.close();
			ok = (writeRes != 0) && !writeCtx.failed && ofs.good();
		}

		screenshotExport.hasStatus = true;
		screenshotExport.succeeded = ok;
		if (ok)
		{
			screenshotExport.statusMessage = "Saved screenshot (" + std::to_string(outW) + "x" + std::to_string(outH) + "): " + IO::File::getFilename(outPath);
		}
		else
		{
			screenshotExport.statusMessage = "Failed to save screenshot to: " + outPath;
		}
		return ok;
	}

	void ScorePreviewWindow::drawScreenshotModal(ScoreContext& context, float currentTime, std::unique_ptr<Renderer>& renderer)
	{
		if (screenshotExport.openModal)
		{
			ImGui::OpenPopup("Export Screenshot###preview_screenshot_modal");
			screenshotExport.openModal = false;
			screenshotExport.hasStatus = false;
			screenshotExport.statusMessage.clear();
		}

		const ImGuiViewport* mainVp = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(mainVp->GetWorkCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		constexpr float modalW = 400.0f;
		ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, std::max(260.0f, mainVp->WorkSize.y * 0.85f)));
		ImGui::SetNextWindowViewport(mainVp->ID);

		if (ImGui::BeginPopupModal("Export Screenshot###preview_screenshot_modal", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize))
		{
			ImGui::TextUnformatted("Resolution");
			ImGui::RadioButton("1280 x 720 (720p)", &screenshotExport.resolutionIndex, 0);
			ImGui::SameLine(0.0f, 18.0f);
			ImGui::RadioButton("1920 x 1080 (1080p)", &screenshotExport.resolutionIndex, 1);

			ImGui::RadioButton("2560 x 1440 (1440p)", &screenshotExport.resolutionIndex, 2);
			ImGui::SameLine(0.0f, 10.0f);
			ImGui::RadioButton("3840 x 2160 (4K)", &screenshotExport.resolutionIndex, 3);

			ImGui::RadioButton("Custom", &screenshotExport.resolutionIndex, 4);

			ImGui::BeginDisabled(screenshotExport.resolutionIndex != 4);
			ImGui::Indent(16.0f);
			ImGui::SetNextItemWidth(105.0f);
			ImGui::InputInt("Width##ss_w", &screenshotExport.customWidth, 16, 100);
			screenshotExport.customWidth = std::clamp(screenshotExport.customWidth, 64, 7680);
			ImGui::SameLine(0.0f, 16.0f);
			ImGui::SetNextItemWidth(105.0f);
			ImGui::InputInt("Height##ss_h", &screenshotExport.customHeight, 16, 100);
			screenshotExport.customHeight = std::clamp(screenshotExport.customHeight, 64, 4320);
			ImGui::Unindent(16.0f);
			ImGui::EndDisabled();

			ImGui::Spacing();
			ImGui::Checkbox("Include Waypoint Titles##ss_wp", &screenshotExport.includeWaypointTitles);

			if (screenshotExport.hasStatus && !screenshotExport.statusMessage.empty())
			{
				ImGui::Spacing();
				ImGui::Separator();
				ImVec4 col = screenshotExport.succeeded ? ImVec4(0.45f, 0.95f, 0.55f, 1.0f) : ImVec4(1.0f, 0.45f, 0.45f, 1.0f);
				ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + modalW - 36.0f);
				ImGui::TextColored(col, "%s", screenshotExport.statusMessage.c_str());
				ImGui::PopTextWrapPos();
			}

			ImGui::Spacing();
			ImGui::Separator();
			if (ImGui::Button("Save PNG", ImVec2(120.0f, 0.0f)))
			{
				exportScreenshotPNG(context, currentTime, renderer);
			}
			ImGui::SameLine();
			if (ImGui::Button("Close", ImVec2(100.0f, 0.0f)))
			{
				ImGui::CloseCurrentPopup();
			}

			ImGui::EndPopup();
		}
	}

	void ScorePreviewWindow::resetIntroDefaults()
	{
		videoExport.introTitleInitialized = false;
		videoExport.introLevelInitialized = false;
		videoExport.introChartFilename.clear();
	}

	void ScorePreviewWindow::setIntroCoverPath(const std::string& path)
	{
		videoExport.introCoverPath = path;
	}

	void ScorePreviewWindow::setIntroLevelOverride(const std::string& chartFilename, const std::string& levelStr)
	{
		videoExport.introChartFilename = chartFilename;
		videoExport.introLevel = levelStr;
		videoExport.introLevelInitialized = true;
	}

	void ScorePreviewWindow::resetCustomBgDefaultsSync()
	{
		videoExport.customBgDefaultsSynced = false;
	}

	void ScorePreviewWindow::renderOverlayTexture(const Score& score, float currentTime, int width, int height, std::unique_ptr<Renderer>& renderer)
	{
		const unsigned int w = static_cast<unsigned int>(width);
		const unsigned int h = static_cast<unsigned int>(height);

		GLint prevFbo = 0;
		GLint prevVp[4] = { 0, 0, 0, 0 };
		GLboolean prevScissor = glIsEnabled(GL_SCISSOR_TEST);
		glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
		glGetIntegerv(GL_VIEWPORT, prevVp);

		if (!overlay.fbo)
			overlay.fbo = std::make_unique<Framebuffer>(w, h);
		else
			overlay.fbo->resize(w, h);

		// The stage is made of many overlapping sprites, so it is drawn whole first and faded as one image
		ImDrawList stageDl(ImGui::GetDrawListSharedData());
		const ImVec2 stageSize(static_cast<float>(width), static_cast<float>(height));
		stageDl._ResetForNewFrame();
		stageDl.PushTexture(ImGui::GetIO().Fonts->TexRef);
		stageDl.PushClipRect(ImVec2(0.0f, 0.0f), stageSize);
		renderStage(&stageDl, score, currentTime, ImVec2(0.0f, 0.0f), stageSize, renderer, overlay.connectorFBOs);

		// Drawn before ImGui's own pass, so text that is new in this frame has to be uploaded here
		for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
		{
			if (tex && (tex->Status == ImTextureStatus_WantCreate || tex->Status == ImTextureStatus_WantUpdates))
				ImGui_ImplOpenGL3_UpdateTexture(tex);
		}
		const ImTextureRef fontTexRef = ImGui::GetIO().Fonts->TexRef;
		if (fontTexRef._TexData != nullptr)
		{
			for (ImDrawCmd& cmd : stageDl.CmdBuffer)
			{
				if (cmd.TexRef._TexData != nullptr)
					cmd.TexRef = fontTexRef;
			}
		}

		ImDrawData drawData{};
		drawData.Valid = true;
		drawData.DisplayPos = ImVec2(0.0f, 0.0f);
		drawData.DisplaySize = stageSize;
		drawData.FramebufferScale = ImVec2(1.0f, 1.0f);
		drawData.Textures = nullptr;
		drawData.AddDrawList(&stageDl);

		overlay.fbo->bind();
		glDisable(GL_SCISSOR_TEST);
		glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);
		if (drawData.CmdListsCount > 0)
			ImGui_ImplOpenGL3_RenderDrawData(&drawData);

		glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
		glViewport(prevVp[0], prevVp[1], prevVp[2], prevVp[3]);
		if (prevScissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
	}

	void ScorePreviewWindow::keepOverlayAbovePanels()
	{
		// Clicking the toolbar or the menu bar raises them, so the overlay is put right above the highest
		// of these windows again. Menus, dialogs and floating windows stay above it.
		ImGuiContext& g = *ImGui::GetCurrentContext();
		ImGuiWindow* self = g.CurrentWindow;
		constexpr ImGuiWindowFlags notPanel = ImGuiWindowFlags_ChildWindow | ImGuiWindowFlags_Popup | ImGuiWindowFlags_Modal | ImGuiWindowFlags_Tooltip;

		int top = -1;
		for (int i = 0; i < g.Windows.Size; ++i)
		{
			const ImGuiWindow* window = g.Windows[i];
			if (window != self && (window->Active || window->WasActive) && window->Viewport == self->Viewport &&
			    (window->Flags & ImGuiWindowFlags_NoTitleBar) && !(window->Flags & notPanel))
				top = i;
		}

		const int index = ImGui::FindWindowDisplayIndex(self);
		if (top > index)
		{
			// Child windows, docked ones among them, move along with their parent
			int next = top + 1;
			while (next < g.Windows.Size && (g.Windows[next]->Flags & ImGuiWindowFlags_ChildWindow))
				++next;
			if (next < g.Windows.Size)
				ImGui::BringWindowToDisplayBehind(self, g.Windows[next]);
			else
				ImGui::BringWindowToDisplayFront(self);
		}
	}

	void ScorePreviewWindow::updateOverlay(ScoreContext& context, ScoreEditorTimeline& timeline, std::unique_ptr<Renderer>& renderer)
	{
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const ImVec2 area = viewport->Size;
		if (!config.previewOverlay || overlay.windowVisible || area.x < 80.0f || area.y < 60.0f)
		{
			overlay.dragging = false;
			timeline.setMouseBlocked(false);
			return;
		}

		constexpr float ASPECT = 16.0f / 9.0f;
		const ImVec2 areaPos = viewport->Pos;
		const float maxW = std::min(area.x, area.y * ASPECT);
		const float minW = std::min(maxW, std::max(160.0f, area.x * 0.1f));

		// Always entirely inside the main window, so that both handles stay within reach
		const float w = std::floor(std::clamp(config.previewOverlayWidth * area.x, minW, maxW));
		const float h = std::floor(w / ASPECT);
		const ImVec2 rel(std::floor(std::clamp(config.previewOverlayX * area.x, 0.0f, area.x - w)),
		                 std::floor(std::clamp(config.previewOverlayY * area.y, 0.0f, std::max(0.0f, area.y - h))));
		const ImVec2 boxMin(std::floor(areaPos.x) + rel.x, std::floor(areaPos.y) + rel.y);
		const ImVec2 boxMax(boxMin.x + w, boxMin.y + h);

		updateBackgroundTexture();
		renderOverlayTexture(context.score, getCurrentTime(context, timeline), static_cast<int>(w), static_cast<int>(h), renderer);

		// Takes no input itself, so clicks and scrolling go through to whatever is below
		ImGui::SetNextWindowViewport(viewport->ID);
		ImGui::SetNextWindowPos(boxMin);
		ImGui::SetNextWindowSize(ImVec2(w, h));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
		ImGui::Begin("##preview_overlay", nullptr,
			ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
			ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
		ImGui::PopStyleVar(2);
		keepOverlayAbovePanels();

		const float rounding = 8.0f;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		// Framebuffers are stored bottom up
		dl->AddImageRounded(static_cast<ImTextureID>(overlay.fbo->getTexture()), boxMin, boxMax,
		                    ImVec2(0, 1), ImVec2(1, 0),
		                    ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, config.previewOverlayOpacity)), rounding);
		dl->AddRect(boxMin, boxMax, IM_COL32(255, 255, 255, 64), rounding);

		// The two handles are child windows that do take the mouse
		const float handle = std::floor(ImGui::GetFrameHeight() * 1.2f);
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		const bool boxHovered = overlay.dragging ||
			(mouse.x >= boxMin.x && mouse.x < boxMax.x && mouse.y >= boxMin.y && mouse.y < boxMax.y);
		bool dragging = false;

		auto dragHandle = [&](const char* id, const ImVec2& pos, ImGuiMouseCursor cursor, auto&& draw, auto&& onDrag)
		{
			ImGui::SetCursorScreenPos(pos);
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
			if (ImGui::BeginChild(id, ImVec2(handle, handle), ImGuiChildFlags_None,
				ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav))
			{
				ImGui::InvisibleButton("##handle", ImVec2(handle, handle));
				const bool active = ImGui::IsItemActive();
				if (ImGui::IsItemActivated())
				{
					overlay.dragMouseStart = mouse;
					overlay.dragPosStart = rel;
					overlay.dragWidthStart = w;
				}
				if (active || ImGui::IsItemHovered())
					ImGui::SetMouseCursor(cursor);
				if (active)
				{
					dragging = true;
					onDrag(ImVec2(mouse.x - overlay.dragMouseStart.x, mouse.y - overlay.dragMouseStart.y));
				}
				draw(ImGui::GetWindowDrawList(), pos, IM_COL32(255, 255, 255, active || ImGui::IsItemHovered() ? 255 : (boxHovered ? 190 : 90)));
			}
			ImGui::EndChild();
			ImGui::PopStyleVar();
		};

		// On the right, because the name of the current waypoint is on the left
		dragHandle("##preview_overlay_move", ImVec2(boxMax.x - handle, boxMin.y), ImGuiMouseCursor_ResizeAll,
			[&](ImDrawList* hdl, const ImVec2& p, ImU32 color)
			{
				hdl->AddRectFilled(p, ImVec2(p.x + handle, p.y + handle), IM_COL32(17, 19, 42, boxHovered ? 200 : 110),
				                   rounding, ImDrawFlags_RoundCornersTopRight | ImDrawFlags_RoundCornersBottomLeft);
				for (float f : { 0.36f, 0.50f, 0.64f })
				{
					const float y = std::floor(p.y + handle * f);
					hdl->AddRectFilled(ImVec2(p.x + handle * 0.28f, y), ImVec2(p.x + handle * 0.72f, y + 1.5f), color);
				}
			},
			[&](const ImVec2& delta)
			{
				config.previewOverlayX = std::clamp(overlay.dragPosStart.x + delta.x, 0.0f, area.x - w) / area.x;
				config.previewOverlayY = std::clamp(overlay.dragPosStart.y + delta.y, 0.0f, std::max(0.0f, area.y - h)) / area.y;
			});

		dragHandle("##preview_overlay_size", ImVec2(boxMax.x - handle, boxMax.y - handle), ImGuiMouseCursor_ResizeNWSE,
			[&](ImDrawList* hdl, const ImVec2& p, ImU32 color)
			{
				const ImVec2 corner(p.x + handle * 0.78f, p.y + handle * 0.78f);
				for (float f : { 0.25f, 0.5f })
					hdl->AddLine(ImVec2(corner.x - handle * f, corner.y), ImVec2(corner.x, corner.y - handle * f), color, 1.5f);
			},
			[&](const ImVec2& delta)
			{
				// Movement along the overlay's diagonal counts, and it stops at the window's edges
				const float grow = (delta.x * ASPECT + delta.y) * ASPECT / (ASPECT * ASPECT + 1.0f);
				const float room = std::min(area.x - overlay.dragPosStart.x, (area.y - overlay.dragPosStart.y) * ASPECT);
				const float newW = std::clamp(overlay.dragWidthStart + grow, minW, std::max(minW, std::min(maxW, room)));
				config.previewOverlayWidth = newW / area.x;
				config.previewOverlayX = overlay.dragPosStart.x / area.x;
				config.previewOverlayY = overlay.dragPosStart.y / area.y;
			});

		ImGui::End();

		overlay.dragging = dragging;
		timeline.setMouseBlocked(dragging);
	}

	void ScorePreviewWindow::update(ScoreContext& context, ScoreEditorTimeline& timeline, std::unique_ptr<Renderer>& renderer)
	{
		updateBackgroundTexture();

		const Score& score = context.score;
		float currentTime = getCurrentTime(context, timeline);

		int maxTick = TICKS_PER_BEAT * 16;
		for (const auto& [_, n] : score.notes)
			maxTick = std::max(maxTick, n.tick);
		for (const auto& wp : score.waypoints)
			maxTick = std::max(maxTick, wp.tick);
		float totalDuration = std::max(1.0f, accumulateDuration(maxTick, TICKS_PER_BEAT, score.tempoChanges) + 2.0f);

		// Advance active background video export batch if running
		if (videoExport.active)
		{
			if (timeline.isPlaying())
				timeline.setPlaying(context, false);
			stepVideoExport(score, renderer);
		}

		float controlsH = ImGui::GetFrameHeightWithSpacing() * 2.0f + 12.0f;
		ImVec2 availTotal = ImGui::GetContentRegionAvail();
		ImVec2 stageAvail(availTotal.x, std::max(64.0f, availTotal.y - controlsH));
		ImVec2 origin = ImGui::GetCursorScreenPos();

		ImDrawList* dl = ImGui::GetWindowDrawList();
		renderStage(dl, score, currentTime, origin, stageAvail, renderer, connectorFBOs, nullptr);

		// Interactive stage canvas: LMB drag up/down to scrub time + mouse wheel scroll + arrow keys
		ImGui::InvisibleButton("##preview_stage_canvas", stageAvail);
		const bool canvasHovered = ImGui::IsItemHovered();
		const bool windowFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

		if (!videoExport.active && !config.previewLockPlayback)
		{
			const ImGuiIO& io = ImGui::GetIO();

			// 1. LMB drag on preview canvas to scrub time (pulling down advances time, matching note fall direction)
			if (ImGui::IsItemActivated())
			{
				isCanvasDragging = true;
				wasPlayingBeforeCanvasDrag = timeline.isPlaying();
				if (wasPlayingBeforeCanvasDrag)
				{
					bool savedReturn = config.returnToLastSelectedTickOnPause;
					config.returnToLastSelectedTickOnPause = false;
					timeline.setPlaying(context, false);
					config.returnToLastSelectedTickOnPause = savedReturn;
				}
			}
			if (isCanvasDragging && ImGui::IsMouseDown(ImGuiMouseButton_Left))
			{
				float dy = io.MouseDelta.y;
				if (std::abs(dy) > 0.01f)
				{
					float sensitivity = io.KeyShift ? 0.75f : 3.0f;
					float deltaSec = dy * (sensitivity / std::max(200.0f, stageAvail.y));
					float newTime = std::clamp(currentTime + deltaSec, 0.0f, totalDuration);
					timeline.seekToTime(context, newTime);
					currentTime = newTime;
				}
			}
			if (isCanvasDragging && (!ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsItemDeactivated()))
			{
				isCanvasDragging = false;
				if (wasPlayingBeforeCanvasDrag)
				{
					timeline.setPlaying(context, true);
					wasPlayingBeforeCanvasDrag = false;
				}
			}

			// 2. Mouse wheel scrolling over preview canvas (scroll up advances time, scroll down rewinds)
			if (canvasHovered && std::abs(io.MouseWheel) > 0.01f)
			{
				float step = io.KeyShift ? 0.05f : (io.KeyCtrl ? 1.0f : 0.25f);
				float newTime = std::clamp(currentTime + io.MouseWheel * step, 0.0f, totalDuration);
				timeline.seekToTime(context, newTime);
				currentTime = newTime;
			}

			// 3. Left / Right arrow keys to slowly scroll backward / forward when Preview is focused
			if ((windowFocused || canvasHovered) && !io.WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId))
			{
				bool leftHeld = ImGui::IsKeyDown(ImGuiKey_LeftArrow);
				bool rightHeld = ImGui::IsKeyDown(ImGuiKey_RightArrow);
				if (leftHeld != rightHeld)
				{
					if (timeline.isPlaying())
					{
						bool savedReturn = config.returnToLastSelectedTickOnPause;
						config.returnToLastSelectedTickOnPause = false;
						timeline.setPlaying(context, false);
						config.returnToLastSelectedTickOnPause = savedReturn;
					}
					float speed = io.KeyShift ? 0.4f : (io.KeyCtrl ? 5.0f : 1.5f);
					float dir = rightHeld ? 1.0f : -1.0f;
					float newTime = std::clamp(currentTime + dir * speed * io.DeltaTime, 0.0f, totalDuration);
					timeline.seekToTime(context, newTime);
					currentTime = newTime;
				}
			}
		}
		else if (isCanvasDragging)
		{
			isCanvasDragging = false;
			if (wasPlayingBeforeCanvasDrag)
			{
				timeline.setPlaying(context, true);
				wasPlayingBeforeCanvasDrag = false;
			}
		}

		// 11. Bottom Playback Bar (Row 1: Play/Pause, Stop, Time, Silent Scrub Slider with Waypoint Markers)
		ImGui::Separator();
		bool isPlaying = timeline.isPlaying();
		ImGui::PushID("prev_play");
		if (ImGui::Button(isPlaying ? ICON_FA_PAUSE : ICON_FA_PLAY))
		{
			timeline.setPlaying(context, !isPlaying);
		}
		ImGui::PopID();
		ImGui::SameLine();
		ImGui::PushID("prev_stop");
		if (ImGui::Button(ICON_FA_STOP))
		{
			isScrubbing = false;
			wasPlayingBeforeScrub = false;
			timeline.stopPlaying(context);
		}
		ImGui::PopID();
		ImGui::SameLine();

		char curBuf[24], totBuf[24];
		formatTimeMinSec(currentTime, curBuf, sizeof(curBuf));
		formatTimeMinSec(totalDuration, totBuf, sizeof(totBuf));
		ImGui::Text("%s / %s", curBuf, totBuf);
		ImGui::SameLine();

		float scrubW = std::max(100.0f, ImGui::GetContentRegionAvail().x);
		ImGui::SetNextItemWidth(scrubW);
		float scrubTime = currentTime;
		bool scrubbed = ImGui::SliderFloat("##prev_scrub", &scrubTime, 0.0f, totalDuration, "");
		const bool sliderActivated = ImGui::IsItemActivated();
		const bool sliderDeactivated = ImGui::IsItemDeactivated();

		if (sliderActivated)
		{
			isScrubbing = true;
			wasPlayingBeforeScrub = timeline.isPlaying();
			if (wasPlayingBeforeScrub)
			{
				bool savedReturn = config.returnToLastSelectedTickOnPause;
				config.returnToLastSelectedTickOnPause = false;
				timeline.setPlaying(context, false);
				config.returnToLastSelectedTickOnPause = savedReturn;
			}
		}

		ImVec2 sliderMin = ImGui::GetItemRectMin();
		ImVec2 sliderMax = ImGui::GetItemRectMax();
		float sliderTrackW = std::max(1.0f, sliderMax.x - sliderMin.x);
		float sliderMidY = (sliderMin.y + sliderMax.y) * 0.5f;
		ImVec2 mousePos = ImGui::GetIO().MousePos;

		int hoveredWpIdx = -1;
		float hoveredWpDist = 8.0f;
		float hoveredWpTime = 0.0f;

		for (size_t wi = 0; wi < score.waypoints.size(); ++wi)
		{
			const auto& wp = score.waypoints[wi];
			float wpTime = accumulateDuration(wp.tick, TICKS_PER_BEAT, score.tempoChanges);
			float frac = std::clamp(wpTime / totalDuration, 0.0f, 1.0f);
			float mx = sliderMin.x + frac * sliderTrackW;

			bool inY = (mousePos.y >= sliderMin.y - 4.0f && mousePos.y <= sliderMax.y + 4.0f);
			float dx = std::abs(mousePos.x - mx);
			if (inY && dx < hoveredWpDist)
			{
				hoveredWpDist = dx;
				hoveredWpIdx = static_cast<int>(wi);
				hoveredWpTime = wpTime;
			}
		}

		for (size_t wi = 0; wi < score.waypoints.size(); ++wi)
		{
			const auto& wp = score.waypoints[wi];
			float wpTime = accumulateDuration(wp.tick, TICKS_PER_BEAT, score.tempoChanges);
			float frac = std::clamp(wpTime / totalDuration, 0.0f, 1.0f);
			float mx = sliderMin.x + frac * sliderTrackW;
			bool isHov = (static_cast<int>(wi) == hoveredWpIdx);

			ImU32 tickCol = isHov ? IM_COL32(255, 245, 160, 255) : IM_COL32(255, 200, 65, 225);
			float dSz = isHov ? 5.5f : 4.0f;

			dl->AddLine(ImVec2(mx, sliderMin.y + 1.0f), ImVec2(mx, sliderMax.y - 1.0f), tickCol, isHov ? 2.2f : 1.5f);
			ImVec2 diamond[4] = {
				ImVec2(mx, sliderMidY - dSz),
				ImVec2(mx + dSz, sliderMidY),
				ImVec2(mx, sliderMidY + dSz),
				ImVec2(mx - dSz, sliderMidY)
			};
			dl->AddConvexPolyFilled(diamond, 4, tickCol);
			dl->AddPolyline(diamond, 4, IM_COL32(20, 20, 25, 220), ImDrawFlags_Closed, 1.0f);
		}

		if (hoveredWpIdx >= 0)
		{
			const auto& wp = score.waypoints[hoveredWpIdx];
			char wpTimeBuf[24];
			formatTimeMinSec(hoveredWpTime, wpTimeBuf, sizeof(wpTimeBuf));
			if (!isScrubbing)
			{
				ImGui::BeginTooltip();
				ImGui::Text("%s (%s)", wp.waypoint_name.c_str(), wpTimeBuf);
				ImGui::EndTooltip();
			}

			if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
			{
				timeline.seekToTime(context, hoveredWpTime);
				scrubbed = false;
			}
		}

		if (scrubbed)
		{
			timeline.seekToTime(context, scrubTime);
		}

		if (sliderDeactivated && isScrubbing)
		{
			isScrubbing = false;
			if (wasPlayingBeforeScrub)
			{
				timeline.setPlaying(context, true);
				wasPlayingBeforeScrub = false;
			}
		}

		// Row 2: Quick Persistent Controls (Speed, Guides, Lock Playback, Background, Screenshot, Export Video)
		ImGui::SetNextItemWidth(110.0f);
		ImGui::SliderFloat("##preview_speed", &config.previewNoteSpeed, 1.0f, 20.0f, "Speed: %.1f");
		ImGui::SameLine();

		ImGui::Checkbox("Guides", &config.previewShowGuides);
		ImGui::SameLine();
		ImGui::Checkbox("Lock Playback", &config.previewLockPlayback);
		ImGui::SameLine();

		ImGui::Checkbox("Background", &config.previewDrawBackground);
		ImGui::BeginDisabled(!config.previewDrawBackground);
		ImGui::SameLine();
		if (ImGui::Button("Change Background"))
		{
			IO::FileDialog fileDialog("Open Image File", Application::windowState.windowHandle);
			if (fileDialog.openFile() == IO::FileDialogResult::OK && !fileDialog.outputFilename.empty())
			{
				config.previewBackgroundImage = fileDialog.outputFilename;
			}
		}
		ImGui::SameLine();
		ImGui::BeginDisabled(config.previewBackgroundImage.empty());
		if (ImGui::Button("Clear##preview_bar_bg_clear"))
		{
			config.previewBackgroundImage.clear();
		}
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip("Reset to default background");
		ImGui::EndDisabled();
		ImGui::SameLine();
		float blurPct = config.previewBackgroundBlur * 100.0f;
		ImGui::SetNextItemWidth(95.0f);
		if (ImGui::SliderFloat("##preview_bar_bg_blur", &blurPct, 0.0f, 100.0f, "Blur: %.0f%%"))
		{
			config.previewBackgroundBlur = std::clamp(blurPct / 100.0f, 0.0f, 1.0f);
		}
		ImGui::SameLine();
		float maskCol[4] = {
			config.previewBackgroundMask.r,
			config.previewBackgroundMask.g,
			config.previewBackgroundMask.b,
			config.previewBackgroundMask.a
		};
		if (ImGui::ColorEdit4("Mask##preview_bar_bg_mask", maskCol,
			ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf | ImGuiColorEditFlags_DisplayHex))
		{
			config.previewBackgroundMask.r = maskCol[0];
			config.previewBackgroundMask.g = maskCol[1];
			config.previewBackgroundMask.b = maskCol[2];
			config.previewBackgroundMask.a = maskCol[3];
		}
		ImGui::EndDisabled();

		ImGui::SameLine();
		ImGui::PushID("prev_screenshot");
		if (ImGui::Button(IO::concat(ICON_FA_CAMERA, " Screenshot").c_str()))
		{
			screenshotExport.openModal = true;
		}
		ImGui::PopID();

		ImGui::SameLine();
		ImGui::PushID("prev_export_video");
		if (ImGui::Button(IO::concat(ICON_FA_VIDEO, " Export Video").c_str()))
		{
			videoExport.openModal = true;
		}
		ImGui::PopID();

		drawScreenshotModal(context, currentTime, renderer);
		drawExportVideoModal(context, currentTime, totalDuration);
	}
}
