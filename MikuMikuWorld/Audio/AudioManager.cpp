#include <execution>
#include <filesystem>
#include <cctype>
#include <algorithm>

#include "../Application.h"
#include "AudioManager.h"
#include "../IO.h"
#include "../UI.h"

#undef STB_VORBIS_HEADER_ONLY

namespace Audio
{
	namespace mmw = MikuMikuWorld;

	size_t soundEffectsProfileCount = 2;
	std::vector<std::string> soundEffectsProfileNames = { "SE 01", "SE 02" };
	std::vector<const char*> soundEffectsProfileNamesPtrs = { "SE 01", "SE 02" };

	void AudioManager::initializeAudioEngine()
	{
		std::string err = "";
		ma_result result = MA_SUCCESS;

		try
		{
			result = ma_engine_init(nullptr, &engine);
			if (result != MA_SUCCESS)
			{
				err = "FATAL: Failed to start audio engine. Aborting.\n";
				throw(result);
			}

			result = ma_sound_group_init(&engine, maSoundFlagsDefault, nullptr, &musicGroup);
			if (result != MA_SUCCESS)
			{
				err = "FATAL: Failed to initialize music sound group. Aborting.\n";
				throw(result);
			}

			result = ma_sound_group_init(&engine, maSoundFlagsDefault, nullptr, &soundEffectsGroup);
			if (result != MA_SUCCESS)
			{
				err = "FATAL: Failed to initialize sound effects sound group. Aborting.\n";
				throw(result);
			}
		}
		catch (ma_result)
		{
			err.append(ma_result_description(result));
			IO::messageBox(APP_NAME,
						   err,
						   IO::MessageBoxButtons::Ok,
						   IO::MessageBoxIcon::Error);

			exit(result);
		}
	}

	void AudioManager::startEngine() 
	{
		ma_engine_start(&engine); 
	}

	void AudioManager::stopEngine()
	{
		ma_engine_stop(&engine); 
	}

	bool AudioManager::isEngineStarted() const
	{
		return ma_device_get_state(engine.pDevice) == ma_device_state_started;
	}

