#pragma once

#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#define STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>
#include <miniaudio.h>

#include "../Utilities.h"

using namespace std::string_view_literals;

namespace Audio
{
	extern size_t soundEffectsProfileCount;
	extern std::vector<std::string> soundEffectsProfileNames;
	extern std::vector<const char*> soundEffectsProfileNamesPtrs;

	enum SoundFlags : uint8_t
	{
		NONE = 0,
		LOOP = 1 << 0,
		EXTENDABLE = 1 << 1
	};

	DECLARE_ENUM_FLAG_OPERATORS(SoundFlags)

	constexpr ma_uint32 maSoundFlagsDefault = MA_SOUND_FLAG_NO_PITCH | 
		                                      MA_SOUND_FLAG_NO_SPATIALIZATION;
	constexpr ma_uint32 maSoundFlagsDecodeAsync = MA_SOUND_FLAG_NO_PITCH |
	                                              MA_SOUND_FLAG_NO_SPATIALIZATION |
	                                              MA_SOUND_FLAG_DECODE | 
		                                          MA_SOUND_FLAG_ASYNC;

	struct SoundBuffer
	{
		std::string name;
		int16_t* samples{nullptr};
		ma_format sampleFormat{ ma_format_unknown };
		ma_uint32 sampleRate{};
		ma_uint32 channelCount{};
		ma_uint64 frameCount{};
		ma_audio_buffer buffer{};

		ma_uint32 effectiveSampleRate{};

		SoundBuffer() = default;
		~SoundBuffer() { dispose(); }

		void initialize(const std::string& name,
						const ma_uint32 sampleRate,
						const ma_uint32 channelCount,
						const ma_uint64 frameCount,
						int16_t * const samples);
		void dispose();

		bool isValid() const;
	};

	constexpr std::array supportedFileFormats = 
	{
		".mp3"sv, 
		".wav"sv, 
		".flac"sv,
		".ogg"sv, 
		".opus"sv, 
	};

	MikuMikuWorld::Result decodeAudioFile(const std::string filename, SoundBuffer& sound);
	bool isSupportedFileFormat(const std::string_view& fileExtension);

	struct SoundInstance
	{
		std::string name;
		ma_sound source;
		float lastStartTime{};
		float lastEndTime{};

		// The absolute start time in seconds
		float absoluteStart{};

		// The absolute end time in seconds
		float absoluteEnd{};

		inline void play() { ma_sound_start(&source); }
		inline void stop() { ma_sound_stop(&source); }
		inline void seek(const uint64_t frame) { ma_sound_seek_to_pcm_frame(&source, frame); }
		inline auto isPlaying() const { return ma_sound_is_playing(&source); }

		uint64_t getCurrentFrame();

		uint64_t getLengthInFrames();

		float getCurrentTime();

		float getDuration();

		void extendDuration(const float currentTime, const float newAbsoluteEnd, const float timeScale);
	};

	class SoundPool
	{
	  public:
		static constexpr int poolSize{ 24 };
		std::array<SoundInstance, poolSize> pool;
		SoundFlags flags{};

		ma_uint64 getDurationInFrames() const;
		float getDurationInSeconds() const;

		void setLoopTime(const ma_uint64 startFrames, const ma_uint64 endFrames);
		bool isLooping() const;

		void setVolume(const float volume);
		float getVolume() const;

		void extendInstanceDuration(SoundInstance& instance, const float newEndTime);
		void play(const float start, const float end);
		void stopAll();

		bool isPlaying(const SoundInstance& soundInstance) const;
		bool isAnyPlaying() const;

		void initialize(const std::string& name, 
						const std::string& path, 
						ma_engine * const engine,
		                ma_sound_group * const group, 
						const SoundFlags flags);
		void initialize(const std::string& path, 
						ma_engine * const engine, 
						ma_sound_group * const group,
						const SoundFlags flags);
		void initialize(SoundBuffer& sound, 
						ma_engine * const engine,
						ma_sound_group * const group,
						const SoundFlags flags);
		void dispose();

		std::string getName() const;
		int getCurrentIndex() const;

	  private:
		float volume{ 1.0f };
		int currentIndex{ 0 };

		std::string name;
	};

	struct SoundEffectProfile
	{
		std::string name;
		std::unordered_map<std::string_view, std::unique_ptr<SoundPool>> pool;

		SoundEffectProfile() = default;
		SoundEffectProfile(SoundEffectProfile&&) noexcept = default;
		SoundEffectProfile& operator=(SoundEffectProfile&&) noexcept = default;

		SoundEffectProfile(const SoundEffectProfile&) = delete;
		SoundEffectProfile& operator=(const SoundEffectProfile&) = delete;
	};
}