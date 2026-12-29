#include "SonolusImporter.h"
#include "Application.h"
#include "File.h"
#include "IO.h"
#include "ImGui/imgui.h"
#include "ImGui/imgui_stdlib.h"
#include <json.hpp>
#include <zlib.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <winhttp.h>
#endif

namespace MikuMikuWorld
{
	namespace
	{
		constexpr size_t MAX_DOWNLOAD_BYTES = 150u * 1024u * 1024u; // 150 MB safety cap

		std::string toLowerCopy(std::string s)
		{
			std::transform(s.begin(), s.end(), s.begin(),
				[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		}

		bool startsWithIgnoreCase(const std::string& s, const std::string& prefix)
		{
			if (s.size() < prefix.size())
				return false;
			for (size_t i = 0; i < prefix.size(); ++i)
			{
				if (std::tolower(static_cast<unsigned char>(s[i])) != std::tolower(static_cast<unsigned char>(prefix[i])))
					return false;
			}
			return true;
		}

		struct ParsedSonolusUrl
		{
			std::string scheme;        // "https" or "http"
			std::string hostPort;      // e.g. "server.example.com" or "localhost:8080"
			std::string basePath;      // optional prefix before /sonolus/levels/ or /levels/, no trailing slash
			std::string levelName;     // segment after /levels/
			std::string originUrl;     // scheme://hostPort
			std::string serverBaseUrl; // scheme://hostPort + basePath
			std::string apiUrl;        // scheme://hostPort + basePath + /sonolus/levels/<levelName>
		};

		bool parseSonolusLevelUrl(const std::string& rawInput, ParsedSonolusUrl& out, std::string& outError)
		{
			std::string s = IO::trim(rawInput);
			if (s.empty())
			{
				outError = "Please enter a Sonolus level URL.";
				return false;
			}

			// Strip fragment and query string
			const size_t hashPos = s.find('#');
			if (hashPos != std::string::npos)
				s.erase(hashPos);
			const size_t queryPos = s.find('?');
			if (queryPos != std::string::npos)
				s.erase(queryPos);

			// Strip trailing slashes
			while (!s.empty() && s.back() == '/')
				s.pop_back();

			std::string scheme = "https";
			bool explicitScheme = false;
			if (startsWithIgnoreCase(s, "https://"))
			{
				scheme = "https";
				explicitScheme = true;
				s.erase(0, 8);
			}
			else if (startsWithIgnoreCase(s, "http://"))
			{
				scheme = "http";
				explicitScheme = true;
				s.erase(0, 7);
			}
			else if (startsWithIgnoreCase(s, "sonolus://"))
			{
				scheme = "https";
				s.erase(0, 10);
			}

			// Handle open.sonolus.com/<host>[/<basePath>]/levels/<levelName>
			if (startsWithIgnoreCase(s, "open.sonolus.com/"))
			{
				s.erase(0, std::string("open.sonolus.com/").size());
				scheme = "https";
				explicitScheme = false;
			}

			// Split hostPort from path
			const size_t firstSlash = s.find('/');
			if (firstSlash == std::string::npos)
			{
				outError = "Invalid Sonolus link: missing '/levels/<name>' path.";
				return false;
			}

			const std::string hostPort = s.substr(0, firstSlash);
			std::string path = s.substr(firstSlash); // begins with '/'

			if (hostPort.empty())
			{
				outError = "Invalid Sonolus link: missing server host.";
				return false;
			}

			if (!explicitScheme)
			{
				const std::string lowerHost = toLowerCopy(hostPort);
				if (lowerHost == "localhost" || startsWithIgnoreCase(lowerHost, "localhost:") ||
					lowerHost == "127.0.0.1" || startsWithIgnoreCase(lowerHost, "127.0.0.1:"))
				{
					scheme = "http";
				}
			}

			// Locate /sonolus/levels/ or /levels/
			const std::string sonolusLevelsMarker = "/sonolus/levels/";
			const std::string levelsMarker = "/levels/";
			std::string basePath;
			std::string levelName;

			size_t markerPos = path.rfind(sonolusLevelsMarker);
			if (markerPos != std::string::npos)
			{
				basePath = path.substr(0, markerPos);
				levelName = path.substr(markerPos + sonolusLevelsMarker.size());
			}
			else
			{
				markerPos = path.rfind(levelsMarker);
				if (markerPos == std::string::npos)
				{
					outError = "Invalid Sonolus link: expected '/levels/<name>' in the URL.";
					return false;
				}
				basePath = path.substr(0, markerPos);
				levelName = path.substr(markerPos + levelsMarker.size());
			}

			// Drop any extra trailing path segments after the level name (if someone pasted a subpath)
			const size_t extraSlash = levelName.find('/');
			if (extraSlash != std::string::npos)
				levelName.erase(extraSlash);

			while (!basePath.empty() && basePath.back() == '/')
				basePath.pop_back();

			if (levelName.empty())
			{
				outError = "Invalid Sonolus link: level name is empty.";
				return false;
			}

			out.scheme = scheme;
			out.hostPort = hostPort;
			out.basePath = basePath;
			out.levelName = levelName;
			out.originUrl = scheme + "://" + hostPort;
			out.serverBaseUrl = out.originUrl + basePath;
			out.apiUrl = out.serverBaseUrl + "/sonolus/levels/" + levelName;
			return true;
		}

		std::string resolveSrlUrl(const std::string& srlUrl, const ParsedSonolusUrl& parsed)
		{
			std::string u = IO::trim(srlUrl);
			if (u.empty())
				return u;
			if (startsWithIgnoreCase(u, "https://") || startsWithIgnoreCase(u, "http://"))
				return u;
			if (u.size() >= 2 && u[0] == '/' && u[1] == '/')
				return parsed.scheme + ":" + u;
			if (u[0] == '/')
				return parsed.originUrl + u;
			return parsed.serverBaseUrl + "/" + u;
		}

		bool parseSourceServerBase(const std::string& sourceStr, ParsedSonolusUrl& out)
		{
			std::string s = IO::trim(sourceStr);
			if (!startsWithIgnoreCase(s, "https://") && !startsWithIgnoreCase(s, "http://"))
				return false;

			while (!s.empty() && s.back() == '/')
				s.pop_back();

			std::string scheme = "https";
			std::string rest;
			if (startsWithIgnoreCase(s, "https://"))
			{
				scheme = "https";
				rest = s.substr(8);
			}
			else
			{
				scheme = "http";
				rest = s.substr(7);
			}

			const size_t slash = rest.find('/');
			std::string hostPort = (slash == std::string::npos) ? rest : rest.substr(0, slash);
			std::string basePath = (slash == std::string::npos) ? std::string() : rest.substr(slash);
			if (hostPort.empty())
				return false;
			while (!basePath.empty() && basePath.back() == '/')
				basePath.pop_back();

			out.scheme = scheme;
			out.hostPort = hostPort;
			out.basePath = basePath;
			out.originUrl = scheme + "://" + hostPort;
			out.serverBaseUrl = out.originUrl + basePath;
			return true;
		}

		std::string resolveSrlUrlForSource(const std::string& srlUrl, const std::string& sourceStr, const ParsedSonolusUrl& fallbackParsed)
		{
			ParsedSonolusUrl srcParsed{};
			if (!sourceStr.empty() && parseSourceServerBase(sourceStr, srcParsed))
				return resolveSrlUrl(srlUrl, srcParsed);
			return resolveSrlUrl(srlUrl, fallbackParsed);
		}

		std::string sanitizeFilename(const std::string& input)
		{
			std::string s = IO::trim(input);
			std::string out;
			out.reserve(s.size());

			for (unsigned char c : s)
			{
				if (c < 0x20 ||
					c == '<' || c == '>' || c == ':' || c == '"' ||
					c == '/' || c == '\\' || c == '|' || c == '?' || c == '*')
				{
					out.push_back('_');
				}
				else
				{
					out.push_back(static_cast<char>(c));
				}
			}

			// Truncate safely to ~120 bytes without splitting a UTF-8 sequence
			if (out.size() > 120)
			{
				size_t cut = 120;
				while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80)
					--cut;
				out.resize(cut);
			}

			// Strip trailing spaces and dots (invalid on Windows)
			while (!out.empty() && (out.back() == ' ' || out.back() == '.'))
				out.pop_back();

			// Strip leading spaces
			size_t lead = 0;
			while (lead < out.size() && out[lead] == ' ')
				++lead;
			if (lead > 0)
				out.erase(0, lead);

			if (out.empty())
				return "sonolus_chart";

			// Guard Windows reserved device names
			const std::string upper = [&]() {
				std::string u = out;
				std::transform(u.begin(), u.end(), u.begin(),
					[](unsigned char c) { return static_cast<char>(std::toupper(c)); });
				return u;
			}();

			const char* reserved[] = {
				"CON", "PRN", "AUX", "NUL",
				"COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
				"LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"
			};
			for (const char* name : reserved)
			{
				if (upper == name)
				{
					out.insert(out.begin(), '_');
					break;
				}
			}

			return out;
		}

		struct DetectedAudioInfo
		{
			std::string ext;
			std::string label;
			bool supported;
		};

		DetectedAudioInfo detectAudioFormat(
			const std::vector<uint8_t>& bytes,
			const std::string& contentType,
			const std::string& bgmUrl)
		{
			const size_t n = bytes.size();
			auto hasBytesAt = [&](size_t off, const char* sig, size_t len) -> bool {
				return (off + len <= n) && (std::memcmp(bytes.data() + off, sig, len) == 0);
			};

			// 1. Ogg container (Opus, Vorbis, FLAC)
			if (hasBytesAt(0, "OggS", 4))
			{
				const size_t scanLimit = std::min<size_t>(n, 128);
				for (size_t i = 0; i + 8 <= scanLimit; ++i)
				{
					if (std::memcmp(bytes.data() + i, "OpusHead", 8) == 0)
						return { ".opus", "Opus Audio", true };
				}
				for (size_t i = 0; i + 7 <= scanLimit; ++i)
				{
					if (std::memcmp(bytes.data() + i, "\x01" "vorbis", 7) == 0)
						return { ".ogg", "Ogg Vorbis Audio", true };
				}
				for (size_t i = 0; i + 5 <= scanLimit; ++i)
				{
					if (std::memcmp(bytes.data() + i, "\x7f" "FLAC", 5) == 0)
						return { ".flac", "FLAC Audio", true };
				}
				return { ".ogg", "Ogg Audio", true };
			}

			// 2. Native FLAC
			if (hasBytesAt(0, "fLaC", 4))
				return { ".flac", "FLAC Audio", true };

			// 3. WAV (RIFF....WAVE)
			if (hasBytesAt(0, "RIFF", 4) && hasBytesAt(8, "WAVE", 4))
				return { ".wav", "WAV Audio", true };

			// 4. MP3 with ID3 tag
			if (hasBytesAt(0, "ID3", 3))
				return { ".mp3", "MP3 Audio", true };

			// 5. Raw MPEG / ADTS frame sync
			if (n >= 2 && bytes[0] == 0xFF && (bytes[1] & 0xE0) == 0xE0)
			{
				if ((bytes[1] & 0x06) == 0x00)
					return { ".aac", "AAC Audio", false };
				if ((bytes[1] & 0x18) != 0x08)
					return { ".mp3", "MP3 Audio", true };
			}

			// 6. MP4 / M4A container
			if (hasBytesAt(4, "ftyp", 4) && n >= 12)
				return { ".m4a", "M4A Audio", false };

			// 7. WebM / Matroska
			if (n >= 4 && bytes[0] == 0x1A && bytes[1] == 0x45 && bytes[2] == 0xDF && bytes[3] == 0xA3)
				return { ".webm", "WebM Audio", false };

			// 8. AIFF / AIFC
			if (hasBytesAt(0, "FORM", 4) && (hasBytesAt(8, "AIFF", 4) || hasBytesAt(8, "AIFC", 4)))
				return { ".aiff", "AIFF Audio", false };

			// 9. Fallback to Content-Type header
			const std::string ct = toLowerCopy(contentType);
			if (ct.find("audio/mpeg") != std::string::npos || ct.find("audio/mp3") != std::string::npos)
				return { ".mp3", "MP3 Audio", true };
			if (ct.find("audio/opus") != std::string::npos)
				return { ".opus", "Opus Audio", true };
			if (ct.find("audio/ogg") != std::string::npos || ct.find("application/ogg") != std::string::npos)
				return { ".ogg", "Ogg Vorbis Audio", true };
			if (ct.find("audio/flac") != std::string::npos)
				return { ".flac", "FLAC Audio", true };
			if (ct.find("audio/wav") != std::string::npos || ct.find("audio/x-wav") != std::string::npos || ct.find("audio/wave") != std::string::npos)
				return { ".wav", "WAV Audio", true };
			if (ct.find("audio/mp4") != std::string::npos || ct.find("audio/x-m4a") != std::string::npos)
				return { ".m4a", "M4A Audio", false };
			if (ct.find("audio/aac") != std::string::npos)
				return { ".aac", "AAC Audio", false };
			if (ct.find("audio/webm") != std::string::npos)
				return { ".webm", "WebM Audio", false };

			// 10. Fallback to URL extension
			std::string urlNoQuery = bgmUrl;
			const size_t q = urlNoQuery.find_first_of("?#");
			if (q != std::string::npos)
				urlNoQuery.erase(q);
			const std::string ext = toLowerCopy(IO::File::getFileExtension(urlNoQuery));
			if (ext == ".mp3") return { ".mp3", "MP3 Audio", true };
			if (ext == ".opus") return { ".opus", "Opus Audio", true };
			if (ext == ".ogg") return { ".ogg", "Ogg Vorbis Audio", true };
			if (ext == ".flac") return { ".flac", "FLAC Audio", true };
			if (ext == ".wav") return { ".wav", "WAV Audio", true };
			if (ext == ".m4a") return { ".m4a", "M4A Audio", false };
			if (ext == ".aac") return { ".aac", "AAC Audio", false };
			if (ext == ".webm") return { ".webm", "WebM Audio", false };
			if (ext == ".aiff" || ext == ".aif") return { ".aiff", "AIFF Audio", false };

			// 11. Unknown fallback
			return { ".bin", "Unknown Audio Format", false };
		}

		struct DetectedImageInfo
		{
			std::string ext;
			std::string label;
		};

		DetectedImageInfo detectImageFormat(
			const std::vector<uint8_t>& bytes,
			const std::string& contentType,
			const std::string& imgUrl)
		{
			const size_t n = bytes.size();
			auto hasBytesAt = [&](size_t off, const char* sig, size_t len) -> bool {
				return (off + len <= n) && (std::memcmp(bytes.data() + off, sig, len) == 0);
			};

			// 1. PNG
			if (n >= 8 && bytes[0] == 0x89 && bytes[1] == 0x50 && bytes[2] == 0x4E && bytes[3] == 0x47 &&
				bytes[4] == 0x0D && bytes[5] == 0x0A && bytes[6] == 0x1A && bytes[7] == 0x0A)
				return { ".png", "PNG Image" };

			// 2. JPEG
			if (n >= 3 && bytes[0] == 0xFF && bytes[1] == 0xD8 && bytes[2] == 0xFF)
				return { ".jpg", "JPEG Image" };

			// 3. WebP
			if (hasBytesAt(0, "RIFF", 4) && hasBytesAt(8, "WEBP", 4))
				return { ".webp", "WebP Image" };

			// 4. BMP
			if (hasBytesAt(0, "BM", 2))
				return { ".bmp", "BMP Image" };

			// 5. GIF
			if (hasBytesAt(0, "GIF87a", 6) || hasBytesAt(0, "GIF89a", 6))
				return { ".gif", "GIF Image" };

			// 6. Content-Type fallback
			const std::string ct = toLowerCopy(contentType);
			if (ct.find("image/png") != std::string::npos) return { ".png", "PNG Image" };
			if (ct.find("image/jpeg") != std::string::npos || ct.find("image/jpg") != std::string::npos) return { ".jpg", "JPEG Image" };
			if (ct.find("image/webp") != std::string::npos) return { ".webp", "WebP Image" };
			if (ct.find("image/bmp") != std::string::npos) return { ".bmp", "BMP Image" };
			if (ct.find("image/gif") != std::string::npos) return { ".gif", "GIF Image" };

			// 7. URL extension fallback
			std::string urlNoQuery = imgUrl;
			const size_t q = urlNoQuery.find_first_of("?#");
			if (q != std::string::npos)
				urlNoQuery.erase(q);
			const std::string ext = toLowerCopy(IO::File::getFileExtension(urlNoQuery));
			if (ext == ".png") return { ".png", "PNG Image" };
			if (ext == ".jpg" || ext == ".jpeg") return { ".jpg", "JPEG Image" };
			if (ext == ".webp") return { ".webp", "WebP Image" };
			if (ext == ".bmp") return { ".bmp", "BMP Image" };
			if (ext == ".gif") return { ".gif", "GIF Image" };

			return { ".png", "PNG Image" };
		}

		bool gzipDecompressBytes(const std::vector<uint8_t>& input, std::vector<uint8_t>& output)
		{
			output.clear();
			if (input.empty())
				return false;

			constexpr size_t MAX_DECOMPRESSED_BYTES = 16u * 1024u * 1024u; // 16 MB safety cap
			z_stream zs{};
			if (inflateInit2(&zs, 15 + 32) != Z_OK)
				return false;

			zs.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(input.data()));
			zs.avail_in = static_cast<uInt>(input.size());

			int ret = Z_OK;
			uint8_t buf[16384];
			do
			{
				zs.next_out = buf;
				zs.avail_out = sizeof(buf);
				ret = inflate(&zs, 0);
				if (output.size() < zs.total_out)
				{
					if (zs.total_out > MAX_DECOMPRESSED_BYTES)
					{
						inflateEnd(&zs);
						output.clear();
						return false;
					}
					output.insert(output.end(), buf, buf + (zs.total_out - output.size()));
				}
			} while (ret == Z_OK);

			inflateEnd(&zs);
			return ret == Z_STREAM_END;
		}

