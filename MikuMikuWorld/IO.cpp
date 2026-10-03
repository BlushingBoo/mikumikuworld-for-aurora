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
	static std::string base64Encode(const unsigned char* data, size_t len)
	{
		static const char chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		std::string out;
		out.reserve(((len + 2) / 3) * 4);
		for (size_t i = 0; i < len; i += 3)
		{
			uint32_t b = (data[i] << 16) | ((i + 1 < len ? data[i + 1] : 0) << 8) | (i + 2 < len ? data[i + 2] : 0);
			out.push_back(chars[(b >> 18) & 0x3F]);
			out.push_back(chars[(b >> 12) & 0x3F]);
			out.push_back(i + 1 < len ? chars[(b >> 6) & 0x3F] : '=');
			out.push_back(i + 2 < len ? chars[b & 0x3F] : '=');
		}
		return out;
	}

	static std::string formatHTMLClipboardData(const std::string& base64Png)
	{
		std::string fragment = "<img src=\"data:image/png;base64," + base64Png + "\" />";

		std::string header =
			"Version:0.9\r\n"
			"StartHTML:0000000000\r\n"
			"EndHTML:0000000000\r\n"
			"StartFragment:0000000000\r\n"
			"EndFragment:0000000000\r\n"
			"<html>\r\n"
			"<body>\r\n"
			"<!--StartFragment-->";
		std::string footer =
			"<!--EndFragment-->\r\n"
			"</body>\r\n"
			"</html>";

		std::string full = header + fragment + footer;
		size_t startHTML = header.find("<html>");
		size_t endHTML = full.size();
		size_t startFrag = header.size();
		size_t endFrag = header.size() + fragment.size();

		char buf[32];
		snprintf(buf, sizeof(buf), "%010zu", startHTML);
		full.replace(full.find("StartHTML:") + 10, 10, buf);

		snprintf(buf, sizeof(buf), "%010zu", endHTML);
		full.replace(full.find("EndHTML:") + 8, 10, buf);

		snprintf(buf, sizeof(buf), "%010zu", startFrag);
		full.replace(full.find("StartFragment:") + 14, 10, buf);

		snprintf(buf, sizeof(buf), "%010zu", endFrag);
		full.replace(full.find("EndFragment:") + 12, 10, buf);

		return full;
	}

	bool setClipboardTextAndImage(const std::string& text, const uint8_t* bgraPixels, int width, int height, const uint8_t* pngData, size_t pngSize, void* parentWindow)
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

		// 2. HTML format with embedded image (CF_HTML)
		if (pngData && pngSize > 0)
		{
			std::string base64Png = base64Encode(pngData, pngSize);
			std::string htmlData = formatHTMLClipboardData(base64Png);
			UINT cfHtml = RegisterClipboardFormatW(L"HTML Format");
			if (cfHtml)
			{
				HGLOBAL hHtml = GlobalAlloc(GMEM_MOVEABLE, htmlData.size() + 1);
				if (hHtml)
				{
					char* pHtml = static_cast<char*>(GlobalLock(hHtml));
					if (pHtml)
					{
						memcpy(pHtml, htmlData.c_str(), htmlData.size() + 1);
						GlobalUnlock(hHtml);
						SetClipboardData(cfHtml, hHtml);
					}
					else
					{
						GlobalFree(hHtml);
					}
				}
			}

			// 3. Raw PNG format
			UINT cfPng = RegisterClipboardFormatW(L"PNG");
			if (cfPng)
			{
				HGLOBAL hPng = GlobalAlloc(GMEM_MOVEABLE, pngSize);
				if (hPng)
				{
					uint8_t* pPng = static_cast<uint8_t*>(GlobalLock(hPng));
					if (pPng)
					{
						memcpy(pPng, pngData, pngSize);
						GlobalUnlock(hPng);
						SetClipboardData(cfPng, hPng);
					}
					else
					{
						GlobalFree(hPng);
					}
				}
			}

			UINT cfImagePng = RegisterClipboardFormatW(L"image/png");
			if (cfImagePng)
			{
				HGLOBAL hImagePng = GlobalAlloc(GMEM_MOVEABLE, pngSize);
				if (hImagePng)
				{
					uint8_t* pImagePng = static_cast<uint8_t*>(GlobalLock(hImagePng));
					if (pImagePng)
					{
						memcpy(pImagePng, pngData, pngSize);
						GlobalUnlock(hImagePng);
						SetClipboardData(cfImagePng, hImagePng);
					}
					else
					{
						GlobalFree(hImagePng);
					}
				}
			}
		}

		// 4. Image DIB data (CF_DIB)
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
	bool setClipboardTextAndImage(const std::string& text, const uint8_t* bgraPixels, int width, int height, const uint8_t* pngData, size_t pngSize, void* parentWindow)
	{
		return false;
	}
#endif
}