	void AudioManager::loadSoundEffects()
	{
		constexpr size_t soundEffectsCount = sizeof(mmw::SE_NAMES) / sizeof(const char*);
		constexpr std::array<SoundFlags, soundEffectsCount> soundEffectsFlags = {
			// Default set  (perfect, flick, tick, connect)
			NONE, NONE, NONE, LOOP | EXTENDABLE,
			// Alt2 set     (perfect2, flick2, tick2, connect2)
			NONE, NONE, NONE, LOOP | EXTENDABLE,
			// Alt3 set     (perfect3, flick3, tick3, connect3)
			NONE, NONE, NONE, LOOP | EXTENDABLE,
			// Alt4 set     (perfect4, flick4, tick4, connect4)
			NONE, NONE, NONE, LOOP | EXTENDABLE,
		};

		constexpr std::array<float, soundEffectsCount> soundEffectsVolumes = {
			// Default set
			0.75f, 0.75f, 0.90f, 0.70f,
			// Alt2 set
			0.75f, 0.75f, 0.90f, 0.70f,
			// Alt3 set
			0.75f, 0.75f, 0.90f, 0.70f,
			// Alt4 set
			0.75f, 0.75f, 0.90f, 0.70f,
		};

		std::string soundEffectsDir = mmw::Application::getAppDir() + "res\\sound";
		std::vector<std::string> foundPacks;
		if (std::filesystem::exists(soundEffectsDir))
		{
			for (const auto& entry : std::filesystem::directory_iterator(soundEffectsDir))
			{
				if (entry.is_directory())
				{
					std::string folderName = entry.path().filename().string();
					foundPacks.push_back(folderName);
				}
			}
		}

		std::sort(foundPacks.begin(), foundPacks.end());

		if (foundPacks.empty())
		{
			foundPacks.push_back("01");
			foundPacks.push_back("02");
		}

		soundEffectsProfileCount = foundPacks.size();
		soundEffectsProfileNames.clear();
		soundEffectsProfileNamesPtrs.clear();
		for (const auto& pack : foundPacks)
		{
			soundEffectsProfileNames.push_back(pack);
		}

		for (const auto& name : soundEffectsProfileNames)
		{
			soundEffectsProfileNamesPtrs.push_back(name.c_str());
		}

		sounds.resize(soundEffectsProfileCount);
		debugSounds.resize(soundEffectsCount * soundEffectsProfileCount);

		for (size_t index = 0; index < soundEffectsProfileCount; index++)
		{
			std::string folderName = foundPacks[index];
			std::string path = mmw::Application::getAppDir() + "res\\sound\\" + folderName + "\\";
			sounds[index].pool.reserve(soundEffectsCount);
			for (size_t i = 0; i < soundEffectsCount; ++i)
				sounds[index].pool.emplace(std::move(SoundPoolPair(mmw::SE_NAMES[i], std::make_unique<SoundPool>())));

			std::for_each(std::execution::par, sounds[index].pool.begin(), sounds[index].pool.end(), [&](auto& s)
			{
				std::string filename = path + s.first.data() + ".mp3";
				size_t soundNameIndex = mmw::findArrayItem(s.first.data(), mmw::SE_NAMES, mmw::arrayLength(mmw::SE_NAMES));

				std::string name{};
				if (mmw::isArrayIndexInBounds(soundNameIndex, mmw::SE_NAMES))
					name = IO::formatString("%s_%s", 
											mmw::SE_NAMES[soundNameIndex],
					                        folderName.c_str());

				s.second->initialize(name, 
									filename, 
									&engine,
									&soundEffectsGroup,
				                    soundEffectsFlags[soundNameIndex]);
				s.second->setVolume(soundEffectsVolumes[soundNameIndex]);

				SoundInstance& debugSound = debugSounds[soundNameIndex + (index * soundEffectsCount)];
				debugSound.name = name;

				ma_sound_init_from_file_w(&engine,
										IO::mbToWideStr(filename).c_str(),
				                        maSoundFlagsDecodeAsync, 
										&soundEffectsGroup,
				                        nullptr, 
										&debugSound.source);
			});

			// Adjust hold SE loop times for gapless playback
			for (const char* connectSE : {mmw::SE_CONNECT, mmw::SE_CONNECT2, mmw::SE_CONNECT3, mmw::SE_CONNECT4})
			{
				if (sounds[index].pool.count(connectSE))
				{
					ma_uint64 holdDuration = sounds[index].pool[connectSE]->getDurationInFrames();
					sounds[index].pool[connectSE]->setLoopTime(3000, holdDuration - 3000);
				}
			}
		}

		std::string strongFile = mmw::Application::getAppDir() + "res\\sound\\Metronome-Strong.ogg";
		std::string weakFile = mmw::Application::getAppDir() + "res\\sound\\Metronome-Weak.ogg";

		metronomeStrong = std::make_unique<SoundPool>();
		metronomeStrong->initialize(mmw::SE_METRONOME_STRONG, strongFile, &engine, &soundEffectsGroup, NONE);
		metronomeStrong->setVolume(metronomeVolume);

		metronomeWeak = std::make_unique<SoundPool>();
		metronomeWeak->initialize(mmw::SE_METRONOME_WEAK, weakFile, &engine, &soundEffectsGroup, NONE);
		metronomeWeak->setVolume(metronomeVolume);
	}

	void AudioManager::uninitializeAudioEngine()
	{
		disposeMusic();
		for (size_t index = 0; index < soundEffectsProfileCount; index++)
		{
			for (auto& [name, sound] : sounds[index].pool)
				sound->dispose();

			sounds[index].pool.clear();
		}
		sounds.clear();

		if (metronomeStrong)
		{
			metronomeStrong->dispose();
			metronomeStrong.reset();
		}
		if (metronomeWeak)
		{
			metronomeWeak->dispose();
			metronomeWeak.reset();
		}

		ma_engine_uninit(&engine);
	}

