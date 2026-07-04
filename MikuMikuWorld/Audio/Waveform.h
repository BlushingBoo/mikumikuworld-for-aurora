/*
    Mostly taken from https://github.com/samyuu/PeepoDrumKit/blob/master/src/audio/audio_waveform.h
    with modifications to fit the current audio engine
*/

#pragma once

#include <limits>
#include <vector>

namespace Audio
{
	constexpr int16_t averageTwoInt16Samples(const int16_t a, const int16_t b)
	{
		return static_cast<int16_t>((static_cast<int32_t>(a) + static_cast<int32_t>(b)) / 2);
	}

	constexpr int16_t int16_t_max = std::numeric_limits<int16_t>::max();

	class WaveformMip
	{
	  public:
		size_t powerOfTwoSampleCount{};
		double secondsPerSample{};
		double samplesPerSecond{};
		std::vector<int16_t> absoluteSamples;

		double getDuration() const;

		int16_t getSampleAtIndex(const size_t index) const;

		int16_t linearSampleAtSeconds(const double seconds) const;

		float averageNormalizedSampleInTimeRange(const double startTime, const double endTime) const;

		void clear();
	};

	class WaveformMipChain
	{
	  public:
		static constexpr size_t maxMipLevels{ 24 };
		static constexpr size_t minMipSamples{ 256 };

		WaveformMip mips[maxMipLevels]{};
		double durationInSeconds{};

		bool isEmpty() const;

		void clear();

		int getUsedMipCount() const;

		const WaveformMip& findClosestMip(const double secondsPerPixel) const;

		float getAmplitudeAt(const WaveformMip& mip, const double seconds, const double secondsPerPixel) const;

		void generateMipChainsFromSampleBuffer(const SoundBuffer& audioData, const uint32_t channelIndex);
	};
}
