#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace MikuMikuWorld
{
	struct SonolusDownloadResult
	{
		bool succeeded{ false };
		bool cancelled{ false };
		std::string errorMessage;
		std::string title;
		std::string sanitizedTitle;
		std::string artists;
		bool hasRating{ false };
		std::string rating; // e.g. "28", "31" from item.rating
		std::string detectedAudioExt;   // e.g. ".mp3", ".ogg", ".opus", ".flac", ".wav", ".m4a", ".aac", ".webm", ".aiff", or ".bin"
		std::string detectedAudioLabel; // e.g. "MP3 Audio", "Ogg Vorbis Audio", "Opus Audio", etc.
		bool audioSupportedByEditor{ true };
		std::vector<uint8_t> bgmBytes;
		std::vector<uint8_t> dataBytes; // guaranteed valid gzip (.gz) bytes

		// Optional cover/thumbnail asset
		bool hasCover{ false };
		std::string coverExt;   // e.g. ".png", ".jpg", ".webp", ".bmp"
		std::string coverLabel; // e.g. "PNG Image", "JPEG Image"
		std::vector<uint8_t> coverBytes;

		// Optional background asset + unpacked BackgroundConfiguration (blur & mask)
		bool hasBackground{ false };
		std::string bgExt;
		std::string bgLabel;
		std::vector<uint8_t> bgBytes;
		bool hasBgConfig{ false };
		float bgBlur{ 0.20f };                     // [0.0f, 1.0f]
		float bgMask[4]{ 0.0f, 0.0f, 0.0f, 0.0f }; // RGBA [0.0f, 1.0f]
	};

	struct SonolusImportedFiles
	{
		std::string chartPath;
		std::string bgmPath;
		std::string coverPath;   // non-empty only if user saved the optional cover
		std::string bgImagePath; // non-empty only if user saved the optional background
		bool hasRating{ false };
		std::string rating;
		bool hasBgConfig{ false };
		float bgBlur{ 0.20f };
		float bgMask[4]{ 0.0f, 0.0f, 0.0f, 0.0f };
	};

	class SonolusImporter
	{
	  private:
		std::thread workerThread;
		std::atomic<bool> cancelRequested{ false };
		std::atomic<bool> isFetching{ false };
		std::atomic<bool> workerDone{ false };

		std::mutex statusMutex;
		std::string statusText;
		std::string lastMessage;
		bool lastMessageIsError{ false };

		SonolusDownloadResult pendingResult{};

		void setStatus(const std::string& text);
		std::string getStatus();
		void startDownload(const std::string& rawUrl);
		void joinWorker();

	  public:
		bool openModal{ false };
		std::string urlInput;

		SonolusImporter() = default;
		~SonolusImporter();
		SonolusImporter(const SonolusImporter&) = delete;
		SonolusImporter& operator=(const SonolusImporter&) = delete;

		void shutdown();

		// Renders the "Load from Sonolus" modal dialog.
		// Returns true when download succeeded, both required save dialogs (BGM & .gz)
		// returned OK, and files were written to disk successfully. Optional cover/background
		// dialogs may be cancelled individually to skip those assets.
		bool updateModal(SonolusImportedFiles& outFiles);
	};
}
