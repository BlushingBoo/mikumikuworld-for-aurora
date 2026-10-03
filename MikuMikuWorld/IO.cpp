#include <algorithm>

#ifdef _WIN32
#include <Windows.h>
#else
#include <codecvt>
#include <locale>
#endif
#include "portable-file-dialogs.h"

#include "IO.h"

namespace IO
{
	MessageBoxResult messageBox(std::string title, 
								std::string message, 
								MessageBoxButtons buttons,
	                            MessageBoxIcon icon,
								void* parentWindow)
	{
		pfd::icon pfdIcon = pfd::icon::info;
		switch (icon)
		{
		case MessageBoxIcon::Information:
			pfdIcon = pfd::icon::info;
			break;
		case MessageBoxIcon::Warning:
			pfdIcon = pfd::icon::warning;
			break;
		case MessageBoxIcon::Error:
			pfdIcon = pfd::icon::error;
			break;
		case MessageBoxIcon::Question:
			pfdIcon = pfd::icon::question;
			break;
		default:
			break;
		}

		pfd::choice pfdChoice = pfd::choice::ok;
		switch (buttons)
		{
		case MessageBoxButtons::Ok:
			pfdChoice = pfd::choice::ok;
			break;
		case MessageBoxButtons::OkCancel:
			pfdChoice = pfd::choice::ok_cancel;
			break;
		case MessageBoxButtons::YesNo:
			pfdChoice = pfd::choice::yes_no;
			break;
		case MessageBoxButtons::YesNoCancel:
			pfdChoice = pfd::choice::yes_no_cancel;
			break;
		default:
			break;
		}

		auto result = pfd::message(title, message, pfdChoice, pfdIcon).result();
		switch (result)
		{
		case pfd::button::ok:
			return MessageBoxResult::Ok;
		case pfd::button::cancel:
			return MessageBoxResult::Cancel;
		case pfd::button::yes:
			return MessageBoxResult::Yes;
		case pfd::button::no:
			return MessageBoxResult::No;
		default:
			return MessageBoxResult::None;
		}
	}

	char* reverse(char* str)
	{
		char* end = str;
		char* start = str;

		if (!str || !*str)
			return str;
		while (*(end + 1))
			end++;
		while (end > start)
		{
			int ch = *end;
			*end-- = *start;
			*start++ = ch;
		}
		return str;
	}

	char* tostringBaseN(char* buff, long long num, int base)
	{
		int sign = num < 0;
		char* savedbuff = buff;

		if (base < 2 || base >= sizeof(digits))
			return NULL;
		if (buff)
		{
			do
			{
				*buff++ = digits[abs(num % base)];
				num /= base;
			} while (num);
			if (sign)
			{
				*buff++ = '-';
			}
			*buff = 0;
			reverse(savedbuff);
		}
		return savedbuff;
	}

	bool isComment(const std::string_view& line, const std::string_view& delim)
	{
		if (line.empty())
			return true;

		return line.find_first_of(delim) == 0 || line.at(0) == '\n';
	}

	bool startsWith(const std::string_view& line, const std::string_view& key)
	{
		if (line.size() < key.size())
		{
			return false;
		}
		return std::equal(key.begin(), key.end(), line.begin());
	}

	bool endsWith(const std::string_view& line, const std::string_view& key)
	{
		return std::equal(key.rbegin(), key.rend(), line.rbegin());
	}

	bool isDigit(const std::string_view& str)
	{
		if (str.empty())
			return false;

		return std::all_of(str.begin() + (str.at(0) == '-' ? 1 : 0), str.end(), [](unsigned char c) { return std::isdigit(c); });
	}

	std::string trim(const std::string& line)
	{
		if (line.empty())
			return line;

		size_t start = line.find_first_not_of(" ");
		size_t end = line.find_last_not_of(" ");

		return line.substr(start, end - start + 1);
	}

