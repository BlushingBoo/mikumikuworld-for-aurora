#pragma once

#include <array>
#include <memory>
#include <vector>

#include "Sound.h"

namespace Audio
{
	class AudioManager
	{
		ma_engine engine;
		ma_sound music;
		ma_sound_group musicGroup;
		ma_sound_group soundEffectsGroup;
		std::vector<SoundEffectProfile> sounds;
		std::unique_ptr<SoundPool> metronomeStrong;
		std::unique_ptr<SoundPool> metronomeWeak;

		// Offset from chart time in seconds
		float musicOffset{ 0.0f };

		float masterVolume{ 1.0f };
		float musicVolume{ 1.0f };
		float soundEffectsVolume{ 1.0f };
		float metronomeVolume{ 0.8f };

		float playbackSpeed{ 1.0f };
		size_t soundEffectsProfileIndex{ 0 };

		float lastPlaybackTime{};

	  public:
		SoundBuffer musicBuffer;
		std::vector<SoundInstance> debugSounds;

		void initializeAudioEngine();
		void uninitializeAudioEngine();
		void syncAudioEngineTimer();
		void startEngine();
		void stopEngine();
		bool isEngineStarted() const;

		uint32_t getDeviceSampleRate() const;
		uint32_t getDeviceChannelCount() const;
		float getDeviceLatency() const;
		float getAudioEngineAbsoluteTime() const;

		void loadSoundEffects();
		MikuMikuWorld::Result loadMusic(const std::string& filename);

		void setMasterVolume(const float volume);
		float getMasterVolume() const;

		void setMusicVolume(const float volume);
		float getMusicVolume() const;

		void setSoundEffectsVolume(const float volume);
		float getSoundEffectsVolume() const;

		void setMetronomeVolume(const float volume);
		float getMetronomeVolume() const;

		void setPlaybackSpeed(const float speed, const float currentTime);
		auto getPlaybackSpeed() const;

		void playMusic(const float currentTime);
		void stopMusic();
		void seekMusic(const float time);
		void setMusicOffset(const float currentTime, const float offset);
		float getMusicPosition();
		float getMusicLength();
		float getMusicOffset() const;
		float getMusicEndTime();
		bool isMusicInitialized() const;
		bool isMusicAtEnd() const;
		void disposeMusic();

		void playSoundEffect(const std::string_view name, const float start, const float end, const float currentTime);
		void stopSoundEffects(const bool all);
		auto isSoundPlaying(const std::string_view name) const;

		size_t getSoundEffectsProfileIndex() const;
		void setSoundEffectsProfileIndex(const size_t index);

		auto getLastPlaybackTime() const;
		void setLastPlaybackTime(const float time);

		using SoundPoolPair = std::pair<std::string_view, std::unique_ptr<SoundPool>>;
	};
}