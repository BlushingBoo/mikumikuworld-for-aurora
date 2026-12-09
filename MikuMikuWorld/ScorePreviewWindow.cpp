#include "ScorePreviewWindow.h"
#include "IconsFontAwesome5.h"
#include "Localization.h"
#include "Tempo.h"
#include "UI.h"
#include "ImGui/imgui.h"
#include <algorithm>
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
		constexpr float ARC_RADIUS_RATIO = 0.790f;
		constexpr float PORTAL_RADIUS_RATIO = 0.064f;
		constexpr float RECEPTOR_RADIUS_RATIO = 0.047f;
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

		// Perspective travel curve: maps linear progress [0, 1] -> radial fraction [0, 1]
		// Guaranteed: f(0) = 0 (portal center), f(1) = 1.0 (exact receptor center!)
		float approachDistanceFactor(float progress)
		{
			float p = std::clamp(progress, 0.0f, 1.0f);
			return std::pow(p, 1.35f);
		}

		float approachNoteRadius(float distFrac, float receptorRadius)
		{
			// Grows smoothly from 0.28x at the portal to 1.00x at the receptor
			return receptorRadius * (0.28f + 0.72f * distFrac);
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
				// Quadratic polynomial passing through (0, v0), (0.5, vm), (1, v1)
				// Integral from 0 to u: v0*u + (-3*v0 + 4*vm - v1)/2 * u^2 + (2*v0 - 4*vm + 2*v1)/3 * u^3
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

		// Find last keyframe with time <= t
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

		// Prepend tick 0 defaults matching Score.cpp:1742-1789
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

		// Collect all unique tick breakpoints (speed changes + tempo changes)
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
			// Simpson's rule (exact for constant, linear, and quadratic speed!)
			cumScaled += ((vA + 4.0f * vM + vB) / 6.0f) * dur;
		}

		gt.endTime = accumulateDuration(breakpoints.back(), TICKS_PER_BEAT, score.tempoChanges);
		gt.endCumScaled = cumScaled;
		gt.endSpeed = combinedSpeedAtRight(breakpoints.back());

		// Collect TimeSkips belonging to this layer/sublayer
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

		// Compute total chart duration for scrub bar
		int maxTick = TICKS_PER_BEAT * 16;
		for (const auto& [_, n] : score.notes)
			maxTick = std::max(maxTick, n.tick);
		float totalDuration = std::max(1.0f, accumulateDuration(maxTick, TICKS_PER_BEAT, score.tempoChanges) + 2.0f);

		// Reserve space for the bottom playback bar
		float controlsH = ImGui::GetFrameHeightWithSpacing() + 8.0f;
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

		// Subtle aurora glow bands behind the arc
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
		// Outer soft glow + crisp inner white arc
		dl->AddPolyline(arcPoints.data(), static_cast<int>(arcPoints.size()), IM_COL32(140, 225, 255, 55), 0, 10.0f * pxScale);
		dl->AddPolyline(arcPoints.data(), static_cast<int>(arcPoints.size()), IM_COL32(235, 245, 255, 220), 0, 3.5f * pxScale);

		// 3. Draw 9 glowing receptors (-4, -3, -2, -1, 0, +1, +2, +3, +4)
		for (int rIdx = -4; rIdx <= 4; ++rIdx)
		{
			ImVec2 pt = stage.receptorPos(static_cast<float>(rIdx));
			if (showGuideLines)
			{
				dl->AddLine(stage.portal, pt, IM_COL32(150, 200, 255, 32), 1.5f * pxScale);
			}
			// Outer diffuse aura
			dl->AddCircleFilled(pt, stage.receptorRadius * 1.30f, IM_COL32(220, 240, 255, 28), 32);
			// Outer ring
			dl->AddCircle(pt, stage.receptorRadius, IM_COL32(245, 250, 255, 195), 32, 2.8f * pxScale);
			// Inner bright core
			dl->AddCircleFilled(pt, stage.receptorRadius * 0.52f, IM_COL32(255, 255, 240, 235), 24);
			dl->AddCircleFilled(pt, stage.receptorRadius * 0.72f, IM_COL32(255, 255, 230, 75), 24);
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

		// Approach duration in scaled seconds (default noteSpeed = 10.0 => 0.75s)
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
		float mostRecentHitDelta = 999.0f;

		struct HitEffect
		{
			ImVec2 pos;
			float age;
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
					if (age >= 0.0f && age < mostRecentHitDelta)
						mostRecentHitDelta = age;

					if (age >= 0.0f && age <= 0.24f)
					{
						float effLane = editorLaneToSonolusLane(getEffectiveNoteLane(note, score));
						hitEffects.push_back({
							stage.receptorPos(effLane),
							age,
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
			float radius = approachNoteRadius(distFrac, stage.receptorRadius);

			computedNotes.emplace(id, ComputedNote{ &note, noteTime, effLane, progress, distFrac, alpha, pos, radius });
		}

		// 5. Draw hit ripples on receptors
		for (const auto& fx : hitEffects)
		{
			float norm = std::clamp(fx.age / 0.24f, 0.0f, 1.0f);
			float fade = 1.0f - norm;
			int a = static_cast<int>(210 * fade);
			float ringR = stage.receptorRadius * (1.0f + 0.85f * norm);
			ImU32 col = fx.isFlick ? IM_COL32(255, 95, 160, a)
			          : fx.isHold  ? IM_COL32(65, 240, 175, a)
			                       : IM_COL32(75, 185, 255, a);
			dl->AddCircle(fx.pos, ringR, col, 28, (4.0f * fade + 1.0f) * pxScale);
			dl->AddCircleFilled(fx.pos, stage.receptorRadius * (0.95f * fade), IM_COL32(255, 255, 255, static_cast<int>(110 * fade)), 24);
		}

		// 6. Draw Hold Connectors (underneath notes)
		for (const auto& [holdId, hold] : score.holdNotes)
		{
			auto startIt = computedNotes.find(hold.hold_start.ID);
			auto endIt = computedNotes.find(hold.hold_end.ID);
			if (startIt == computedNotes.end() || endIt == computedNotes.end())
				continue;

			// Build full chain of hold nodes (including hidden/skipped so connector path is accurate)
			std::vector<const ComputedNote*> chain;
			chain.push_back(&startIt->second);
			for (const auto& step : hold.steps)
			{
				if (step.step_type == HoldStepType::Skip)
					continue; // Skipped steps lie linearly between non-skipped neighbors
				auto sIt = computedNotes.find(step.ID);
				if (sIt != computedNotes.end())
					chain.push_back(&sIt->second);
			}
			chain.push_back(&endIt->second);

			const auto& group = getGroup(startIt->second.note->layer_id, startIt->second.note->sublayer_id);
			float connAlpha = group.evaluateOpacity(currentTime, true);
			if (connAlpha <= 0.01f)
				continue;

			ImU32 ribbonCol = IM_COL32(220, 238, 255, static_cast<int>(125 * connAlpha));
			ImU32 edgeCol = IM_COL32(255, 255, 255, static_cast<int>(165 * connAlpha));

			for (size_t i = 0; i + 1 < chain.size(); ++i)
			{
				const ComputedNote* c1 = chain[i];
				const ComputedNote* c2 = chain[i + 1];

				// If the whole segment is already past the judgment arc or not yet spawned, skip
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

				// Clamp head to judgment arc if currently being held
				if (c1->noteTime <= currentTime && c2->noteTime > currentTime)
				{
					float timeFrac = (currentTime - c1->noteTime) / std::max(EPS, c2->noteTime - c1->noteTime);
					pA = 1.0f;
					lA = std::lerp(c1->sonolusLane, c2->sonolusLane, std::clamp(timeFrac, 0.0f, 1.0f));
				}

				// Clamp endpoints to visible range [0, 1]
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

				// Subdivide into smooth curved quad strips
				constexpr int SUBDIVS = 8;
				for (int s = 0; s < SUBDIVS; ++s)
				{
					float u0 = static_cast<float>(s) / SUBDIVS;
					float u1 = static_cast<float>(s + 1) / SUBDIVS;

					float ps0 = std::lerp(pA, pB, u0);
					float ls0 = std::lerp(lA, lB, u0);
					float ps1 = std::lerp(pA, pB, u1);
					float ls1 = std::lerp(lA, lB, u1);

					float d0 = approachDistanceFactor(ps0);
					float d1 = approachDistanceFactor(ps1);
					ImVec2 pos0 = stage.pointAt(ls0, d0);
					ImVec2 pos1 = stage.pointAt(ls1, d1);

					float w0 = approachNoteRadius(d0, stage.receptorRadius) * 0.72f;
					float w1 = approachNoteRadius(d1, stage.receptorRadius) * 0.72f;

					// Perpendicular vector along segment direction
					float dx = pos1.x - pos0.x;
					float dy = pos1.y - pos0.y;
					float len = std::sqrt(dx * dx + dy * dy);
					if (len < 0.5f)
						continue;
					float nx = -dy / len;
					float ny = dx / len;

					ImVec2 q0(pos0.x + nx * w0, pos0.y + ny * w0);
					ImVec2 q1(pos0.x - nx * w0, pos0.y - ny * w0);
					ImVec2 q2(pos1.x - nx * w1, pos1.y - ny * w1);
					ImVec2 q3(pos1.x + nx * w1, pos1.y + ny * w1);

					dl->AddQuadFilled(q0, q1, q2, q3, ribbonCol);
					dl->AddLine(q0, q3, edgeCol, 1.2f * pxScale);
					dl->AddLine(q1, q2, edgeCol, 1.2f * pxScale);
				}
			}
		}

		// 7. Draw Simultaneous Lines (curved white concentric arcs between simultaneous notes)
		auto isSimlineActive = [&score](const Note& n) {
			const bool isDefault = n.isSimlineDefault(score.holdNotes);
			return n.hasLine ? isDefault : !isDefault;
		};

		// Collect visible notes sorted back-to-front (smaller progress drawn first)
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

		// Draw SimLines between adjacent simultaneous notes in the same (tick, layer, sublayer)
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
				constexpr int SIM_SEGS = 20;
				std::vector<ImVec2> simPts;
				simPts.reserve(SIM_SEGS + 1);
				for (int s = 0; s <= SIM_SEGS; ++s)
				{
					float l = std::lerp(a->sonolusLane, b->sonolusLane, static_cast<float>(s) / SIM_SEGS);
					simPts.push_back(stage.pointAt(l, a->distFrac));
				}
				float thickness = (1.8f + 2.6f * a->distFrac) * pxScale;
				dl->AddPolyline(simPts.data(), static_cast<int>(simPts.size()), simCol, 0, thickness);
			}
		}

		// 8. Draw Notes (back-to-front by progress so closer notes render cleanly on top)
		std::sort(visibleNotes.begin(), visibleNotes.end(), [](const ComputedNote* a, const ComputedNote* b) {
			return a->progress < b->progress;
		});

		for (const ComputedNote* cn : visibleNotes)
		{
			const Note& note = *cn->note;
			int alphaByte = static_cast<int>(std::clamp(cn->alpha, 0.0f, 1.0f) * 255.0f);
			ImU32 tint = IM_COL32(255, 255, 255, alphaByte);

			const Texture& tex = note.getNoteTexture();
			if (tex.getID() != 0)
			{
				// Scale sprite so its visual circle aligns cleanly with the receptor ring at p = 1.0
				float halfSz = cn->radius * 1.18f;
				if (note.getType() == NoteType::HoldMid && !note.isFlick())
					halfSz *= 0.85f;

				ImVec2 pMin(cn->pos.x - halfSz, cn->pos.y - halfSz);
				ImVec2 pMax(cn->pos.x + halfSz, cn->pos.y + halfSz);
				dl->AddImage(static_cast<ImTextureID>(tex.getID()), pMin, pMax, ImVec2(0, 0), ImVec2(1, 1), tint);
			}
			else
			{
				// Crisp vector fallback matching Aurora's look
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

		// 9. Top-center spawn portal (drawn over newly spawning notes so they emerge cleanly from inside!)
		dl->AddCircleFilled(stage.portal, stage.portalRadius * 1.42f, IM_COL32(200, 225, 255, 32), 40);
		dl->AddCircle(stage.portal, stage.portalRadius * 1.24f, IM_COL32(215, 230, 250, 140), 40, 2.0f * pxScale);
		dl->AddCircleFilled(stage.portal, stage.portalRadius, IM_COL32(5, 8, 16, 255), 40);
		dl->AddCircle(stage.portal, stage.portalRadius, IM_COL32(245, 250, 255, 235), 40, 3.5f * pxScale);
		dl->AddCircle(stage.portal, stage.portalRadius * 0.82f, IM_COL32(190, 220, 255, 120), 36, 1.8f * pxScale);

		// 10. HUD Overlay (HP top-left, Combo & % top-right, PERFECT pop above bottom-center receptor)
		{
			char hpBuf[32];
			std::snprintf(hpBuf, sizeof(hpBuf), "HP %d", context.workingData.life);
			ImVec2 hpPos(stage.stageMin.x + 18.0f * pxScale, stage.stageMin.y + 16.0f * pxScale);
			dl->AddRectFilled(
				ImVec2(hpPos.x - 6.0f, hpPos.y - 3.0f),
				ImVec2(hpPos.x + 110.0f * pxScale, hpPos.y + 22.0f * pxScale),
				IM_COL32(15, 20, 32, 185), 4.0f
			);
			dl->AddText(hpPos, IM_COL32(235, 245, 255, 235), hpBuf);

			float pct = (totalComboNotes > 0) ? (100.0f * static_cast<float>(currentCombo) / static_cast<float>(totalComboNotes)) : 0.0f;
			char pctBuf[32];
			std::snprintf(pctBuf, sizeof(pctBuf), "%.1f%%", pct);
			ImVec2 pctSz = ImGui::CalcTextSize(pctBuf);
			dl->AddText(
				ImVec2(stage.stageMin.x + stage.stageW - pctSz.x - 22.0f * pxScale, stage.stageMin.y + 16.0f * pxScale),
				IM_COL32(235, 245, 255, 235), pctBuf
			);

			if (currentCombo > 0)
			{
				char comboBuf[32];
				std::snprintf(comboBuf, sizeof(comboBuf), "%d COMBO", currentCombo);
				ImVec2 comboSz = ImGui::CalcTextSize(comboBuf);
				dl->AddText(
					ImVec2(stage.stageMin.x + stage.stageW - comboSz.x - 22.0f * pxScale, stage.stageMin.y + 40.0f * pxScale),
					IM_COL32(215, 235, 255, 230), comboBuf
				);
			}

			if (mostRecentHitDelta <= 0.35f)
			{
				float fade = 1.0f - (mostRecentHitDelta / 0.35f);
				const char* judgeText = "PERFECT";
				ImVec2 jSz = ImGui::CalcTextSize(judgeText);
				ImVec2 centerRec = stage.receptorPos(0.0f);
				ImVec2 jPos(centerRec.x - jSz.x * 0.5f, centerRec.y - stage.receptorRadius * 2.5f - (1.0f - fade) * 8.0f * pxScale);
				dl->AddText(ImVec2(jPos.x + 1.0f, jPos.y + 1.0f), IM_COL32(0, 0, 0, static_cast<int>(180 * fade)), judgeText);
				dl->AddText(jPos, IM_COL32(235, 250, 255, static_cast<int>(255 * fade)), judgeText);
			}
		}

		dl->PopClipRect();
		ImGui::Dummy(stageAvail);

		// 11. Bottom Playback Controls Bar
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

		// Time readout
		char timeLabel[48];
		std::snprintf(timeLabel, sizeof(timeLabel), "%.2fs / %.2fs", currentTime, totalDuration);
		ImGui::Text("%s", timeLabel);
		ImGui::SameLine();

		// Scrub slider
		float rightControlsW = 240.0f;
		float scrubW = std::max(80.0f, ImGui::GetContentRegionAvail().x - rightControlsW);
		ImGui::SetNextItemWidth(scrubW);
		float scrubTime = currentTime;
		if (ImGui::SliderFloat("##prev_scrub", &scrubTime, 0.0f, totalDuration, ""))
		{
			timeline.seekToTime(context, scrubTime);
		}
		ImGui::SameLine();

		ImGui::SetNextItemWidth(130.0f);
		ImGui::SliderFloat("##preview_speed", &noteSpeed, 1.0f, 15.0f, "Speed: %.1f");
		ImGui::SameLine();
		ImGui::Checkbox("Guides", &showGuideLines);
	}
}