		int hexVal(char c)
		{
			if (c >= '0' && c <= '9') return c - '0';
			if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
			if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
			return -1;
		}

		bool parseSonolusMaskColor(const std::string& rawMask, float outRgba[4])
		{
			std::string s = IO::trim(rawMask);
			if (s.empty())
				return false;

			if (s[0] == '#')
			{
				const std::string h = s.substr(1);
				if (h.size() == 3 || h.size() == 4)
				{
					int r = hexVal(h[0]), g = hexVal(h[1]), b = hexVal(h[2]);
					int a = (h.size() == 4) ? hexVal(h[3]) : 15;
					if (r < 0 || g < 0 || b < 0 || a < 0)
						return false;
					outRgba[0] = static_cast<float>(r * 17) / 255.0f;
					outRgba[1] = static_cast<float>(g * 17) / 255.0f;
					outRgba[2] = static_cast<float>(b * 17) / 255.0f;
					outRgba[3] = static_cast<float>(a * 17) / 255.0f;
					return true;
				}
				if (h.size() == 6 || h.size() == 8)
				{
					auto byteAt = [&](size_t off) -> int {
						int hi = hexVal(h[off]);
						int lo = hexVal(h[off + 1]);
						return (hi < 0 || lo < 0) ? -1 : (hi * 16 + lo);
					};
					int r = byteAt(0), g = byteAt(2), b = byteAt(4);
					int a = (h.size() == 8) ? byteAt(6) : 255;
					if (r < 0 || g < 0 || b < 0 || a < 0)
						return false;
					outRgba[0] = static_cast<float>(r) / 255.0f;
					outRgba[1] = static_cast<float>(g) / 255.0f;
					outRgba[2] = static_cast<float>(b) / 255.0f;
					outRgba[3] = static_cast<float>(a) / 255.0f;
					return true;
				}
				return false;
			}

			const std::string lower = toLowerCopy(s);
			if (startsWithIgnoreCase(lower, "rgba(") || startsWithIgnoreCase(lower, "rgb("))
			{
				const size_t openP = lower.find('(');
				const size_t closeP = lower.rfind(')');
				if (openP == std::string::npos || closeP == std::string::npos || closeP <= openP)
					return false;
				const std::string inner = lower.substr(openP + 1, closeP - openP - 1);
				float vals[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
				int count = 0;
				std::stringstream ss(inner);
				std::string tok;
				while (std::getline(ss, tok, ',') && count < 4)
				{
					try
					{
						vals[count++] = std::stof(IO::trim(tok));
					}
					catch (...)
					{
						return false;
					}
				}
				if (count < 3)
					return false;
				outRgba[0] = std::clamp(vals[0] / 255.0f, 0.0f, 1.0f);
				outRgba[1] = std::clamp(vals[1] / 255.0f, 0.0f, 1.0f);
				outRgba[2] = std::clamp(vals[2] / 255.0f, 0.0f, 1.0f);
				outRgba[3] = (count == 4) ? std::clamp(vals[3], 0.0f, 1.0f) : 1.0f;
				return true;
			}

			return false;
		}

		bool gzipCompressBytes(const std::vector<uint8_t>& input, std::vector<uint8_t>& output)
		{
			output.clear();
			z_stream zs{};
			if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK)
				return false;

			zs.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(input.data()));
			zs.avail_in = static_cast<uInt>(input.size());

