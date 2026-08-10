#include <algorithm>
#include <cstdio>
#include <iostream>
#include <filesystem>
#include <chrono>

#ifdef _WIN32
#include <Windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "portable-file-dialogs.h"

#include "File.h"
#include "IO.h"

namespace IO
{
	File::File(const std::wstring& filename, const wchar_t* mode)
	{
		stream = NULL;
		open(filename, mode);
	}

	File::File(const std::string& filename, const char* mode)
	{
		stream = NULL;
		open(filename, mode);
	}

	File::File() 
	{
		stream = NULL; 
	}

	File::~File()
	{
		close(); 
	}

	void File::open(const std::wstring& filename, const wchar_t* mode)
	{
		if (stream)
			close();

#ifdef _WIN32
		stream = _wfopen(filename.c_str(), mode);
#else
		std::string mbFilename = wideStringToMb(filename);
		std::string mbMode = "";
		const wchar_t* m = mode;
		while (m && *m)
		{
			mbMode += (char)*m++;
		}
		stream = fopen(mbFilename.c_str(), mbMode.c_str());
#endif
		if (!stream)
			std::wcerr << L"Failed to open file: " << filename << std::endl;
	}

	void File::open(const std::string& filename, const char* mode)
	{
		std::wstring wFileName = mbToWideStr(filename);
		std::wstring wMode(mode, mode + strlen(mode));
		open(wFileName, wMode.c_str());
	}

	void File::close()
	{
		if (stream)
		{
			fclose(stream);
			stream = NULL;
		}
	}

	void File::flush()
	{
		if (stream)
			fflush(stream);
	}

	std::chrono::time_point<std::chrono::system_clock> File::getLastWriteTime() const
	{
		struct stat fileStat;
#ifdef _WIN32
		fstat(_fileno(stream), &fileStat);
#else
		fstat(fileno(stream), &fileStat);
#endif
		auto time = fileStat.st_mtime;

		return std::chrono::system_clock::from_time_t(time);
	}

	std::vector<uint8_t> File::readAllBytes()
	{
		fseek(stream, 0, SEEK_END);
		size_t size = ftell(stream);
		fseek(stream, 0, SEEK_SET);

		std::vector<uint8_t> bytes;
		bytes.resize(size);
		fread(&bytes[0], sizeof(uint8_t), size, stream);

		return bytes;
	}

	std::string File::readLine() const
	{
		std::string line = "";
		while (!feof(stream))
		{
			char c;
			fread(&c, sizeof(uint8_t), 1, stream);
			if (feof(stream))
				break;

			if (c != '\n')
				line += c;
			else
				break;
		}

		return line;
	}

	std::vector<std::string> File::readAllLines() const
	{
		std::vector<std::string> lines;
		while (!isEndofFile())
			lines.push_back(readLine());

		return lines;
	}

	std::string File::readAllText() const
	{
		fseek(stream, 0, SEEK_END);
		int size = ftell(stream);
		fseek(stream, 0, SEEK_SET);

		std::string str(size, '0');
		fread(str.data(), sizeof(char), size, stream);

		return str;
	}

	bool File::isEndofFile() const
	{
		if (stream)
			return feof(stream);

		return true;
	}

	void File::write(const std::string& str) 
	{
		fwrite(str.c_str(), str.size(), 1, stream);
	}

	void File::writeLine(const std::string line) 
	{
		write(line + "\n");
	}

	void File::writeAllLines(const std::vector<std::string>& lines)
	{
		for (const auto& line : lines)
			writeLine(line);
	}

	std::string File::getFilename(const std::string& filename)
	{
		size_t start = filename.find_last_of("\\/");
		return filename.substr(start + 1, filename.size() - (start + 1));
	}

	std::string File::getFileExtension(const std::string& filename)
	{
		size_t end = filename.find_last_of(".");
		if (end == std::string::npos)
			return "";

		return filename.substr(end);
	}

	std::string File::getFilenameWithoutExtension(const std::string& filename)
	{
		std::string str = getFilename(filename);
		size_t end = str.find_last_of(".");

		return str.substr(0, end);
	}

	std::string File::getFilepath(const std::string& filename)
	{
		size_t start = 0;
		size_t end = filename.find_last_of("\\/");

		return filename.substr(start, end - start + 1);
	}

	std::string File::fixPath(const std::string& path)
	{
		std::string result = path;
		int index = 0;
		while (true)
		{
			index = result.find("\\", index);
			if (index == result.npos)
				break;

			result.replace(index, 1, "/");
			index += 1;
		}

		return result;
	}

	bool File::exists(const std::string& path)
	{
		std::wstring wPath = mbToWideStr(path);
		return std::filesystem::exists(wPath);
	}

	bool File::exists(const std::wstring& path)
	{
		return std::filesystem::exists(path);
	}

	FileDialogResult FileDialog::showFileDialog(DialogType type, DialogSelectType selectType)
	{
		std::vector<std::string> pfdFilters;
		for (const auto& filter : filters)
		{
			std::string name = filter.filterName;
			std::string pattern = filter.filterType;
			std::replace(pattern.begin(), pattern.end(), ';', ' ');
			pfdFilters.push_back(name);
			pfdFilters.push_back(pattern);
		}

		if (type == DialogType::Save)
		{
			auto saveDlg = pfd::save_file(
				title,
				inputFilename.empty() ? "." : inputFilename,
				pfdFilters,
				pfd::opt::none
			);
			outputFilename = saveDlg.result();
			if (!outputFilename.empty() && !defaultExtension.empty())
			{
				bool endsWithExt = false;
				if (outputFilename.length() >= defaultExtension.length())
				{
					endsWithExt = (0 == outputFilename.compare(outputFilename.length() - defaultExtension.length(), defaultExtension.length(), defaultExtension));
				}
				
				if (!endsWithExt)
				{
					outputFilename += defaultExtension;
				}
			}
		}
		else
		{
			auto openDlg = pfd::open_file(
				title,
				inputFilename.empty() ? "." : inputFilename,
				pfdFilters,
				pfd::opt::none
			);
			auto results = openDlg.result();
			if (!results.empty())
			{
				outputFilename = results[0];
			}
			else
			{
				outputFilename = "";
			}
		}

		return outputFilename.empty() ? FileDialogResult::Cancel : FileDialogResult::OK;
	}

	FileDialogResult FileDialog::openFile()
	{
		return showFileDialog(DialogType::Open, DialogSelectType::File);
	}

	FileDialogResult FileDialog::saveFile()
	{
		return showFileDialog(DialogType::Save, DialogSelectType::File);
	}
}