	mmw::Result AudioManager::loadMusic(const std::string& filename)
	{
		disposeMusic();
		auto result = decodeAudioFile(filename, musicBuffer);
		if (result.isOk())
		{
			// We want to always enable pitch here for miniaudio's resampler to work with playback speed
			ma_sound_init_from_data_source(&engine, 
										   &musicBuffer.buffer,
			                               MA_SOUND_FLAG_NO_SPATIALIZATION,
										   &musicGroup, 
										   &music);

			// Sync
			setPlaybackSpeed(playbackSpeed, 0);
		}

		return result;
	}

	void AudioManager::playMusic(const float currentTime)
	{
		if (!musicBuffer.isValid()) return;
		ma_uint64 length{};
		ma_sound_get_length_in_pcm_frames(&music, &length);

		// Negative time means the sound is midways
		float time = musicOffset - currentTime;

		// Starting past the music end
		if (time * musicBuffer.sampleRate * -1 > length)
			return;

		ma_sound_set_start_time_in_milliseconds(&music, std::max(0.0f, time * 1000));
		ma_sound_start(&music);
	}

	void AudioManager::stopMusic() 
	{
		if (!musicBuffer.isValid()) return;
		ma_sound_stop(&music);
	}

	void AudioManager::setMusicOffset(const float currentTime, const float offset)
	{
		if (!musicBuffer.isValid()) return;
		musicOffset = offset / 1000.0f;
		float seekTime = currentTime - musicOffset;
		ma_sound_seek_to_pcm_frame(&music, seekTime * musicBuffer.sampleRate);

		float start = getAudioEngineAbsoluteTime() + musicOffset - currentTime;
		ma_sound_set_start_time_in_milliseconds(&music, std::max(0.0f, start * 1000));
	}

	float AudioManager::getMusicPosition()
	{
		if (!musicBuffer.isValid()) return 0.0f;
		float cursor{};
		ma_sound_get_cursor_in_seconds(&music, &cursor);

		return cursor;
	}

	float AudioManager::getMusicLength()
	{
		if (!musicBuffer.isValid()) return 0.0f;
		float length{};
		ma_sound_get_length_in_seconds(&music, &length);

		return length;
	}

	void AudioManager::disposeMusic()
	{
		if (musicBuffer.isValid())
		{
			ma_sound_stop(&music);
			ma_sound_uninit(&music);
			musicBuffer.dispose();
		}
	}

	void AudioManager::seekMusic(const float time)
	{
		if (!musicBuffer.isValid()) return;
		ma_uint64 seekFrame = (time - musicOffset) * musicBuffer.sampleRate;
		ma_sound_seek_to_pcm_frame(&music, seekFrame);

		ma_uint64 length{};
		ma_result lengthResult = ma_sound_get_length_in_pcm_frames(&music, &length);
		if (lengthResult != MA_SUCCESS)
			return;

		if (seekFrame > length)
		{
			// Seeking beyond the sound's length
			music.atEnd = true;
		}
		else if (ma_sound_at_end(&music) && seekFrame < length)
		{
			// Sound reached the end but sought to an earlier frame
			music.atEnd = false;
		}
	}

	float AudioManager::getMasterVolume() const 
	{
		return masterVolume; 
	}

	void AudioManager::setMasterVolume(const float volume)
	{
		masterVolume = volume;
		ma_engine_set_volume(&engine, volume);
	}

	float AudioManager::getMusicVolume() const 
	{
		return musicVolume;
	}

	void AudioManager::setMusicVolume(const float volume)
	{
		musicVolume = volume;
		ma_sound_group_set_volume(&musicGroup, volume);
	}

	float AudioManager::getSoundEffectsVolume() const 
	{
		return soundEffectsVolume;
	}

	void AudioManager::setSoundEffectsVolume(const float volume)
	{
		soundEffectsVolume = volume;
		ma_sound_group_set_volume(&soundEffectsGroup, volume);
	}

