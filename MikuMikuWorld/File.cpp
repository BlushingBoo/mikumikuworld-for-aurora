#include <algorithm>
#include <cstdio>
#include <iostream>
#include <filesystem>
#include <chrono>
#include <thread>

#ifdef _WIN32
#include <Windows.h>
#include <shobjidl.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "portable-file-dialogs.h"

#include "ApplicationConfiguration.h"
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

	namespace
	{
		std::string* resolveCachedDialogDir(const std::string& dialogTitle)
		{
			if (dialogTitle == "Open Chart" || dialogTitle == "Save Chart")
				return &MikuMikuWorld::config.lastChartDir;
			if (dialogTitle == "Open Audio File" || dialogTitle == "Save Song")
				return &MikuMikuWorld::config.lastMusicDir;
			if (dialogTitle == "Open Image File")
				return &MikuMikuWorld::config.lastBackgroundDir;
			if (dialogTitle == "Export Preview Video")
				return &MikuMikuWorld::config.lastVideoExportDir;
			return nullptr;
		}

		void updateCachedDirFromPath(std::string* cachedDir, const std::string& chosenFile)
		{
			if (!cachedDir || chosenFile.empty())
				return;
			try
			{
				std::filesystem::path p(mbToWideStr(chosenFile));
				if (p.has_parent_path())
				{
					*cachedDir = wideStringToMb(p.parent_path().wstring());
				}
			}
			catch (...) {}
		}

		bool isExistingDirectory(const std::string& dir)
		{
			if (dir.empty())
				return false;
			try
			{
				return std::filesystem::is_directory(std::filesystem::path(mbToWideStr(dir)));
			}
			catch (...)
			{
				return false;
			}
		}
	}

	FileDialogResult FileDialog::showFileDialog(DialogType type, DialogSelectType selectType)
	{
		std::string* cachedDirPtr = resolveCachedDialogDir(title);
		std::string effectiveDir = initialDirectory;
		if (effectiveDir.empty() && cachedDirPtr && isExistingDirectory(*cachedDirPtr))
		{
			effectiveDir = *cachedDirPtr;
		}

		outputFilename.clear();

#ifdef _WIN32
		// Run COM IFileDialog on a dedicated STA thread with owner = nullptr to avoid
		// MTA/STA deadlocks with miniaudio (WASAPI) and cross-thread SendMessage hangs on the GLFW window.
		std::string selectedPath;
		const std::string dlgTitle = title;
		const auto dlgFilters = filters;
		const uint32_t dlgFilterIndex = filterIndex;
		const std::string dlgDefaultExt = defaultExtension;
		const std::string dlgInputFile = inputFilename;

		std::thread dialogThread([&, type, selectType]() {
			HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
			bool shouldUninit = SUCCEEDED(hrInit);

			IFileDialog* pDialog = nullptr;
			HRESULT hrCreate = CoCreateInstance(
				(type == DialogType::Save) ? CLSID_FileSaveDialog : CLSID_FileOpenDialog,
				nullptr,
				CLSCTX_INPROC_SERVER,
				(type == DialogType::Save) ? IID_IFileSaveDialog : IID_IFileOpenDialog,
				reinterpret_cast<void**>(&pDialog)
			);

			if (SUCCEEDED(hrCreate) && pDialog)
			{
				std::wstring wTitle = mbToWideStr(dlgTitle);
				pDialog->SetTitle(wTitle.c_str());

				DWORD dwOptions = 0;
				if (SUCCEEDED(pDialog->GetOptions(&dwOptions)))
				{
					dwOptions |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;
					if (type == DialogType::Save)
						dwOptions |= FOS_OVERWRITEPROMPT;
					else
						dwOptions |= FOS_PATHMUSTEXIST | FOS_FILEMUSTEXIST;
					if (selectType == DialogSelectType::Folder)
						dwOptions |= FOS_PICKFOLDERS;
					pDialog->SetOptions(dwOptions);
				}

				std::vector<std::wstring> wNames;
				std::vector<std::wstring> wSpecs;
				std::vector<COMDLG_FILTERSPEC> specs;
				wNames.reserve(dlgFilters.size());
				wSpecs.reserve(dlgFilters.size());
				specs.reserve(dlgFilters.size());
				for (const auto& f : dlgFilters)
				{
					wNames.push_back(mbToWideStr(f.filterName));
					wSpecs.push_back(mbToWideStr(f.filterType));
					specs.push_back({ wNames.back().c_str(), wSpecs.back().c_str() });
				}
				if (!specs.empty() && selectType == DialogSelectType::File)
				{
					pDialog->SetFileTypes(static_cast<UINT>(specs.size()), specs.data());
					pDialog->SetFileTypeIndex(dlgFilterIndex + 1);
				}

				if (type == DialogType::Save)
				{
					if (!dlgDefaultExt.empty())
					{
						std::string ext = dlgDefaultExt;
						if (!ext.empty() && ext[0] == '.')
							ext = ext.substr(1);
						std::wstring wExt = mbToWideStr(ext);
						pDialog->SetDefaultExtension(wExt.c_str());
					}
					if (!dlgInputFile.empty())
					{
						std::wstring wFile = mbToWideStr(File::getFilename(dlgInputFile));
						pDialog->SetFileName(wFile.c_str());
					}
				}

				// Force opening in this category's cached folder (independent of Windows global MRU)
				if (!effectiveDir.empty())
				{
					std::wstring wDir = mbToWideStr(effectiveDir);
					IShellItem* pFolder = nullptr;
					if (SUCCEEDED(SHCreateItemFromParsingName(wDir.c_str(), nullptr, IID_PPV_ARGS(&pFolder))) && pFolder)
					{
						pDialog->SetFolder(pFolder);
						pFolder->Release();
					}
				}

				HRESULT hrShow = pDialog->Show(nullptr);
				if (SUCCEEDED(hrShow))
				{
					IShellItem* pItem = nullptr;
					if (SUCCEEDED(pDialog->GetResult(&pItem)) && pItem)
					{
						PWSTR pszPath = nullptr;
						if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszPath)) && pszPath)
						{
							selectedPath = wideStringToMb(pszPath);
							CoTaskMemFree(pszPath);
						}
						pItem->Release();
					}
				}
				pDialog->Release();
			}

			if (shouldUninit)
				CoUninitialize();
		});
		dialogThread.join();

		outputFilename = selectedPath;

		if (type == DialogType::Save && !outputFilename.empty() && !defaultExtension.empty())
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

		if (!outputFilename.empty())
		{
			updateCachedDirFromPath(cachedDirPtr, outputFilename);
			return FileDialogResult::OK;
		}
		return FileDialogResult::Cancel;
