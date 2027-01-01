#include <algorithm>

#include "Tempo.h"
#include "Constants.h"
#include "Score.h"

namespace MikuMikuWorld
{
	Tempo::Tempo()
		: tick{0}
		, bpm{160}
		, lane{DEFAULT_LANE}
	{
	}

	Tempo::Tempo(int _tick, float _bpm, double _lane)
		: tick{_tick}
		, bpm{_bpm}
		, lane{_lane}
	{
	}

	float beatsPerMeasure(const TimeSignature &t)
	{
		return ((float)t.numerator / (float)t.denominator) * 4.f;
	}

	float ticksToSec(int ticks, int beatTicks, float bpm)
	{
		return ticks * (60.f / bpm / (float)beatTicks);
	}

	int secsToTicks(float secs, int beatTicks, float bpm)
	{
		return secs / (60.f / bpm / (float)beatTicks);
	}

	float accumulateDuration(int tick, int beatTicks, const std::vector<Tempo> &bpms)
	{
		auto total = 0.f;
		int accTicks = 0;
		int lastBPM = 0;

		for (size_t i = 0; i < bpms.size() - 1; ++i)
		{
			lastBPM = i;
			auto ticks = bpms[i + 1].tick - bpms[i].tick;
			if (accTicks + ticks >= tick)
			{
				break;
			}

			accTicks += ticks;
			total += ticksToSec(bpms[i + 1].tick - bpms[i].tick, beatTicks, bpms[i].bpm);
			lastBPM = i + 1;
		}

		total += ticksToSec(tick - bpms[lastBPM].tick, beatTicks, bpms[lastBPM].bpm);

		return total;
	}

	int accumulateTicks(float sec, int beatTicks, const std::vector<Tempo> &bpms)
	{
		int total = 0;
		auto accSecs = 0.f;
		int lastBPM = 0;

		for (size_t i = 0; i < bpms.size() - 1; ++i)
		{
			lastBPM = i;
			auto seconds = ticksToSec(bpms[i + 1].tick - bpms[i].tick, beatTicks, bpms[i].bpm);
			if (accSecs + seconds >= sec)
			{
				break;
			}

			total += secsToTicks(seconds, beatTicks, bpms[i].bpm);
			accSecs += seconds;

			// last tempo is included
			lastBPM = i + 1;
		}

		total += secsToTicks(sec - accSecs, beatTicks, bpms[lastBPM].bpm);

		return total;
	}

	int accumulateMeasures(int tick, int beatTicks, const std::map<int, TimeSignature> &ts)
	{
		if (ts.empty())
		{
			return 0;
		}

		int accTicks = 0;
		int total = 0;
		auto lastSignature = ts.begin();

		for (auto t = ts.begin(); t != std::prev(ts.end()); t = std::next(t))
		{
			lastSignature = t;
			int ticksPerMeasure = beatsPerMeasure(t->second) * beatTicks;
			int measures = std::next(t)->first - t->first;
			int ticks = measures * ticksPerMeasure;

			if (accTicks + ticks >= tick)
			{
				break;
			}

			total += measures;
			accTicks += ticks;
			lastSignature = std::next(t);
		}

		total += (tick - accTicks) / (beatsPerMeasure(lastSignature->second) * beatTicks);
		return total;
	}

	int measureToTicks(int measure, int beatTicks, const std::map<int, TimeSignature> &ts)
	{
		if (ts.empty())
		{
			return 0;
		}

		int accMeasures = 0;
		int total = 0;
		auto lastSignature = ts.begin();

		for (auto t = ts.begin(); t != std::prev(ts.end()); t = std::next(t))
		{
			lastSignature = t;
			int ticksPerMeasure = beatsPerMeasure(t->second) * beatTicks;
			int measures = std::next(t)->first - t->first;
			int ticks = measures * ticksPerMeasure;

			if (accMeasures + measures >= measure)
				break;

			total += ticks;
			accMeasures += measures;
			lastSignature = std::next(t);
		}

		total += (measure - lastSignature->first) * (beatsPerMeasure(lastSignature->second) * beatTicks);

		return total;
	}

