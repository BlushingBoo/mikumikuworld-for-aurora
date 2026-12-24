#include <algorithm>
#include <cstring>

#include "../IO.h"
#include "../File.h"

#define MINIAUDIO_IMPLEMENTATION
#include "Sound.h"
#include <opusfile.h>

namespace Audio
{
	namespace mmw = MikuMikuWorld;

	void SoundBuffer::initialize(const std::string& name, 
								 const ma_uint32 sampleRate,
								 const ma_uint32 channelCount,
								 const ma_uint64 frameCount,
								 int16_t * const samples)
	{
		this->name = name;
		this->sampleFormat = ma_format_s16;
		this->channelCount = channelCount;
		this->frameCount = frameCount;
		this->sampleRate = sampleRate;
		this->samples = samples;
		this->effectiveSampleRate = sampleRate;

		ma_audio_buffer_config bufferConfig = ma_audio_buffer_config_init(this->sampleFormat, 
																		  channelCount, 
																		  frameCount, 
																		  this->samples, 
																		  nullptr);
		bufferConfig.sampleRate = sampleRate;
		ma_audio_buffer_init(&bufferConfig, &buffer);
	}

	void SoundBuffer::dispose()
	{
		name.clear();
		ma_audio_buffer_uninit(&buffer);
		if (samples)
		{
			free(samples);
			samples = nullptr;
		}

		sampleFormat = ma_format_unknown;
		sampleRate = 0;
		channelCount = 0;
		frameCount = 0;
		effectiveSampleRate = 0;
	}

	bool SoundBuffer::isValid() const
	{
		return samples != nullptr && 
			sampleRate > 0 && 
			frameCount > 0;
	}