#else
		std::vector<std::string> pfdFilters;
		for (const auto& filter : filters)
		{
			std::string name = filter.filterName;
			std::string pattern = filter.filterType;
			std::replace(pattern.begin(), pattern.end(), ';', ' ');
			pfdFilters.push_back(name);
			pfdFilters.push_back(pattern);
		}

		std::string startPath = ".";
		if (type == DialogType::Save)
		{
			if (!effectiveDir.empty() && !inputFilename.empty())
				startPath = effectiveDir + "/" + File::getFilename(inputFilename);
			else if (!inputFilename.empty())
				startPath = inputFilename;
			else if (!effectiveDir.empty())
				startPath = effectiveDir;

			auto saveDlg = pfd::save_file(
				title,
				startPath,
				pfdFilters,
				pfd::opt::force_path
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
			if (!effectiveDir.empty())
				startPath = effectiveDir;
			else if (!inputFilename.empty())
				startPath = inputFilename;

			if (selectType == DialogSelectType::Folder)
			{
				outputFilename = pfd::select_folder(title, startPath, pfd::opt::force_path).result();
				return outputFilename.empty() ? FileDialogResult::Cancel : FileDialogResult::OK;
			}

			auto openDlg = pfd::open_file(
				title,
				startPath,
				pfdFilters,
				pfd::opt::force_path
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

		if (!outputFilename.empty())
		{
			updateCachedDirFromPath(cachedDirPtr, outputFilename);
			return FileDialogResult::OK;
		}
		return FileDialogResult::Cancel;
#endif
	}

	FileDialogResult FileDialog::openFile()
	{
		return showFileDialog(DialogType::Open, DialogSelectType::File);
	}

	FileDialogResult FileDialog::saveFile()
	{
		return showFileDialog(DialogType::Save, DialogSelectType::File);
	}

	FileDialogResult FileDialog::openFolder()
	{
		return showFileDialog(DialogType::Open, DialogSelectType::Folder);
	}
}