			int ret = Z_OK;
			uint8_t buf[16384];
			do
			{
				zs.next_out = buf;
				zs.avail_out = sizeof(buf);
				ret = deflate(&zs, Z_FINISH);
				if (output.size() < zs.total_out)
				{
					output.insert(output.end(), buf, buf + (zs.total_out - output.size()));
				}
			} while (ret == Z_OK);

			deflateEnd(&zs);
			return ret == Z_STREAM_END;
		}

		bool httpGetBytes(
			const std::string& url,
			std::atomic<bool>& cancelFlag,
			std::vector<uint8_t>& outBytes,
			std::string& outContentType,
			bool& outCancelled,
			std::string& outError)
		{
			outBytes.clear();
			outContentType.clear();
			outCancelled = false;

#ifdef _WIN32
			std::wstring wUrl = IO::mbToWideStr(url);
			if (wUrl.empty())
			{
				outError = "Invalid URL encoding.";
				return false;
			}

			URL_COMPONENTS uc{};
			uc.dwStructSize = sizeof(uc);
			uc.dwSchemeLength = static_cast<DWORD>(-1);
			uc.dwHostNameLength = static_cast<DWORD>(-1);
			uc.dwUrlPathLength = static_cast<DWORD>(-1);
			uc.dwExtraInfoLength = static_cast<DWORD>(-1);

			if (!WinHttpCrackUrl(wUrl.c_str(), static_cast<DWORD>(wUrl.size()), 0, &uc))
			{
				outError = "Failed to parse URL: " + url;
				return false;
			}

			if (uc.nScheme != INTERNET_SCHEME_HTTP && uc.nScheme != INTERNET_SCHEME_HTTPS)
			{
				outError = "Unsupported URL scheme (only HTTP/HTTPS supported).";
				return false;
			}

			std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
			std::wstring path(uc.lpszUrlPath, uc.dwUrlPathLength);
			if (uc.dwExtraInfoLength > 0 && uc.lpszExtraInfo != nullptr)
				path.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
			if (path.empty())
				path = L"/";

			HINTERNET hSession = WinHttpOpen(
				L"MikuMikuWorld-for-Aurora/5.0",
				WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
				WINHTTP_NO_PROXY_NAME,
				WINHTTP_NO_PROXY_BYPASS,
				0);
			if (!hSession)
			{
				hSession = WinHttpOpen(
					L"MikuMikuWorld-for-Aurora/5.0",
					WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
					WINHTTP_NO_PROXY_NAME,
					WINHTTP_NO_PROXY_BYPASS,
					0);
			}
			if (!hSession)
			{
				outError = "Failed to initialize HTTP session (WinHTTP error " + std::to_string(GetLastError()) + ").";
				return false;
			}

			WinHttpSetTimeouts(hSession, 15000, 15000, 30000, 60000);

			HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), uc.nPort, 0);
			if (!hConnect)
			{
				outError = "Failed to connect to server (WinHTTP error " + std::to_string(GetLastError()) + ").";
				WinHttpCloseHandle(hSession);
				return false;
			}

			const DWORD reqFlags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
			HINTERNET hRequest = WinHttpOpenRequest(
				hConnect,
				L"GET",
				path.c_str(),
				nullptr,
				WINHTTP_NO_REFERER,
				WINHTTP_DEFAULT_ACCEPT_TYPES,
				reqFlags);
			if (!hRequest)
			{
				outError = "Failed to create HTTP request (WinHTTP error " + std::to_string(GetLastError()) + ").";
				WinHttpCloseHandle(hConnect);
				WinHttpCloseHandle(hSession);
				return false;
			}

			DWORD redirPolicy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
			WinHttpSetOption(hRequest, WINHTTP_OPTION_REDIRECT_POLICY, &redirPolicy, sizeof(redirPolicy));

			auto cleanup = [&]() {
				WinHttpCloseHandle(hRequest);
				WinHttpCloseHandle(hConnect);
				WinHttpCloseHandle(hSession);
			};

			if (!WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
				!WinHttpReceiveResponse(hRequest, nullptr))
			{
				if (cancelFlag.load())
				{
					outCancelled = true;
				}
				else
				{
					outError = "HTTP request failed (WinHTTP error " + std::to_string(GetLastError()) + ").";
				}
				cleanup();
				return false;
			}

			DWORD statusCode = 0;
			DWORD statusSize = sizeof(statusCode);
			if (!WinHttpQueryHeaders(
				hRequest,
				WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
				WINHTTP_HEADER_NAME_BY_INDEX,
				&statusCode,
				&statusSize,
				WINHTTP_NO_HEADER_INDEX))
			{
				outError = "Failed to read HTTP status code.";
				cleanup();
				return false;
			}

			if (statusCode < 200 || statusCode >= 300)
			{
				outError = "Server returned HTTP " + std::to_string(statusCode) + " for: " + url;
				cleanup();
				return false;
			}

			DWORD ctLen = 0;
			WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_TYPE, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &ctLen, WINHTTP_NO_HEADER_INDEX);
			if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && ctLen > 0)
			{
				std::wstring wCt(ctLen / sizeof(wchar_t), L'\0');
				if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_TYPE, WINHTTP_HEADER_NAME_BY_INDEX, wCt.data(), &ctLen, WINHTTP_NO_HEADER_INDEX))
				{
					while (!wCt.empty() && wCt.back() == L'\0')
						wCt.pop_back();
					outContentType = IO::wideStringToMb(wCt);
				}
			}

			DWORD avail = 0;
			while (true)
			{
				if (cancelFlag.load())
				{
					outCancelled = true;
					cleanup();
					return false;
				}

				avail = 0;
				if (!WinHttpQueryDataAvailable(hRequest, &avail))
				{
					outError = "Failed while reading response (WinHTTP error " + std::to_string(GetLastError()) + ").";
					cleanup();
					return false;
				}
				if (avail == 0)
					break;

				if (outBytes.size() + avail > MAX_DOWNLOAD_BYTES)
				{
					outError = "Download exceeded 150 MB safety limit.";
					cleanup();
					return false;
				}

				const size_t offset = outBytes.size();
				outBytes.resize(offset + avail);
				DWORD readBytes = 0;
				if (!WinHttpReadData(hRequest, outBytes.data() + offset, avail, &readBytes))
				{
					outError = "Failed to read HTTP body (WinHTTP error " + std::to_string(GetLastError()) + ").";
					cleanup();
					return false;
				}
				outBytes.resize(offset + readBytes);
			}

			cleanup();
			return true;