	mmw::Result decodeAudioFile(const std::string filename, SoundBuffer& sound)
	{
		if (!IO::File::exists(filename))
			return mmw::Result(mmw::ResultStatus::Error, "File not found");

		std::string fileExtension = IO::File::getFileExtension(filename);
		std::transform(fileExtension.begin(), fileExtension.end(), fileExtension.begin(),
		               ::tolower);

		if (!isSupportedFileFormat(fileExtension))
			return mmw::Result(mmw::ResultStatus::Error, "Unsupported file format");

		std::string nameWithoutExtension = IO::File::getFilenameWithoutExtension(filename);
		std::wstring wFilename = IO::mbToWideStr(filename);

		IO::File f(wFilename, L"rb");
		std::vector<uint8_t> bytes = f.readAllBytes();
		f.close();

		// Detect actual container format by magic bytes (handles e.g. WAV/OGG/FLAC files named .mp3)
		std::string detectedFormat = fileExtension;
		if (bytes.size() >= 12 &&
			bytes[0] == 'R' && bytes[1] == 'I' && bytes[2] == 'F' && bytes[3] == 'F' &&
			bytes[8] == 'W' && bytes[9] == 'A' && bytes[10] == 'V' && bytes[11] == 'E')
		{
			detectedFormat = ".wav";
		}
		else if (bytes.size() >= 4 &&
			bytes[0] == 'f' && bytes[1] == 'L' && bytes[2] == 'a' && bytes[3] == 'C')
		{
			detectedFormat = ".flac";
		}
		else if (bytes.size() >= 4 &&
			bytes[0] == 'O' && bytes[1] == 'g' && bytes[2] == 'g' && bytes[3] == 'S')
		{
			bool isOpus = false;
			const size_t scanLimit = std::min<size_t>(bytes.size(), 96);
			for (size_t i = 0; i + 8 <= scanLimit; ++i)
			{
				if (std::memcmp(bytes.data() + i, "OpusHead", 8) == 0)
				{
					isOpus = true;
					break;
				}
			}
			detectedFormat = isOpus ? ".opus" : ".ogg";
		}

		if (detectedFormat == ".mp3")
		{
			ma_dr_mp3_config mp3Config{};
			uint64_t frameCount{};
			int16_t * const samples = ma_dr_mp3_open_memory_and_read_pcm_frames_s16(bytes.data(), 
																					bytes.size(), 
																					&mp3Config, 
																					&frameCount, 
																					nullptr);
			if (samples == nullptr)
				return mmw::Result(mmw::ResultStatus::Error, "Failed to decode mp3");

			sound.initialize(nameWithoutExtension, 
							 mp3Config.sampleRate, 
							 mp3Config.channels,
			                 frameCount, 
							 samples);
			return mmw::Result::Ok();
		}
		else if (detectedFormat == ".wav")
		{
			uint32_t channels{};
			uint32_t sampleRate{};
			uint64_t frameCount{};
			int16_t* samples = ma_dr_wav_open_memory_and_read_pcm_frames_s16(bytes.data(), 
																			 bytes.size(), 
																			 &channels, 
																			 &sampleRate, 
																			 &frameCount, 
																			 nullptr);
			if (samples == nullptr)
				return mmw::Result(mmw::ResultStatus::Error, "Failed to decode wav");

			sound.initialize(nameWithoutExtension, 
							 sampleRate, 
							 channels, 
							 frameCount, 
							 samples);
			return mmw::Result::Ok();
		}
		else if (detectedFormat == ".flac")
		{
			uint32_t channels{};
			uint32_t sampleRate{};
			uint64_t frameCount{};
			int16_t* samples = ma_dr_flac_open_memory_and_read_pcm_frames_s16(bytes.data(), 
																			  bytes.size(), 
																			  &channels, 
																			  &sampleRate, 
																			  &frameCount, 
																			  nullptr);
			if (samples == nullptr)
				return mmw::Result(mmw::ResultStatus::Error, "Failed to decode flac");

			sound.initialize(nameWithoutExtension, 
							 sampleRate, 
							 channels, 
							 frameCount, 
							 samples);
			return mmw::Result::Ok();
		}
		else if (detectedFormat == ".ogg")
		{
			int32_t channels{};
			int32_t sampleRate{};
			int16_t* samples;
			int32_t frameCount = stb_vorbis_decode_memory(bytes.data(), 
														  bytes.size(),
														  &channels,
			                                              &sampleRate, 
														  &samples);
			if (samples == nullptr)
				return mmw::Result(mmw::ResultStatus::Error, "Failed to decode ogg vorbis");

			sound.initialize(nameWithoutExtension, 
							 sampleRate, 
							 channels, 
							 frameCount, 
							 samples);
			return mmw::Result::Ok();
		}
		else if (detectedFormat == ".opus")
		{
			int error;
			OggOpusFile* of = op_open_memory(bytes.data(), bytes.size(), &error);
			if (!of)
			{
				return mmw::Result(mmw::ResultStatus::Error, "Failed to open opus memory stream");
			}

			int channels = op_channel_count(of, -1);
			int sampleRate = 48000;

			ogg_int64_t totalSamples = op_pcm_total(of, -1);
			if (totalSamples < 0)
			{
				op_free(of);
				return mmw::Result(mmw::ResultStatus::Error, "Failed to query total opus samples");
			}

			int64_t frameCount = totalSamples;
			int16_t* samples = (int16_t*)malloc(frameCount * channels * sizeof(int16_t));
			if (!samples)
			{
				op_free(of);
				return mmw::Result(mmw::ResultStatus::Error, "Failed to allocate memory for decoded opus samples");
			}

			int64_t totalFramesRead = 0;
			int li = 0;
			while (totalFramesRead < frameCount)
			{
				int read_samples = op_read(of, samples + totalFramesRead * channels, (frameCount - totalFramesRead) * channels, &li);
				if (read_samples == 0)
				{
					break;
				}
				else if (read_samples < 0)
				{
					free(samples);
					op_free(of);
					return mmw::Result(mmw::ResultStatus::Error, "Error decoding opus stream");
				}
				totalFramesRead += read_samples;
			}

			op_free(of);

			sound.initialize(nameWithoutExtension, 
							 sampleRate, 
							 channels, 
							 totalFramesRead, 
							 samples);
			return mmw::Result::Ok();
		}

		// Getting here should mean an unsupported file format
		return mmw::Result(mmw::ResultStatus::Error, "Unsupported file format");
	}

	bool isSupportedFileFormat(const std::string_view& fileExtension)
	{
		return std::find(supportedFileFormats.begin(), supportedFileFormats.end(), fileExtension) !=
		       supportedFileFormats.end();
	}

	ma_uint64 SoundPool::getDurationInFrames() const
	{
		ma_uint64 length{};
		ma_data_source_get_length_in_pcm_frames(pool[0].source.pDataSource, &length);

		return length;
	}

	float SoundPool::getDurationInSeconds() const
	{
		float length{};
		ma_data_source_get_length_in_seconds(pool[0].source.pDataSource, &length);

		return length;
	}

	void SoundPool::setLoopTime(const ma_uint64 startFrames, const ma_uint64 endFrames)
	{
		for (auto& instance : pool)
			ma_data_source_set_loop_point_in_pcm_frames(instance.source.pDataSource,
														startFrames,
			                                            endFrames);
	}

	bool SoundPool::isLooping() const 
	{
		return flags & SoundFlags::LOOP;
	}