	float AudioManager::getMetronomeVolume() const
	{
		return metronomeVolume;
	}

	void AudioManager::setMetronomeVolume(const float volume)
	{
		metronomeVolume = volume;
		if (metronomeStrong) metronomeStrong->setVolume(volume);
		if (metronomeWeak) metronomeWeak->setVolume(volume);
	}

	auto AudioManager::getPlaybackSpeed() const
	{
		return playbackSpeed;
	}

	void AudioManager::setPlaybackSpeed(const float speed, const float currentTime)
	{
		playbackSpeed = speed;
		if (!musicBuffer.isValid()) return;

		musicBuffer.effectiveSampleRate = static_cast<ma_uint32>(speed * musicBuffer.sampleRate);
		ma_sound_set_pitch(&music, speed);

		// Adjust timing of extendable sounds
		for (auto& [name, sound] : sounds[soundEffectsProfileIndex].pool)
		{
			if ((sound->flags & EXTENDABLE) != 0)
			{
				for (auto& instance : sound->pool)
				{
					if (instance.isPlaying())
						instance.extendDuration(currentTime, instance.absoluteEnd, speed);
				}
			}
		}
	}

	void AudioManager::playSoundEffect(const std::string_view name, 
									   const float start, 
									   const float end,
									   const float currentTime)
	{
		SoundPool* soundPool = nullptr;
		if (name == mmw::SE_METRONOME_STRONG)
		{
			soundPool = metronomeStrong.get();
		}
		else if (name == mmw::SE_METRONOME_WEAK)
		{
			soundPool = metronomeWeak.get();
		}
		else if (sounds[soundEffectsProfileIndex].pool.find(name) != sounds[soundEffectsProfileIndex].pool.end())
		{
			soundPool = sounds[soundEffectsProfileIndex].pool.at(name).get();
		}

		if (!soundPool)
			return;

		const float absoluteStart = start + lastPlaybackTime;
		float absoluteEnd = end + lastPlaybackTime;
		const int poolIndex = soundPool->getCurrentIndex();

		if (soundPool->flags & SoundFlags::EXTENDABLE)
		{
			// We want to re-use the currently playing instance
			SoundInstance& currentInstance = soundPool->pool[poolIndex];

			// If the start time is immediate, the source's time is effectively 0 and the sound
			// isn't marked playing yet
			const bool isCurrentInstancePlaying = ma_sound_is_playing(&currentInstance.source) ||
			                                      (currentInstance.lastStartTime != 0.0f &&
			                                       getAudioEngineAbsoluteTime() < currentInstance.lastEndTime);

			const bool isNewSoundWithinOldRange =
			    mmw::isWithinRange(absoluteStart, 
								   currentInstance.absoluteStart,
								   currentInstance.absoluteEnd) &&
			    mmw::isWithinRange(absoluteEnd, 
								   currentInstance.absoluteStart,
								   currentInstance.absoluteEnd);

			if (isNewSoundWithinOldRange && isCurrentInstancePlaying)
			{
				return;
			}

			if (isCurrentInstancePlaying && absoluteEnd > currentInstance.absoluteEnd)
			{
				currentInstance.extendDuration(currentTime, absoluteEnd, playbackSpeed);
				return;
			}

			// Hold segments of the same frame come in no particular order. If this one starts before
			// the one that's already scheduled, start from here but don't cut the later end short.
			if (isCurrentInstancePlaying)
			{
				absoluteEnd = std::max(absoluteEnd, currentInstance.absoluteEnd);
			}
		}

		// Sounds are scheduled slightly ahead of their start, so the end has to be counted from the current time
		// like in extendDuration. Counting it from the start ends the sound too early, right when its next
		// segment is due to extend it.
		const float scaledEnd = ((absoluteEnd - currentTime) / playbackSpeed) + getAudioEngineAbsoluteTime();

		soundPool->pool[poolIndex].absoluteStart = absoluteStart;
		soundPool->pool[poolIndex].absoluteEnd = absoluteEnd;
		soundPool->play(start, end == -1 ? end : scaledEnd);
	}

