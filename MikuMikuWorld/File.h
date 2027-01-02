#pragma once

#include <chrono>
#include <unordered_map>
#include <string>
#include <vector>

#include "Constants.h"

using namespace std::string_literals;

namespace IO
{
	class File
	{
		FILE *stream;
		std::string filename;

		public:
		File(const std::wstring &filename, const wchar_t *mode);
		File(const std::string &filename, const char *mode);
		File();
		~File();

		static std::string getFilename(const std::string &filename);
		static std::string getFileExtension(const std::string &filename);
		static std::string getFilenameWithoutExtension(const std::string &filename);
		static std::string getFilepath(const std::string &filename);
		static std::string fixPath(const std::string &path);
		static bool exists(const std::string &path);
		static bool exists(const std::wstring &path);

		void open(const std::wstring &filename, const wchar_t *mode);
		void open(const std::string &filename, const char *mode);
		std::chrono::time_point<std::chrono::system_clock> getLastWriteTime() const;
		void close();
		void flush();

		std::vector<uint8_t> readAllBytes();
		std::string readLine() const;
		std::vector<std::string> readAllLines() const;
		std::string readAllText() const;
		void write(const std::string &str);
		void writeLine(const std::string line);
		void writeAllLines(const std::vector<std::string> &lines);
		bool isEndofFile() const;
	};

	enum class FileDialogResult : uint8_t
	{
		Error,
		Cancel,
		OK
	};

	enum class DialogType : uint8_t
	{
		Open,
		Save
	};

	enum class DialogSelectType : uint8_t
	{
		File,
		Folder
	};

	struct FileDialogFilter
	{
		std::string filterName;
		std::string filterType;
	};

	class FileDialog
	{
		static constexpr const char *ALL_FILES_DISPLAY_NAME{"All Files"};
		static constexpr const char *ALL_FILES_FILTER_VALUE{"*.*"};

		/// @brief The list of file filters per file open/save dialog
		inline static const std::unordered_map<std::string, std::vector<FileDialogFilter>> FILE_FILTERS{
			{"Save Chart", {{"Aurora Score Files (*.gz)", "*"s + MikuMikuWorld::AURORA_EXTENSION}, {ALL_FILES_DISPLAY_NAME, ALL_FILES_FILTER_VALUE}}},
			{"Open Chart", {{"Aurora Score Files (*.gz)", "*"s + MikuMikuWorld::AURORA_EXTENSION}, {ALL_FILES_DISPLAY_NAME, ALL_FILES_FILTER_VALUE}}},
			{"Open Audio File", {{"Audio Files", "*.mp3;*.wav;*.flac;*.ogg;*.opus"}, {ALL_FILES_DISPLAY_NAME, ALL_FILES_FILTER_VALUE}}},
			{"Save Song", {{"Audio Files", "*.mp3;*.wav;*.flac;*.ogg;*.opus"}, {ALL_FILES_DISPLAY_NAME, ALL_FILES_FILTER_VALUE}}},
			{"Choose Folder", {}},
			{"Open Image File", {{"Image Files", "*.jpg;*.jpeg;*.png"}, {ALL_FILES_DISPLAY_NAME, ALL_FILES_FILTER_VALUE}}},
			{"Export Preview Video", {{"MP4 Video (*.mp4)", "*.mp4"}, {ALL_FILES_DISPLAY_NAME, ALL_FILES_FILTER_VALUE}}},
		};

		FileDialogResult showFileDialog(DialogType type, DialogSelectType selectType);

		public:

		std::string title;
		std::vector<FileDialogFilter> filters;
		std::string inputFilename;
		std::string outputFilename;
		std::string defaultExtension;
		std::string initialDirectory;
		uint32_t filterIndex = 0;
		void *parentWindowHandle = nullptr;

		/// @brief Create a new instance of a file open/save dialog
		/// @param t The title of the dialog
		/// @param p The parent window of the dialog
		constexpr FileDialog(std::string_view t, void *const p)
			: title(t)
			, parentWindowHandle(p)
		{
			filters = FILE_FILTERS.at(title);
		}

		FileDialogResult openFile();
		FileDialogResult saveFile();
		FileDialogResult openFolder();
	};
}