	int findTimeSignature(int measure, const std::map<int, TimeSignature> &ts)
	{
		for (auto it = ts.rbegin(); it != ts.rend(); ++it)
		{
			if (it->second.measure <= measure)
				return it->second.measure;
		}

		return 0;
	}

	int findHighSpeedChange(const int tick,
							const std::unordered_map<int, SpeedChange> &speedChanges,
							const int selectedLayer)
	{
		std::vector<std::pair<int, SpeedChange>> currentLayerSpeedChanges;
		for (auto &[i, sc] : speedChanges)
		{
			if (selectedLayer != -1 &&
				sc.layer_id != selectedLayer)
			{
				continue;
			}
			if (sc.sublayer_id != 0)
			{
				continue;
			}
			currentLayerSpeedChanges.push_back(std::pair(i, sc));
		}
		std::ranges::sort(currentLayerSpeedChanges,
						  [](const auto &a, const auto &b)
		{
			return a.second.tick < b.second.tick;
		});
		for (auto it = currentLayerSpeedChanges.crbegin(); it != currentLayerSpeedChanges.crend(); ++it)
		{
			if (it->second.tick <= tick)
			{
				return it->first;
			}
		}

		return -1;
	}

	const Tempo &getTempoAt(int tick, const std::vector<Tempo> &tempos)
	{
		for (auto it = tempos.rbegin(); it != tempos.rend(); ++it)
		{
			if (it->tick <= tick)
			{
				return *it;
			}
		}

		return tempos[0];
	}

	int snapTick(int tick, int div)
	{
		const int subDivision = TICKS_PER_BEAT / (static_cast<float>(div) / 4);
		if (subDivision <= 0)
			return std::max(tick, 0);

		const int remainingTicks = tick % subDivision;

		tick -= remainingTicks;
		if (remainingTicks >= subDivision / 2)
			tick += subDivision;

		return std::max(tick, 0);
	}

	float getSpeedAt(const int tick,
					 const std::unordered_map<int, SpeedChange> &speedChanges,
					 const int selectedLayer)
	{
		std::vector<SpeedChange> currentLayerSpeedChanges;
		for (auto &[i, sc] : speedChanges)
		{
			if (selectedLayer != -1 && sc.layer_id != selectedLayer)
			{
				continue;
			}
			if (sc.sublayer_id != 0)
			{
				continue;
			}
			currentLayerSpeedChanges.push_back(sc);
		}

		if (currentLayerSpeedChanges.empty())
		{
			return 1.0f;
		}

		std::ranges::sort(currentLayerSpeedChanges,
						  [](const auto &a, const auto &b)
		{
			return a.tick < b.tick;
		});

		const SpeedChange *curr = nullptr;
		const SpeedChange *next = nullptr;
		for (size_t i = 0; i < currentLayerSpeedChanges.size(); ++i)
		{
			if (currentLayerSpeedChanges[i].tick <= tick)
			{
				curr = &currentLayerSpeedChanges[i];
				if (i + 1 < currentLayerSpeedChanges.size())
				{
					next = &currentLayerSpeedChanges[i + 1];
				}
				else
				{
					next = nullptr;
				}
			}
		}

		if (!curr)
		{
			return currentLayerSpeedChanges[0].speed;
		}

		if (curr->interpolation && next)
		{
			float ratio = (float)(tick - curr->tick) / (float)(next->tick - curr->tick);
			float s = std::lerp(curr->speed, next->speed, ratio);
			s = std::round(s * 1000.0f) / 1000.0f;
			if (std::abs(s) < 1e-6f) s = 0.0f;
			return s;
		}

		float s = curr->speed;
		if (std::abs(s) < 1e-6f) s = 0.0f;
		return s;
	}
}