	void AudioManager::stopSoundEffects(const bool all)
	{
		if (all)
		{
			for (size_t index = 0; index < soundEffectsProfileCount; index++)
				for (auto& [se, sound] : sounds[index].pool)
					sound->stopAll();

			if (metronomeStrong) metronomeStrong->stopAll();
			if (metronomeWeak) metronomeWeak->stopAll();
		}
		else
		{
			for (const char* connectSE : {mmw::SE_CONNECT, mmw::SE_CONNECT2, mmw::SE_CONNECT3, mmw::SE_CONNECT4})
				sounds[soundEffectsProfileIndex].pool[connectSE]->stopAll();

			// Also stop any scheduled sounds
			for (size_t index = 0; index < soundEffectsProfileCount; index++)
			{
				for (auto& [se, sound] : sounds[index].pool)
				{
					for (auto& instance : sound->pool)
					{
						ma_uint64 cursor{};
						ma_sound_get_cursor_in_pcm_frames(&instance.source, &cursor);
						if (cursor <= 0)
							ma_sound_stop(&instance.source);
					}
				}
			}

			if (metronomeStrong)
			{
				for (auto& instance : metronomeStrong->pool)
				{
					ma_uint64 cursor{};
					ma_sound_get_cursor_in_pcm_frames(&instance.source, &cursor);
					if (cursor <= 0)
						ma_sound_stop(&instance.source);
				}
			}
			if (metronomeWeak)
			{
				for (auto& instance : metronomeWeak->pool)
				{
					ma_uint64 cursor{};
					ma_sound_get_cursor_in_pcm_frames(&instance.source, &cursor);
					if (cursor <= 0)
						ma_sound_stop(&instance.source);
				}
			}
		}
	}

	uint32_t AudioManager::getDeviceChannelCount() const
	{
		return engine.pDevice->playback.channels;
	}

	float AudioManager::getDeviceLatency() const
	{
		return engine.pDevice->playback.internalPeriodSizeInFrames /
		       static_cast<float>(engine.pDevice->playback.internalSampleRate);
	}

	uint32_t AudioManager::getDeviceSampleRate() const
	{
		return engine.pDevice->playback.internalSampleRate;
	}

	float AudioManager::getAudioEngineAbsoluteTime() const
	{
		return static_cast<float>(ma_engine_get_time_in_milliseconds(&engine)) / 1000.0f;
	}

	float AudioManager::getMusicOffset() const { return musicOffset; }

	float AudioManager::getMusicEndTime()
	{
		float length = 0.0f;
		ma_sound_get_length_in_seconds(&music, &length);

		return length + musicOffset;
	}

	void AudioManager::syncAudioEngineTimer()
	{
		ma_engine_set_time(&engine, 0); 
	}

	bool AudioManager::isMusicInitialized() const
	{
		return musicBuffer.isValid(); 
	}

	bool AudioManager::isMusicAtEnd() const
	{ 
		if (!musicBuffer.isValid()) return false;
		return ma_sound_at_end(&music); 
	}

	auto AudioManager::isSoundPlaying(const std::string_view name) const
	{
		if (sounds[soundEffectsProfileIndex].pool.find(name) == sounds[soundEffectsProfileIndex].pool.end())
			return false;

		return sounds[soundEffectsProfileIndex].pool.at(name)->isAnyPlaying();
	}

	size_t AudioManager::getSoundEffectsProfileIndex() const
	{
		return soundEffectsProfileIndex; 
	}

	void AudioManager::setSoundEffectsProfileIndex(const size_t index)
	{
		soundEffectsProfileIndex = index;
	}

	auto AudioManager::getLastPlaybackTime() const
	{
		return lastPlaybackTime; 
	}

	void AudioManager::setLastPlaybackTime(const float time)
	{
		lastPlaybackTime = time;
	}
}