	void SoundPool::setVolume(const float volume)
	{
		for (auto& instance : pool)
			ma_sound_set_volume(&instance.source, volume);
	}

	float SoundPool::getVolume() const 
	{
		return ma_sound_get_volume(&pool[0].source); 
	}

	void SoundPool::initialize(const std::string& path,
							   ma_engine * const engine, 
							   ma_sound_group * const group,
							   const SoundFlags flags)
	{
		std::wstring wPath = IO::mbToWideStr(path);
		for (int i = 0; i < pool.size(); i++)
		{
			ma_result result = ma_sound_init_from_file_w(engine, 
														 wPath.c_str(), 
														 maSoundFlagsDecodeAsync, 
														 group, 
														 NULL, 
														 &pool[i].source);
			if (flags & SoundFlags::LOOP)
				ma_sound_set_looping(&pool[i].source, true);
		}

		this->flags = flags;
		currentIndex = 0;
	}

	void SoundPool::initialize(const std::string& name, 
							   const std::string& path, 
							   ma_engine * const engine,
	                           ma_sound_group * const group, 
							   const SoundFlags flags)
	{
		this->name = name;
		initialize(path, engine, group, flags);
	}

	void SoundPool::initialize(SoundBuffer& sound, 
							   ma_engine * const engine, 
							   ma_sound_group * const group,
	                           SoundFlags flags)
	{
		for (int i = 0; i < pool.size(); i++)
		{
			ma_result result = ma_sound_init_from_data_source(engine, 
															  &sound.buffer,
															  maSoundFlagsDefault,
															  group,
															  &pool[i].source);

			if (flags & SoundFlags::LOOP)
				ma_sound_set_looping(&pool[i].source, true);
		}

		this->flags = flags;
		currentIndex = 0;
	}

	void SoundPool::dispose()
	{
		for (auto& instance : pool)
			ma_sound_uninit(&instance.source);
	}

	std::string SoundPool::getName() const
	{
		return name;
	}

	int SoundPool::getCurrentIndex() const
	{
		return currentIndex;
	}

	void SoundPool::extendInstanceDuration(SoundInstance& instance, const float newEndTime)
	{
		ma_sound_set_stop_time_in_milliseconds(&instance.source, newEndTime * 1000);
		instance.lastEndTime = newEndTime;
	}

	void SoundPool::play(const float start, const float end)
	{
		SoundInstance& instance = pool[currentIndex];

		instance.seek(0);
		ma_sound_set_start_time_in_milliseconds(&instance.source, start * 1000);

		if (end > -1)
			ma_sound_set_stop_time_in_milliseconds(&instance.source, end * 1000);

		instance.play();
		instance.lastStartTime = start;
		instance.lastEndTime = end;

		if ((flags & SoundFlags::EXTENDABLE) == 0)
			currentIndex = ++currentIndex % pool.size();
	}

	void SoundPool::stopAll()
	{
		for (auto& instance : pool)
		{
			instance.stop();
			instance.lastStartTime = 0;
			instance.lastEndTime = 0;
		}
	}

	bool SoundPool::isPlaying(const SoundInstance& soundInstance) const
	{
		return soundInstance.isPlaying();
	}

	bool SoundPool::isAnyPlaying() const
	{
		return std::any_of(pool.begin(), pool.end(), [this](const SoundInstance& a) 
		{
			return isPlaying(a);
		});
	}
	uint64_t SoundInstance::getCurrentFrame()
	{
		uint64_t frame{};
		ma_sound_get_cursor_in_pcm_frames(&source, &frame);
		return frame;
	}
	uint64_t SoundInstance::getLengthInFrames()
	{
		uint64_t frame{};
		ma_sound_get_length_in_pcm_frames(&source, &frame);
		return frame;
	}
	float SoundInstance::getCurrentTime()
	{
		float time{};
		ma_sound_get_cursor_in_seconds(&source, &time);
		return time;
	}
	float SoundInstance::getDuration()
	{
		float time{};
		ma_sound_get_length_in_seconds(&source, &time);
		return time;
	}
	void SoundInstance::extendDuration(const float currentTime, const float newAbsoluteEnd, const float timeScale)
	{
		const auto engineTime = static_cast<float>(ma_engine_get_time_in_milliseconds(source.engineNode.pEngine)) / 1'000.0f;
		const float duration = newAbsoluteEnd - absoluteStart;
		const float instanceTime = currentTime - absoluteStart;
		const float newEndTime = ((duration - instanceTime) / timeScale) + engineTime;

		absoluteEnd = newAbsoluteEnd;
		lastEndTime = newEndTime;
		ma_sound_set_stop_time_in_milliseconds(&source, newEndTime * 1000);
	}
}