#else
			// Cross-platform fallback via curl CLI
			std::string safeUrl;
			safeUrl.reserve(url.size() + 4);
			for (char c : url)
			{
				if (c == '\'')
					safeUrl += "'\\''";
				else
					safeUrl.push_back(c);
			}
			std::string cmd = "curl -fsSL '" + safeUrl + "'";
			FILE* pipe = popen(cmd.c_str(), "r");
			if (!pipe)
			{
				outError = "Failed to invoke curl for HTTP download.";
				return false;
			}
			uint8_t buf[16384];
			size_t n = 0;
			while ((n = fread(buf, 1, sizeof(buf), pipe)) > 0)
			{
				if (cancelFlag.load())
				{
					pclose(pipe);
					outCancelled = true;
					return false;
				}
				if (outBytes.size() + n > MAX_DOWNLOAD_BYTES)
				{
					pclose(pipe);
					outError = "Download exceeded 150 MB safety limit.";
					return false;
				}
				outBytes.insert(outBytes.end(), buf, buf + n);
			}
			int rc = pclose(pipe);
			if (rc != 0)
			{
				outError = "Download failed (curl exit code " + std::to_string(rc) + ").";
				return false;
			}
			return true;
#endif
		}

		bool writeBinaryFile(const std::string& path, const std::vector<uint8_t>& bytes, std::string& outError)
		{
			std::ofstream ofs(std::filesystem::path(IO::mbToWideStr(path)), std::ios::binary | std::ios::trunc);
			if (!ofs.is_open())
			{
				outError = "Failed to open file for writing: " + path;
				return false;
			}
			if (!bytes.empty())
			{
				ofs.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
			}
			ofs.flush();
			if (!ofs.good())
			{
				outError = "Failed to write file contents: " + path;
				return false;
			}
			ofs.close();
			return true;
		}
	}

	SonolusImporter::~SonolusImporter()
	{
		shutdown();
	}

	void SonolusImporter::shutdown()
	{
		cancelRequested.store(true);
		joinWorker();
	}

	void SonolusImporter::joinWorker()
	{
		if (workerThread.joinable())
			workerThread.join();
	}

	void SonolusImporter::setStatus(const std::string& text)
	{
		std::lock_guard<std::mutex> lock(statusMutex);
		statusText = text;
	}

	std::string SonolusImporter::getStatus()
	{
		std::lock_guard<std::mutex> lock(statusMutex);
		return statusText;
	}

	void SonolusImporter::startDownload(const std::string& rawUrl)
	{
		joinWorker();
		lastMessage.clear();
		lastMessageIsError = false;
		pendingResult = {};
		cancelRequested.store(false);
		workerDone.store(false);

		ParsedSonolusUrl parsed{};
		std::string parseErr;
		if (!parseSonolusLevelUrl(rawUrl, parsed, parseErr))
		{
			lastMessage = parseErr;
			lastMessageIsError = true;
			return;
		}

		isFetching.store(true);
		setStatus("Fetching level info...");

		workerThread = std::thread([this, parsed]() {
			SonolusDownloadResult res{};
			bool cancelled = false;
			std::string err;

			// 1. Fetch level details JSON
			std::vector<uint8_t> metaBytes;
			std::string metaCt;
			if (!httpGetBytes(parsed.apiUrl, cancelRequested, metaBytes, metaCt, cancelled, err))
			{
				res.cancelled = cancelled;
				res.errorMessage = cancelled ? "" : ("Failed to fetch level metadata: " + err);
				pendingResult = std::move(res);
				workerDone.store(true);
				return;
			}

			nlohmann::json root;
			try
			{
				root = nlohmann::json::parse(metaBytes.begin(), metaBytes.end());
			}
			catch (const std::exception& e)
			{
				res.errorMessage = std::string("Invalid JSON from server: ") + e.what();
				pendingResult = std::move(res);
				workerDone.store(true);
				return;
			}

			if (!root.contains("item") || !root["item"].is_object())
			{
				res.errorMessage = "Server response is missing the 'item' object.";
				pendingResult = std::move(res);
				workerDone.store(true);
				return;
			}

			const auto& item = root["item"];
			res.title = item.value("title", parsed.levelName);
			res.artists = item.value("artists", std::string());
			res.sanitizedTitle = sanitizeFilename(res.title);

			if (item.contains("rating"))
			{
				if (item["rating"].is_number())
				{
					res.rating = std::to_string(static_cast<int>(std::lround(item["rating"].get<double>())));
					res.hasRating = true;
				}
				else if (item["rating"].is_string())
				{
					const std::string rStr = IO::trim(item["rating"].get<std::string>());
					if (!rStr.empty())
					{
						res.rating = rStr;
						res.hasRating = true;
					}
				}
			}

			if (!item.contains("bgm") || !item["bgm"].is_object() || !item["bgm"].contains("url") || !item["bgm"]["url"].is_string())
			{
				res.errorMessage = "Level metadata is missing the BGM resource URL.";
				pendingResult = std::move(res);
				workerDone.store(true);
				return;
			}
			if (!item.contains("data") || !item["data"].is_object() || !item["data"].contains("url") || !item["data"]["url"].is_string())
			{
				res.errorMessage = "Level metadata is missing the chart data resource URL.";
				pendingResult = std::move(res);
				workerDone.store(true);
				return;
			}

			const std::string bgmUrl = resolveSrlUrl(item["bgm"]["url"].get<std::string>(), parsed);
			const std::string dataUrl = resolveSrlUrl(item["data"]["url"].get<std::string>(), parsed);

			// 2. Download BGM file
			setStatus("Downloading BGM for \"" + res.title + "\"...");
			std::string bgmCt;
			if (!httpGetBytes(bgmUrl, cancelRequested, res.bgmBytes, bgmCt, cancelled, err))
			{
				res.cancelled = cancelled;
				res.errorMessage = cancelled ? "" : ("Failed to download BGM: " + err);
				pendingResult = std::move(res);
				workerDone.store(true);
				return;
			}
			if (res.bgmBytes.empty())
			{
				res.errorMessage = "Downloaded BGM file is empty.";
				pendingResult = std::move(res);
				workerDone.store(true);
				return;
			}

			const DetectedAudioInfo audioInfo = detectAudioFormat(res.bgmBytes, bgmCt, bgmUrl);
			res.detectedAudioExt = audioInfo.ext;
			res.detectedAudioLabel = audioInfo.label;
			res.audioSupportedByEditor = audioInfo.supported;

			// 3. Download chart data file
			setStatus("Downloading chart data for \"" + res.title + "\"...");
			std::vector<uint8_t> rawDataBytes;
			std::string dataCt;
			if (!httpGetBytes(dataUrl, cancelRequested, rawDataBytes, dataCt, cancelled, err))
			{
				res.cancelled = cancelled;
				res.errorMessage = cancelled ? "" : ("Failed to download chart data: " + err);
				pendingResult = std::move(res);
				workerDone.store(true);
				return;
			}
			if (rawDataBytes.empty())
			{
				res.errorMessage = "Downloaded chart data file is empty.";
				pendingResult = std::move(res);
				workerDone.store(true);
				return;
			}

			// Verify gzip magic (0x1F 0x8B) or compress raw JSON
			if (rawDataBytes.size() >= 2 && rawDataBytes[0] == 0x1F && rawDataBytes[1] == 0x8B)
			{
				res.dataBytes = std::move(rawDataBytes);
			}
			else
			{
				size_t firstNonWs = 0;
				while (firstNonWs < rawDataBytes.size() &&
					(rawDataBytes[firstNonWs] == ' ' || rawDataBytes[firstNonWs] == '\t' ||
					 rawDataBytes[firstNonWs] == '\r' || rawDataBytes[firstNonWs] == '\n'))
				{
					++firstNonWs;
				}
				if (firstNonWs < rawDataBytes.size() && rawDataBytes[firstNonWs] == '{')
				{
					if (!gzipCompressBytes(rawDataBytes, res.dataBytes))
					{
						res.errorMessage = "Failed to gzip-compress raw JSON chart data.";
						pendingResult = std::move(res);
						workerDone.store(true);
						return;
					}
				}
				else
				{
					res.errorMessage = "Downloaded chart data is neither gzip (.gz) nor valid JSON.";
					pendingResult = std::move(res);
					workerDone.store(true);
					return;
				}
			}

			// 4. Optional cover / thumbnail download (non-fatal if absent or failed)
			if (item.contains("cover") && item["cover"].is_object() &&
				item["cover"].contains("url") && item["cover"]["url"].is_string())
			{
				const std::string coverUrl = resolveSrlUrl(item["cover"]["url"].get<std::string>(), parsed);
				if (!coverUrl.empty())
				{
					setStatus("Downloading cover thumbnail for \"" + res.title + "\"...");
					std::string coverCt;
					std::string coverErr;
					bool coverCancelled = false;
					if (httpGetBytes(coverUrl, cancelRequested, res.coverBytes, coverCt, coverCancelled, coverErr) && !res.coverBytes.empty())
					{
						const DetectedImageInfo coverInfo = detectImageFormat(res.coverBytes, coverCt, coverUrl);
						res.coverExt = coverInfo.ext;
						res.coverLabel = coverInfo.label;
						res.hasCover = true;
					}
					else if (coverCancelled)
					{
						res.cancelled = true;
						pendingResult = std::move(res);
						workerDone.store(true);
						return;
					}
					else
					{
						res.coverBytes.clear();
					}
				}
			}

			// 5. Optional background download + BackgroundConfiguration (blur & mask) unpacking (non-fatal)
			nlohmann::json bgItem;
			if (item.contains("useBackground") && item["useBackground"].is_object())
			{
				const auto& ub = item["useBackground"];
				if (!ub.value("useDefault", true) && ub.contains("item") && ub["item"].is_object())
				{
					bgItem = ub["item"];
				}
			}
			if (bgItem.is_null() && item.contains("engine") && item["engine"].is_object() &&
				item["engine"].contains("background") && item["engine"]["background"].is_object())
			{
				bgItem = item["engine"]["background"];
			}

			if (bgItem.is_object())
			{
				std::string bgSource = bgItem.value("source", std::string());

				// If bgItem has a name but lacks image or configuration SRLs, try fetching the full background entity
				const bool hasBgImageSrl = bgItem.contains("image") && bgItem["image"].is_object() &&
					bgItem["image"].contains("url") && bgItem["image"]["url"].is_string();
				const bool hasBgConfigSrl = bgItem.contains("configuration") && bgItem["configuration"].is_object() &&
					bgItem["configuration"].contains("url") && bgItem["configuration"]["url"].is_string();

				if ((!hasBgImageSrl || !hasBgConfigSrl) && bgItem.contains("name") && bgItem["name"].is_string())
				{
					const std::string bgName = bgItem["name"].get<std::string>();
					if (!bgName.empty())
					{
						const std::string bgDetailUrl = resolveSrlUrlForSource("/sonolus/backgrounds/" + bgName, bgSource, parsed);
						std::vector<uint8_t> bgDetailBytes;
						std::string bgDetailCt, bgDetailErr;
						bool bgDetailCancelled = false;
						if (httpGetBytes(bgDetailUrl, cancelRequested, bgDetailBytes, bgDetailCt, bgDetailCancelled, bgDetailErr) && !bgDetailBytes.empty())
						{
							try
							{
								auto bgDetailJson = nlohmann::json::parse(bgDetailBytes.begin(), bgDetailBytes.end());
								if (bgDetailJson.contains("item") && bgDetailJson["item"].is_object())
								{
									bgItem = bgDetailJson["item"];
									if (bgItem.contains("source") && bgItem["source"].is_string())
										bgSource = bgItem["source"].get<std::string>();
								}
							}
							catch (...) {}
						}
						else if (bgDetailCancelled)
						{
							res.cancelled = true;
							pendingResult = std::move(res);
							workerDone.store(true);
							return;
						}
					}
				}

				std::string rawBgImgUrl;
				if (bgItem.contains("image") && bgItem["image"].is_object() &&
					bgItem["image"].contains("url") && bgItem["image"]["url"].is_string())
				{
					rawBgImgUrl = bgItem["image"]["url"].get<std::string>();
				}
				else if (bgItem.contains("thumbnail") && bgItem["thumbnail"].is_object() &&
					bgItem["thumbnail"].contains("url") && bgItem["thumbnail"]["url"].is_string())
				{
					rawBgImgUrl = bgItem["thumbnail"]["url"].get<std::string>();
				}

				if (!rawBgImgUrl.empty())
				{
					const std::string bgImgUrl = resolveSrlUrlForSource(rawBgImgUrl, bgSource, parsed);
					setStatus("Downloading background for \"" + res.title + "\"...");
					std::string bgCt, bgErr;
					bool bgCancelled = false;
					if (httpGetBytes(bgImgUrl, cancelRequested, res.bgBytes, bgCt, bgCancelled, bgErr) && !res.bgBytes.empty())
					{
						const DetectedImageInfo bgInfo = detectImageFormat(res.bgBytes, bgCt, bgImgUrl);
						res.bgExt = bgInfo.ext;
						res.bgLabel = bgInfo.label;
						res.hasBackground = true;
					}
					else if (bgCancelled)
					{
						res.cancelled = true;
						pendingResult = std::move(res);
						workerDone.store(true);
						return;
					}
					else
					{
						res.bgBytes.clear();
					}
				}

				if (res.hasBackground && bgItem.contains("configuration") && bgItem["configuration"].is_object() &&
					bgItem["configuration"].contains("url") && bgItem["configuration"]["url"].is_string())
				{
					const std::string bgCfgUrl = resolveSrlUrlForSource(bgItem["configuration"]["url"].get<std::string>(), bgSource, parsed);
					std::vector<uint8_t> rawCfgBytes;
					std::string cfgCt, cfgErr;
					bool cfgCancelled = false;
					if (httpGetBytes(bgCfgUrl, cancelRequested, rawCfgBytes, cfgCt, cfgCancelled, cfgErr) && !rawCfgBytes.empty())
					{
						std::vector<uint8_t> jsonBytes;
						if (rawCfgBytes.size() >= 2 && rawCfgBytes[0] == 0x1F && rawCfgBytes[1] == 0x8B)
						{
							if (!gzipDecompressBytes(rawCfgBytes, jsonBytes))
								jsonBytes.clear();
						}
						else
						{
							jsonBytes = std::move(rawCfgBytes);
						}

						if (!jsonBytes.empty())
						{
							try
							{
								auto cfgJson = nlohmann::json::parse(jsonBytes.begin(), jsonBytes.end());
								if (cfgJson.is_object())
								{
									bool hasAnyCfg = false;
									if (cfgJson.contains("blur") && cfgJson["blur"].is_number())
									{
										res.bgBlur = std::clamp(cfgJson["blur"].get<float>(), 0.0f, 1.0f);
										hasAnyCfg = true;
									}
									if (cfgJson.contains("mask") && cfgJson["mask"].is_string())
									{
										float parsedMask[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
										if (parseSonolusMaskColor(cfgJson["mask"].get<std::string>(), parsedMask))
										{
											res.bgMask[0] = parsedMask[0];
											res.bgMask[1] = parsedMask[1];
											res.bgMask[2] = parsedMask[2];
											res.bgMask[3] = parsedMask[3];
											hasAnyCfg = true;
										}
									}
									res.hasBgConfig = hasAnyCfg;
								}
							}
							catch (...) {}
						}
					}
					else if (cfgCancelled)
					{
						res.cancelled = true;
						pendingResult = std::move(res);
						workerDone.store(true);
						return;
					}
				}
			}

			res.succeeded = true;
			pendingResult = std::move(res);
			workerDone.store(true);
		});
	}

	bool SonolusImporter::updateModal(SonolusImportedFiles& outFiles)
	{
		outFiles = {};
		if (openModal)
		{
			ImGui::OpenPopup("Load from Sonolus###load_sonolus_modal");
			openModal = false;
			if (!isFetching.load())
			{
				lastMessage.clear();
				lastMessageIsError = false;
			}
		}

		bool completedSave = false;

		const ImGuiViewport* mainVp = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(mainVp->GetWorkCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		constexpr float modalW = 540.0f;
		ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, std::max(220.0f, mainVp->WorkSize.y * 0.85f)));
		ImGui::SetNextWindowViewport(mainVp->ID);

		if (ImGui::BeginPopupModal("Load from Sonolus###load_sonolus_modal", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize))
		{
			const bool fetching = isFetching.load();

			if (fetching && workerDone.load())
			{
				joinWorker();
				isFetching.store(false);
				workerDone.store(false);

				SonolusDownloadResult res = std::move(pendingResult);
				pendingResult = {};

				if (res.cancelled)
				{
					lastMessage = "Download cancelled.";
					lastMessageIsError = false;
				}
				else if (!res.succeeded)
				{
					lastMessage = res.errorMessage.empty() ? "Download failed." : res.errorMessage;
					lastMessageIsError = true;
				}
				else
				{
					// Warn if audio format isn't natively decoded by MMW4A, but still let the user save it
					if (!res.audioSupportedByEditor)
					{
						IO::messageBox(
							"Load from Sonolus",
							"Detected BGM format (" + res.detectedAudioLabel + ", " + res.detectedAudioExt +
							") may not be natively supported by MikuMikuWorld for Aurora.\n\n"
							"You can still save both files now and convert the audio file afterwards if needed.",
							IO::MessageBoxButtons::Ok,
							IO::MessageBoxIcon::Warning,
							Application::windowState.windowHandle);
					}

					// Dialog 1: Save BGM file
					IO::FileDialog bgmDlg("Open Audio File", Application::windowState.windowHandle);
					bgmDlg.title = "Save Sonolus BGM (" + res.detectedAudioLabel + ")";
					bgmDlg.inputFilename = res.sanitizedTitle + res.detectedAudioExt;
					bgmDlg.defaultExtension = res.detectedAudioExt;
					bgmDlg.filters = {
						{ res.detectedAudioLabel + " (*" + res.detectedAudioExt + ")", "*" + res.detectedAudioExt },
						{ "Audio Files", "*.mp3;*.wav;*.flac;*.ogg;*.opus" },
						{ "All Files", "*.*" }
					};

					if (bgmDlg.saveFile() != IO::FileDialogResult::OK || bgmDlg.outputFilename.empty())
					{
						lastMessage = "Cancelled (BGM save dialog cancelled).";
						lastMessageIsError = false;
					}
					else
					{
						std::string bgmPath = bgmDlg.outputFilename;
						if (IO::File::getFileExtension(bgmPath).empty())
							bgmPath += res.detectedAudioExt;

						// Dialog 2: Save Chart Data (.gz)
						IO::FileDialog dataDlg("Save Chart", Application::windowState.windowHandle);
						dataDlg.title = "Save Sonolus Chart Data (.gz)";
						dataDlg.inputFilename = res.sanitizedTitle + ".gz";
						dataDlg.defaultExtension = ".gz";
						try
						{
							auto parent = std::filesystem::path(IO::mbToWideStr(bgmPath)).parent_path();
							if (!parent.empty())
								dataDlg.initialDirectory = IO::wideStringToMb(parent.wstring());
						}
						catch (...) {}

						if (dataDlg.saveFile() != IO::FileDialogResult::OK || dataDlg.outputFilename.empty())
						{
							lastMessage = "Cancelled (Chart data save dialog cancelled).";
							lastMessageIsError = false;
						}
						else
						{
							std::string dataPath = dataDlg.outputFilename;
							if (toLowerCopy(IO::File::getFileExtension(dataPath)) != ".gz")
								dataPath += ".gz";

							std::string writeErr;
							if (!writeBinaryFile(bgmPath, res.bgmBytes, writeErr))
							{
								lastMessage = writeErr;
								lastMessageIsError = true;
							}
							else if (!writeBinaryFile(dataPath, res.dataBytes, writeErr))
							{
								lastMessage = writeErr;
								lastMessageIsError = true;
							}
							else
							{
								outFiles.chartPath = dataPath;
								outFiles.bgmPath = bgmPath;
								outFiles.hasRating = res.hasRating;
								outFiles.rating = res.rating;

								std::string parentDir;
								try
								{
									auto parent = std::filesystem::path(IO::mbToWideStr(dataPath)).parent_path();
									if (!parent.empty())
										parentDir = IO::wideStringToMb(parent.wstring());
								}
								catch (...) {}

								// Dialog 3 (OPTIONAL): Save Cover / Thumbnail
								if (res.hasCover && !res.coverBytes.empty())
								{
									IO::FileDialog coverDlg("Open Image File", Application::windowState.windowHandle);
									coverDlg.title = "Save Sonolus Cover / Thumbnail (Cancel to skip)";
									coverDlg.inputFilename = res.sanitizedTitle + "_cover" + res.coverExt;
									coverDlg.defaultExtension = res.coverExt;
									coverDlg.filters = {
										{ res.coverLabel + " (*" + res.coverExt + ")", "*" + res.coverExt },
										{ "Image Files", "*.png;*.jpg;*.jpeg;*.webp;*.bmp" },
										{ "All Files", "*.*" }
									};
									coverDlg.initialDirectory = parentDir;

									if (coverDlg.saveFile() == IO::FileDialogResult::OK && !coverDlg.outputFilename.empty())
									{
										std::string coverPath = coverDlg.outputFilename;
										if (IO::File::getFileExtension(coverPath).empty())
											coverPath += res.coverExt;
										std::string coverErr;
										if (writeBinaryFile(coverPath, res.coverBytes, coverErr))
										{
											outFiles.coverPath = coverPath;
										}
									}
								}

								// Dialog 4 (OPTIONAL): Save Background Image
								if (res.hasBackground && !res.bgBytes.empty())
								{
									IO::FileDialog bgDlg("Open Image File", Application::windowState.windowHandle);
									bgDlg.title = "Save Sonolus Background Image (Cancel to skip)";
									bgDlg.inputFilename = res.sanitizedTitle + "_bg" + res.bgExt;
									bgDlg.defaultExtension = res.bgExt;
									bgDlg.filters = {
										{ res.bgLabel + " (*" + res.bgExt + ")", "*" + res.bgExt },
										{ "Image Files", "*.png;*.jpg;*.jpeg;*.webp;*.bmp" },
										{ "All Files", "*.*" }
									};
									bgDlg.initialDirectory = parentDir;

									if (bgDlg.saveFile() == IO::FileDialogResult::OK && !bgDlg.outputFilename.empty())
									{
										std::string bgPath = bgDlg.outputFilename;
										if (IO::File::getFileExtension(bgPath).empty())
											bgPath += res.bgExt;
										std::string bgErr;
										if (writeBinaryFile(bgPath, res.bgBytes, bgErr))
										{
											outFiles.bgImagePath = bgPath;
											outFiles.hasBgConfig = res.hasBgConfig;
											outFiles.bgBlur = res.bgBlur;
											outFiles.bgMask[0] = res.bgMask[0];
											outFiles.bgMask[1] = res.bgMask[1];
											outFiles.bgMask[2] = res.bgMask[2];
											outFiles.bgMask[3] = res.bgMask[3];
										}
									}
								}

								lastMessage.clear();
								lastMessageIsError = false;
								completedSave = true;
								ImGui::CloseCurrentPopup();
							}
						}
					}
				}
			}

			ImGui::TextUnformatted("Sonolus Level URL");
			ImGui::BeginDisabled(isFetching.load());
			ImGui::SetNextItemWidth(modalW - 96.0f);
			const bool enterPressed = ImGui::InputText("##sonolus_url", &urlInput, ImGuiInputTextFlags_EnterReturnsTrue);
			ImGui::SameLine();
			if (ImGui::Button("Paste", ImVec2(64.0f, 0.0f)))
			{
				const char* clip = ImGui::GetClipboardText();
				if (clip)
					urlInput = clip;
			}
			ImGui::EndDisabled();

			ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + modalW - 32.0f);
			ImGui::TextDisabled("Supports open.sonolus.com/.../levels/..., sonolus://.../levels/..., or direct server level URLs.");
			ImGui::PopTextWrapPos();

			if (isFetching.load())
			{
				ImGui::Spacing();
				ImGui::Separator();
				ImGui::TextUnformatted(getStatus().c_str());
			}
			else if (!lastMessage.empty())
			{
				ImGui::Spacing();
				ImGui::Separator();
				ImVec4 col = lastMessageIsError ? ImVec4(1.0f, 0.45f, 0.45f, 1.0f) : ImVec4(0.80f, 0.85f, 0.90f, 1.0f);
				ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + modalW - 32.0f);
				ImGui::TextColored(col, "%s", lastMessage.c_str());
				ImGui::PopTextWrapPos();
			}

			ImGui::Spacing();
			ImGui::Separator();

			if (isFetching.load())
			{
				if (ImGui::Button("Cancel", ImVec2(120.0f, 0.0f)))
				{
					cancelRequested.store(true);
					setStatus("Cancelling...");
				}
			}
			else
			{
				const bool canFetch = !IO::trim(urlInput).empty();
				ImGui::BeginDisabled(!canFetch);
				if (ImGui::Button("Download & Load", ImVec2(140.0f, 0.0f)) || (enterPressed && canFetch))
				{
					startDownload(urlInput);
				}
				ImGui::EndDisabled();
				ImGui::SameLine();
				if (ImGui::Button("Close", ImVec2(100.0f, 0.0f)))
				{
					ImGui::CloseCurrentPopup();
				}
			}

			ImGui::EndPopup();
		}

		return completedSave;
	}
}