	std::vector<std::string> split(const std::string& line, const std::string& delim)
	{
		std::vector<std::string> values;
		size_t start = 0;
		size_t end = line.length() - 1;

		while (start < line.length() && end != std::string::npos)
		{
			end = line.find_first_of(delim, start);
			values.push_back(line.substr(start, end - start));

			start = end + 1;
		}

		return values;
	}

#ifdef _WIN32
	std::string wideStringToMb(const std::wstring& str)
	{
		if (str.empty()) return "";
		int size = WideCharToMultiByte(CP_UTF8, 0, &str[0], (int)str.size(), NULL, 0, NULL, NULL);
		std::string result(size, 0);
		WideCharToMultiByte(CP_UTF8, 0, &str[0], (int)str.size(), &result[0], size, NULL, NULL);

		return result;
	}

	std::wstring mbToWideStr(const std::string& str)
	{
		if (str.empty()) return L"";
		int size = MultiByteToWideChar(CP_UTF8, 0, &str[0], str.size(), NULL, 0);
		std::wstring wResult(size, 0);
		MultiByteToWideChar(CP_UTF8, 0, &str[0], str.size(), &wResult[0], size);

		return wResult;
	}
#else
	std::string wideStringToMb(const std::wstring& str)
	{
		if (str.empty()) return "";
		try {
			std::wstring_convert<std::codecvt_utf8<wchar_t>> converter;
			return converter.to_bytes(str);
		} catch (...) {
			return "";
		}
	}

	std::wstring mbToWideStr(const std::string& str)
	{
		if (str.empty()) return L"";
		try {
			std::wstring_convert<std::codecvt_utf8<wchar_t>> converter;
			return converter.from_bytes(str);
		} catch (...) {
			return L"";
		}
	}
#endif

	std::string concat(const char* s1, const char* s2, const char* join)
	{
		return std::string(s1).append(join).append(s2);
	}

#ifdef _WIN32
	bool setClipboardTextAndDIB(const std::string& text, const uint8_t* bgraPixels, int width, int height, void* parentWindow)
	{
		HWND hwnd = parentWindow ? static_cast<HWND>(parentWindow) : NULL;
		if (!OpenClipboard(hwnd))
			return false;

		EmptyClipboard();

		// 1. Text data (CF_UNICODETEXT)
		int wideLen = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, NULL, 0);
		if (wideLen > 0)
		{
			HGLOBAL hText = GlobalAlloc(GMEM_MOVEABLE, wideLen * sizeof(wchar_t));
			if (hText)
			{
				wchar_t* pText = static_cast<wchar_t*>(GlobalLock(hText));
				if (pText)
				{
					MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, pText, wideLen);
					GlobalUnlock(hText);
					SetClipboardData(CF_UNICODETEXT, hText);
				}
				else
				{
					GlobalFree(hText);
				}
			}
		}

		// 2. Image DIB data (CF_DIB)
		if (bgraPixels && width > 0 && height > 0)
		{
			size_t imageSize = static_cast<size_t>(width) * height * 4;
			size_t totalSize = sizeof(BITMAPINFOHEADER) + imageSize;
			HGLOBAL hDIB = GlobalAlloc(GMEM_MOVEABLE, totalSize);
			if (hDIB)
			{
				uint8_t* pDIB = static_cast<uint8_t*>(GlobalLock(hDIB));
				if (pDIB)
				{
					BITMAPINFOHEADER* bmi = reinterpret_cast<BITMAPINFOHEADER*>(pDIB);
					memset(bmi, 0, sizeof(BITMAPINFOHEADER));
					bmi->biSize = sizeof(BITMAPINFOHEADER);
					bmi->biWidth = width;
					bmi->biHeight = height; // positive = bottom-up, matching glReadPixels
					bmi->biPlanes = 1;
					bmi->biBitCount = 32;
					bmi->biCompression = BI_RGB;
					bmi->biSizeImage = static_cast<DWORD>(imageSize);

					memcpy(pDIB + sizeof(BITMAPINFOHEADER), bgraPixels, imageSize);
					GlobalUnlock(hDIB);
					SetClipboardData(CF_DIB, hDIB);
				}
				else
				{
					GlobalFree(hDIB);
				}
			}
		}

		CloseClipboard();
		return true;
	}
#else
	bool setClipboardTextAndDIB(const std::string& text, const uint8_t* bgraPixels, int width, int height, void* parentWindow)
	{
		return false;
	}
#endif
}
