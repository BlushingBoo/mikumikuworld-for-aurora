#include "ScorePreviewWindow.h"
#include "Application.h"
#include "ApplicationConfiguration.h"
#include "IconsFontAwesome5.h"
#include "Localization.h"
#include "ResourceManager.h"
#include "Tempo.h"
#include "UI.h"
#include "ImGui/imgui.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>

namespace MikuMikuWorld
{
	namespace
	{
		constexpr float PI = 3.14159265358979323846f;
		constexpr float LANE_ANGLE_DEG = 16.0f; // 9 receptors: -4..+4 -> -64..+64 deg
		constexpr float LANE_ANGLE_RAD = LANE_ANGLE_DEG * PI / 180.0f;
		constexpr float PORTAL_Y_RATIO = 0.115f;
		constexpr float ARC_RADIUS_RATIO = 0.785f;
		constexpr float PORTAL_RADIUS_RATIO = 0.068f;
		constexpr float RECEPTOR_RADIUS_RATIO = 0.060f; // Larger default matching Aurora/ESM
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

			// Lock internal stage geometry to 16:9 so circles and the semicircular arc never squish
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
			return s;
		}

		float editorLaneToSonolusLane(float editorLane)
		{
			// Exact inverse of Score.cpp serialization: (lane - NUM_LANES / 2) / 2.0f
			// NUM_LANES = 17 => NUM_LANES / 2 = 8 (center receptor = 0.0, outer receptors = -4.0..+4.0)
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

		// ESM engine approach position curve (x = progress - 1.0 in [-1, 0]):
		// y = 0.6444*x^3 + 1.6294*x^2 + 1.8924*x + 1 (R^2 = 0.9999)
		// Nearly linear through the first two-thirds, accelerating smoothly in the final third,
		// landing at exact 1.0 on the judgment receptor when progress == 1.0.
		float approachDistanceFactor(float progress)
		{
			float p = std::clamp(progress, 0.0f, 1.0f);
			float x = p - 1.0f;
			float y = 0.6444f * x * x * x + 1.6294f * x * x + 1.8924f * x + 1.0f;
			return std::clamp(y, 0.0f, 1.0f);
		}

		// ESM engine approach size curve (x = progress - 1.0 in [-1, 0]):
		// size = exp(1.4125 * x) (R^2 = 0.9984)
		float approachNoteRadius(float progress, float receptorRadius, float noteSizeScale)
		{
			float p = std::clamp(progress, 0.0f, 1.0f);
			float x = p - 1.0f;
			float sizeScale = std::exp(1.4125f * x);
			return receptorRadius * sizeScale * noteSizeScale;
		}

		void drawSparkleStar(ImDrawList* dl, const ImVec2& center, float radius, float angleRad, ImU32 col)
		{
			ImVec2 pts[8];
			for (int i = 0; i < 8; ++i)
			{
				float a = angleRad + i * (PI * 0.25f);
				float r = (i % 2 == 0) ? radius : (radius * 0.30f);
				pts[i] = ImVec2(center.x + std::cos(a) * r, center.y + std::sin(a) * r);
			}
			dl->AddConvexPolyFilled(pts, 8, col);
		}

		// Exact left/right limit evaluator matching Score.cpp's getSpeedLimit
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

		float evalHiderLimit(const std::vector<Hider>& list, int tick, bool isLeft, float defaultVal)
		{
			if (list.empty())
				return defaultVal;

			if (isLeft)
			{
				auto it = std::lower_bound(list.begin(), list.end(), tick,
					[](const Hider& h, int t) { return h.tick < t; });
				if (it == list.begin())
					return list.front().opacity / 100.0f;

				auto prev = std::prev(it);
				if (prev->interpolation && it != list.end() && it->tick > prev->tick)
				{
					float ratio = static_cast<float>(tick - prev->tick) / static_cast<float>(it->tick - prev->tick);
					return std::lerp(prev->opacity / 100.0f, it->opacity / 100.0f, ratio);
				}
				return prev->opacity / 100.0f;
			}
			else
			{
				auto it = std::upper_bound(list.begin(), list.end(), tick,
					[](int t, const Hider& h) { return t < h.tick; });
				if (it == list.begin())
					return list.front().opacity / 100.0f;

				auto prev = std::prev(it);
				if (prev->tick == tick)
					return prev->opacity / 100.0f;
				if (prev->interpolation && it != list.end() && it->tick > prev->tick)
				{
					float ratio = static_cast<float>(tick - prev->tick) / static_cast<float>(it->tick - prev->tick);
					return std::lerp(prev->opacity / 100.0f, it->opacity / 100.0f, ratio);
				}
				return prev->opacity / 100.0f;
			}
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

		void formatTimeMinSec(float sec, char* buf, size_t bufSize)
		{
			int mins = static_cast<int>(sec) / 60;
			float rem = sec - static_cast<float>(mins * 60);
			std::snprintf(buf, bufSize, "%d:%05.2f", mins, rem);
		}
	}

	std::vector<ScorePreviewWindow::OpacityKeyframe> ScorePreviewWindow::compileHiderTrack(
		const Score& score, int layerId, int sublayerId, bool isConnector)
	{
		std::vector<Hider> parentHiders;
		std::vector<Hider> subMultHiders;
		std::vector<Hider> subAddHiders;

		for (const auto& [_, h] : score.hiders)
		{
			if (h.layer_id != layerId || h.isConnector != isConnector)
				continue;
			if (h.sublayer_id == 0)
				parentHiders.push_back(h);
			else if (sublayerId > 0 && h.sublayer_id == sublayerId)
			{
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

		// Prepend tick 0 entries matching Score.cpp:2495-2539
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

		std::vector<int> breakpoints;
		for (const auto& h : parentHiders) breakpoints.push_back(h.tick);
		for (const auto& h : subMultHiders) breakpoints.push_back(h.tick);
		for (const auto& h : subAddHiders) breakpoints.push_back(h.tick);
		std::sort(breakpoints.begin(), breakpoints.end());
		breakpoints.erase(std::unique(breakpoints.begin(), breakpoints.end()), breakpoints.end());

		std::vector<ScorePreviewWindow::OpacityKeyframe> keyframes;
		for (size_t i = 0; i < breakpoints.size(); ++i)
		{
			int b = breakpoints[i];
			float bTime = accumulateDuration(b, TICKS_PER_BEAT, score.tempoChanges);

			float pLeft = evalHiderLimit(parentHiders, b, true, 1.0f);
			float pRight = evalHiderLimit(parentHiders, b, false, 1.0f);
			float smLeft = evalHiderLimit(subMultHiders, b, true, 1.0f);
			float smRight = evalHiderLimit(subMultHiders, b, false, 1.0f);
			float saLeft = evalHiderLimit(subAddHiders, b, true, 0.0f);
			float saRight = evalHiderLimit(subAddHiders, b, false, 0.0f);

			float leftOp = pLeft * smLeft + saLeft;
			float rightOp = pRight * smRight + saRight;

			auto pIt = std::upper_bound(parentHiders.begin(), parentHiders.end(), b,
				[](int t, const Hider& h) { return t < h.tick; });
			bool pInterp = (pIt != parentHiders.begin()) && std::prev(pIt)->interpolation && (pIt != parentHiders.end());

			auto smIt = std::upper_bound(subMultHiders.begin(), subMultHiders.end(), b,
				[](int t, const Hider& h) { return t < h.tick; });
			bool smInterp = (smIt != subMultHiders.begin()) && std::prev(smIt)->interpolation && (smIt != subMultHiders.end());

			auto saIt = std::upper_bound(subAddHiders.begin(), subAddHiders.end(), b,
				[](int t, const Hider& h) { return t < h.tick; });
			bool saInterp = (saIt != subAddHiders.begin()) && std::prev(saIt)->interpolation && (saIt != subAddHiders.end());

			bool nextInterp = pInterp || smInterp || saInterp;

			// Emit left-limit keyframe before discontinuity if previous keyframe interpolated
			if (!keyframes.empty() && keyframes.back().interpolate && std::abs(leftOp - rightOp) > 1e-4f)
			{
				keyframes.push_back({ bTime, std::clamp(leftOp, 0.0f, 1.0f), false });
			}

			keyframes.push_back({ bTime, std::clamp(rightOp, 0.0f, 1.0f), (i + 1 < breakpoints.size()) && nextInterp });
		}
		return keyframes;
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

		// Apply TimeSkip jumps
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
		const auto& track = isConnector ? connectorOpacity : noteOpacity;
		if (track.empty())
			return 1.0f;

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
			if (sc.layer_id != layerId)
				continue;
			if (sc.sublayer_id == 0)
				parentScs.push_back(sc);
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
			if (ts.layer_id != layerId)
				continue;
			if (ts.sublayer_id != 0 && ts.sublayer_id != sublayerId)
				continue;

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

		gt.noteOpacity = compileHiderTrack(score, layerId, sublayerId, false);
		gt.connectorOpacity = compileHiderTrack(score, layerId, sublayerId, true);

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

	void ScorePreviewWindow::update(ScoreContext& context, ScoreEditorTimeline& timeline, std::unique_ptr<Renderer>& renderer)
	{
		const Score& score = context.score;
		float currentTime = getCurrentTime(context, timeline);
		float noteSpeed = std::clamp(config.previewNoteSpeed, 1.0f, 15.0f);
		float noteSizeScale = std::clamp(config.previewNoteSize, 0.5f, 1.5f);

		// Compute total chart duration for scrub bar
		int maxTick = TICKS_PER_BEAT * 16;
		for (const auto& [_, n] : score.notes)
			maxTick = std::max(maxTick, n.tick);
		for (const auto& wp : score.waypoints)
			maxTick = std::max(maxTick, wp.tick);
		float totalDuration = std::max(1.0f, accumulateDuration(maxTick, TICKS_PER_BEAT, score.tempoChanges) + 2.0f);

		// Reserve space for the two-row bottom controls bar (scrub bar + settings row)
		float controlsH = ImGui::GetFrameHeightWithSpacing() * 2.0f + 12.0f;
		ImVec2 availTotal = ImGui::GetContentRegionAvail();
		ImVec2 stageAvail(availTotal.x, std::max(64.0f, availTotal.y - controlsH));
		ImVec2 origin = ImGui::GetCursorScreenPos();

		StageLayout stage = computeStageLayout(origin, stageAvail);
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->PushClipRect(stage.canvasMin, stage.canvasMax, true);

		// 1. Aurora night-sky background gradient
		dl->AddRectFilledMultiColor(
			stage.canvasMin, stage.canvasMax,
			IM_COL32(6, 12, 26, 255),
			IM_COL32(8, 16, 32, 255),
			IM_COL32(10, 32, 54, 255),
			IM_COL32(16, 18, 48, 255)
		);

		dl->AddCircleFilled(
			ImVec2(stage.portal.x, stage.portal.y + stage.arcRadius * 0.55f),
			stage.stageW * 0.42f,
			IM_COL32(30, 125, 165, 22), 48
		);
		dl->AddCircleFilled(
			ImVec2(stage.portal.x + stage.stageW * 0.22f, stage.portal.y + stage.arcRadius * 0.35f),
			stage.stageW * 0.28f,
			IM_COL32(40, 190, 165, 18), 40
		);

		float pxScale = stage.stageH / 720.0f;

		// 2. Curved white judgment arc spanning the 9 main receptors (-4..+4)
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

		// 3. Draw 9 glowing receptors (-4, -3, -2, -1, 0, +1, +2, +3, +4)
		float scaledReceptorR = stage.receptorRadius * noteSizeScale;
		for (int rIdx = -4; rIdx <= 4; ++rIdx)
		{
			ImVec2 pt = stage.receptorPos(static_cast<float>(rIdx));
			if (config.previewShowGuides)
			{
				dl->AddLine(stage.portal, pt, IM_COL32(150, 200, 255, 36), 1.5f * pxScale);
			}
			dl->AddCircleFilled(pt, scaledReceptorR * 1.25f, IM_COL32(220, 240, 255, 26), 32);
			dl->AddCircle(pt, scaledReceptorR, IM_COL32(245, 250, 255, 195), 32, 2.8f * pxScale);
			dl->AddCircleFilled(pt, scaledReceptorR * 0.48f, IM_COL32(255, 255, 240, 235), 24);
			dl->AddCircleFilled(pt, scaledReceptorR * 0.68f, IM_COL32(255, 255, 230, 72), 24);
		}

		// 4. Compile GroupTimelines for all active (layer_id, sublayer_id) pairs
		std::unordered_map<uint64_t, GroupTimeline> groupCache;
		auto getGroup = [&](int layerId, int sublayerId) -> const GroupTimeline& {
			uint64_t key = makeGroupKey(layerId, sublayerId);
			auto it = groupCache.find(key);
			if (it == groupCache.end())
			{
				it = groupCache.emplace(key, buildGroupTimeline(score, layerId, sublayerId)).first;
			}
			return it->second;
		};

		float approachTime = std::max(0.18f, 7.5f / std::max(0.5f, noteSpeed));

		struct ComputedNote
		{
			const Note* note;
			float noteTime;
			float sonolusLane;
			float progress;
			float distFrac;
			float alpha;
			ImVec2 pos;
			float radius;
		};

		std::unordered_map<int, ComputedNote> computedNotes;
		computedNotes.reserve(score.notes.size());

		int totalComboNotes = 0;
		int currentCombo = 0;

		struct HitEffect
		{
			ImVec2 pos;
			float age;
			int noteId;
			bool isFlick;
			bool isHold;
		};
		std::vector<HitEffect> hitEffects;

		for (const auto& [id, note] : score.notes)
		{
			const bool isHidden = (note.getStepType() == HoldStepType::Hidden);
			float noteTime = accumulateDuration(note.tick, TICKS_PER_BEAT, score.tempoChanges);

			if (!isHidden)
			{
				++totalComboNotes;
				if (noteTime <= currentTime + EPS)
				{
					++currentCombo;
					float age = currentTime - noteTime;
					if (age >= 0.0f && age <= 0.30f)
					{
						float effLane = editorLaneToSonolusLane(getEffectiveNoteLane(note, score));
						hitEffects.push_back({
							stage.receptorPos(effLane),
							age,
							id,
							note.isFlick(),
							note.isHold(score.holdNotes)
						});
					}
				}
			}

			const auto& group = getGroup(note.layer_id, note.sublayer_id);
			float noteScaled = group.evaluateScaledTime(noteTime, true);
			float currScaled = group.evaluateScaledTime(currentTime, false);
			float scaledRemaining = noteScaled - currScaled;
			float progress = 1.0f - (scaledRemaining / approachTime);

			float effLane = editorLaneToSonolusLane(getEffectiveNoteLane(note, score));
			float distFrac = approachDistanceFactor(progress);
			float alpha = group.evaluateOpacity(currentTime, false);
			ImVec2 pos = stage.pointAt(effLane, distFrac);
			float radius = approachNoteRadius(progress, stage.receptorRadius, noteSizeScale);

			computedNotes.emplace(id, ComputedNote{ &note, noteTime, effLane, progress, distFrac, alpha, pos, radius });
		}

		// 5. Draw upgraded hit burst + sparkle particle effects on receptors
		for (const auto& fx : hitEffects)
		{
			float norm = std::clamp(fx.age / 0.30f, 0.0f, 1.0f);
			float easeOut = 1.0f - (1.0f - norm) * (1.0f - norm);
			float fade = 1.0f - norm;

			int rCol = fx.isFlick ? 255 : (fx.isHold ? 85 : 85);
			int gCol = fx.isFlick ? 95  : (fx.isHold ? 245 : 190);
			int bCol = fx.isFlick ? 165 : (fx.isHold ? 185 : 255);

			// Soft expanding glow & concentric ripple rings
			float outerR = scaledReceptorR * (1.0f + 1.05f * easeOut);
			float innerR = scaledReceptorR * (0.92f + 0.55f * easeOut);
			dl->AddCircleFilled(fx.pos, scaledReceptorR * (1.15f * fade), IM_COL32(rCol, gCol, bCol, static_cast<int>(85 * fade)), 28);
			dl->AddCircle(fx.pos, outerR, IM_COL32(rCol, gCol, bCol, static_cast<int>(210 * fade)), 32, (4.0f * fade + 1.0f) * pxScale);
			dl->AddCircle(fx.pos, innerR, IM_COL32(255, 255, 255, static_cast<int>(190 * fade)), 28, (2.2f * fade + 0.8f) * pxScale);

			// Burst of small sparkling 4-point stars radiating outward
			constexpr int NUM_SPARKLES = 6;
			float baseSeed = static_cast<float>((fx.noteId * 73) % 360) * (PI / 180.0f);
			for (int k = 0; k < NUM_SPARKLES; ++k)
			{
				float ang = baseSeed + (static_cast<float>(k) / NUM_SPARKLES) * 2.0f * PI + norm * 0.45f;
				float speedMul = 0.85f + 0.35f * static_cast<float>((fx.noteId + k * 3) % 3);
				float dist = scaledReceptorR * (0.65f + 1.45f * easeOut * speedMul);
				ImVec2 spPos(fx.pos.x + std::cos(ang) * dist, fx.pos.y + std::sin(ang) * dist);
				float starR = (5.0f + 4.0f * fade) * pxScale * noteSizeScale;
				ImU32 starCol = (k % 2 == 0)
					? IM_COL32(rCol, gCol, bCol, static_cast<int>(235 * fade))
					: IM_COL32(255, 255, 255, static_cast<int>(235 * fade));
				drawSparkleStar(dl, spPos, starR, ang, starCol);
			}
		}

		// 6. Draw Smooth, Seamless Hold Connectors (shared-vertex mitered ribbon strips)
		for (const auto& [holdId, hold] : score.holdNotes)
		{
			auto startIt = computedNotes.find(hold.hold_start.ID);
			auto endIt = computedNotes.find(hold.hold_end.ID);
			if (startIt == computedNotes.end() || endIt == computedNotes.end())
				continue;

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

			const auto& group = getGroup(startIt->second.note->layer_id, startIt->second.note->sublayer_id);
			float connAlpha = group.evaluateOpacity(currentTime, true);
			if (connAlpha <= 0.01f)
				continue;

			ImU32 outerRibbonCol = IM_COL32(215, 234, 255, static_cast<int>(105 * connAlpha));
			ImU32 innerCoreCol   = IM_COL32(242, 250, 255, static_cast<int>(65 * connAlpha));
			ImU32 borderCol      = IM_COL32(255, 255, 255, static_cast<int>(175 * connAlpha));

			for (size_t i = 0; i + 1 < chain.size(); ++i)
			{
				const ComputedNote* c1 = chain[i];
				const ComputedNote* c2 = chain[i + 1];

				if (c1->noteTime < currentTime && c2->noteTime < currentTime)
					continue;
				if (c1->progress <= 0.0f && c2->progress <= 0.0f)
					continue;
				if (c1->progress >= 1.0f && c2->progress >= 1.0f && c1->noteTime <= currentTime && c2->noteTime <= currentTime)
					continue;

				float pA = c1->progress;
				float lA = c1->sonolusLane;
				float pB = c2->progress;
				float lB = c2->sonolusLane;
				bool isActiveHeld = false;

				if (c1->noteTime <= currentTime && c2->noteTime > currentTime)
				{
					float timeFrac = (currentTime - c1->noteTime) / std::max(EPS, c2->noteTime - c1->noteTime);
					pA = 1.0f;
					lA = std::lerp(c1->sonolusLane, c2->sonolusLane, std::clamp(timeFrac, 0.0f, 1.0f));
					isActiveHeld = true;
				}

				if (pA < 0.0f && pB > 0.0f)
				{
					float frac = (0.0f - pA) / (pB - pA);
					pA = 0.0f;
					lA = std::lerp(lA, lB, frac);
				}
				if (pB < 0.0f && pA > 0.0f)
				{
					float frac = (0.0f - pB) / (pA - pB);
					pB = 0.0f;
					lB = std::lerp(lB, lA, frac);
				}

				pA = std::clamp(pA, 0.0f, 1.0f);
				pB = std::clamp(pB, 0.0f, 1.0f);
				if (std::abs(pA - pB) < 1e-4f && std::abs(lA - lB) < 1e-4f)
					continue;

				bool isStraight = std::abs(lA - lB) < 1e-3f;
				int subdivs = isStraight ? 8 : 24;

				std::vector<ImVec2> spine(subdivs + 1);
				std::vector<float> halfWidths(subdivs + 1);
				for (int s = 0; s <= subdivs; ++s)
				{
					float u = static_cast<float>(s) / static_cast<float>(subdivs);
					float ps = std::lerp(pA, pB, u);
					float ls = std::lerp(lA, lB, u);
					float ds = approachDistanceFactor(ps);
					spine[s] = stage.pointAt(ls, ds);
					halfWidths[s] = approachNoteRadius(ps, stage.receptorRadius, noteSizeScale) * 0.80f;
				}

				// Compute smooth averaged normals at each spine vertex so consecutive quads share exact vertices
				std::vector<ImVec2> leftOuter(subdivs + 1);
				std::vector<ImVec2> rightOuter(subdivs + 1);
				std::vector<ImVec2> leftInner(subdivs + 1);
				std::vector<ImVec2> rightInner(subdivs + 1);

				for (int s = 0; s <= subdivs; ++s)
				{
					ImVec2 dir(0.0f, 0.0f);
					if (s > 0)
					{
						float dx = spine[s].x - spine[s - 1].x;
						float dy = spine[s].y - spine[s - 1].y;
						float l = std::sqrt(dx * dx + dy * dy);
						if (l > 1e-4f) { dir.x += dx / l; dir.y += dy / l; }
					}
					if (s < subdivs)
					{
						float dx = spine[s + 1].x - spine[s].x;
						float dy = spine[s + 1].y - spine[s].y;
						float l = std::sqrt(dx * dx + dy * dy);
						if (l > 1e-4f) { dir.x += dx / l; dir.y += dy / l; }
					}
					float dLen = std::sqrt(dir.x * dir.x + dir.y * dir.y);
					float nx = (dLen > 1e-4f) ? (-dir.y / dLen) : 1.0f;
					float ny = (dLen > 1e-4f) ? (dir.x / dLen) : 0.0f;

					float w = halfWidths[s];
					float wi = w * 0.52f;
					leftOuter[s]  = ImVec2(spine[s].x + nx * w,  spine[s].y + ny * w);
					rightOuter[s] = ImVec2(spine[s].x - nx * w,  spine[s].y - ny * w);
					leftInner[s]  = ImVec2(spine[s].x + nx * wi, spine[s].y + ny * wi);
					rightInner[s] = ImVec2(spine[s].x - nx * wi, spine[s].y - ny * wi);
				}

				for (int s = 0; s < subdivs; ++s)
				{
					dl->AddQuadFilled(leftOuter[s], rightOuter[s], rightOuter[s + 1], leftOuter[s + 1], outerRibbonCol);
					dl->AddQuadFilled(leftInner[s], rightInner[s], rightInner[s + 1], leftInner[s + 1], innerCoreCol);
				}

				// Continuous anti-aliased edge borders (zero per-segment seams!)
				dl->AddPolyline(leftOuter.data(), static_cast<int>(leftOuter.size()), borderCol, 0, 1.8f * pxScale);
				dl->AddPolyline(rightOuter.data(), static_cast<int>(rightOuter.size()), borderCol, 0, 1.8f * pxScale);

				// Subtle active hold glow on the judgment arc while holding
				if (isActiveHeld)
				{
					ImVec2 headPos = stage.receptorPos(lA);
					dl->AddCircleFilled(headPos, scaledReceptorR * 0.90f, IM_COL32(85, 240, 195, static_cast<int>(90 * connAlpha)), 24);
					dl->AddCircle(headPos, scaledReceptorR * 1.08f, IM_COL32(180, 255, 235, static_cast<int>(200 * connAlpha)), 28, 2.5f * pxScale);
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
			if (cn.noteTime < currentTime - 0.02f)
				continue;
			if (cn.progress < 0.0f || cn.progress > 1.02f)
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

		// 8. Draw Notes using Preview Noteskin (back-to-front by progress)
		std::sort(visibleNotes.begin(), visibleNotes.end(), [](const ComputedNote* a, const ComputedNote* b) {
			return a->progress < b->progress;
		});

		for (const ComputedNote* cn : visibleNotes)
		{
			const Note& note = *cn->note;
			int alphaByte = static_cast<int>(std::clamp(cn->alpha, 0.0f, 1.0f) * 255.0f);
			ImU32 tint = IM_COL32(255, 255, 255, alphaByte);

			const Texture& tex = resolvePreviewNoteTexture(note);
			if (tex.getID() != 0)
			{
				float halfSz = cn->radius * 1.18f;
				if (note.getType() == NoteType::HoldMid && !note.isFlick())
					halfSz *= 0.85f;

				ImVec2 pMin(cn->pos.x - halfSz, cn->pos.y - halfSz);
				ImVec2 pMax(cn->pos.x + halfSz, cn->pos.y + halfSz);
				dl->AddImage(static_cast<ImTextureID>(tex.getID()), pMin, pMax, ImVec2(0, 0), ImVec2(1, 1), tint);
			}
			else
			{
				float r = cn->radius;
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
					float hr = (note.getType() == NoteType::HoldMid) ? r * 0.72f : r;
					dl->AddCircleFilled(cn->pos, hr, IM_COL32(40, 210, 155, alphaByte), 28);
					dl->AddCircle(cn->pos, hr, IM_COL32(235, 255, 245, alphaByte), 28, 2.8f * pxScale);
				}
				else
				{
					dl->AddCircleFilled(cn->pos, r, IM_COL32(35, 140, 255, alphaByte), 28);
					dl->AddCircle(cn->pos, r, IM_COL32(235, 245, 255, alphaByte), 28, 3.0f * pxScale);
				}
			}
		}

		// 9. Top-center spawn portal (drawn over newly spawning notes so they emerge cleanly from inside)
		dl->AddCircleFilled(stage.portal, stage.portalRadius * 1.42f, IM_COL32(200, 225, 255, 32), 40);
		dl->AddCircle(stage.portal, stage.portalRadius * 1.24f, IM_COL32(215, 230, 250, 140), 40, 2.0f * pxScale);
		dl->AddCircleFilled(stage.portal, stage.portalRadius, IM_COL32(5, 8, 16, 255), 40);
		dl->AddCircle(stage.portal, stage.portalRadius, IM_COL32(245, 250, 255, 235), 40, 3.5f * pxScale);
		dl->AddCircle(stage.portal, stage.portalRadius * 0.82f, IM_COL32(190, 220, 255, 120), 36, 1.8f * pxScale);

		// 10. Clean HUD Overlay (Large Combo on upper-right; NO HP bar, NO PERFECT popup)
		if (currentCombo > 0)
		{
			ImFont* font = ImGui::GetFont();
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

			// Soft drop shadow + crisp white large combo count
			dl->AddText(font, comboNumSize, ImVec2(numPos.x + 2.5f * pxScale, numPos.y + 2.5f * pxScale), IM_COL32(0, 0, 0, 175), comboNumBuf);
			dl->AddText(font, comboNumSize, numPos, IM_COL32(248, 252, 255, 245), comboNumBuf);

			dl->AddText(font, comboLblSize, ImVec2(lblPos.x + 1.5f * pxScale, lblPos.y + 1.5f * pxScale), IM_COL32(0, 0, 0, 165), comboLbl);
			dl->AddText(font, comboLblSize, lblPos, IM_COL32(215, 232, 255, 225), comboLbl);
		}

		dl->PopClipRect();
		ImGui::Dummy(stageAvail);

		// 11. Bottom Playback Bar (Row 1: Play/Pause, Stop, Time, Scrub Slider with Waypoint Markers)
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
			timeline.stopPlaying(context);
		}
		ImGui::PopID();
		ImGui::SameLine();

		char curBuf[24], totBuf[24];
		formatTimeMinSec(currentTime, curBuf, sizeof(curBuf));
		formatTimeMinSec(totalDuration, totBuf, sizeof(totBuf));
		ImGui::Text("%s / %s", curBuf, totBuf);
		ImGui::SameLine();

		// Scrub slider filling remaining width of row 1
		float scrubW = std::max(100.0f, ImGui::GetContentRegionAvail().x);
		ImGui::SetNextItemWidth(scrubW);
		float scrubTime = currentTime;
		bool scrubbed = ImGui::SliderFloat("##prev_scrub", &scrubTime, 0.0f, totalDuration, "");

		// Overlay Waypoint Markers onto the progress slider with hover tooltips & click-to-jump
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

			// Vertical tick line + small diamond cap on the slider track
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
			ImGui::BeginTooltip();
			ImGui::Text("%s (%s)", wp.waypoint_name.c_str(), wpTimeBuf);
			ImGui::EndTooltip();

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

		// Row 2: Persistent Preview Settings (Speed, Note Size, Preview Noteskin, Guides)
		ImGui::SetNextItemWidth(135.0f);
		ImGui::SliderFloat("##preview_speed", &config.previewNoteSpeed, 1.0f, 15.0f, "Speed: %.1f");
		ImGui::SameLine();

		float sizePct = config.previewNoteSize * 100.0f;
		ImGui::SetNextItemWidth(145.0f);
		if (ImGui::SliderFloat("##preview_note_size", &sizePct, 50.0f, 150.0f, "Note Size: %.0f%%"))
		{
			config.previewNoteSize = std::clamp(sizePct / 100.0f, 0.5f, 1.5f);
		}
		ImGui::SameLine();

		ImGui::SetNextItemWidth(160.0f);
		if (ImGui::Combo("##preview_noteskin",
		                 &config.previewNoteskinIndex,
		                 ResourceManager::noteskinNamesPtrs.data(),
		                 static_cast<int>(ResourceManager::noteskinCount)))
		{
			config.previewNoteskinIndex = std::clamp(config.previewNoteskinIndex, 0, static_cast<int>(ResourceManager::noteskinCount) - 1);
			ResourceManager::loadPreviewNoteskin(Application::getAppDir(), ResourceManager::noteskinNames[config.previewNoteskinIndex]);
		}
		ImGui::SameLine();

		ImGui::Checkbox("Guides", &config.previewShowGuides);
	}
}
