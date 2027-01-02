#pragma once

/// Hands the song from one person to the other directly (WebRTC), so that it never goes through the server. The two
/// only need the server to find each other. Some networks don't allow it, then one opens the song file oneself.
/// Translated from src/live/songPost.ts of Aurora Eclipse Editor (AGPL-3.0, https://github.com/BlushingBoo/aurora-eclipse-editor).

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <json.hpp>

namespace MikuMikuWorld::Live
{
	class SongPost
	{
	  public:
		struct Hooks
		{
			/// @brief Have the server pass a letter on to somebody
			std::function<void(const std::string& to, const nlohmann::json& mail)> send;
			/// @brief The file of a song that is open here. An empty name if it isn't.
			std::function<std::string(const std::string& song)> file;
		};
		struct Arrival
		{
			std::string song;
			/// @brief Empty when it didn't work
			std::string bytes;
		};

		explicit SongPost(Hooks hooks);
		~SongPost();
		SongPost(const SongPost&) = delete;
		SongPost& operator=(const SongPost&) = delete;

		/// @brief Whether this build can do it at all
		static bool isAvailable();
		/// @brief Before the program ends
		static void finish();

		void ask(const std::string& from, const std::string& song);
		void receive(const std::string& from, const nlohmann::json& mail);
		/// @brief Those who left won't send anything any more
		void present(const std::vector<std::string>& people);
		/// @brief Has to be called all the time
		/// @return A song that has come, or couldn't come
		std::optional<Arrival> update();

		/// @brief Whether letters may be on their way
		bool isActive() const;
		/// @brief How much of the song has arrived, from 0 to 1
		std::optional<float> getProgress() const;

	  private:
		/// @brief One connection. The library's threads work with it, too.
		struct Wire;
		struct Asking
		{
			std::string key;
			std::string from;
			std::string song;
			std::shared_ptr<Wire> wire;
			bool isSent{};
		};
		struct Giving
		{
			std::string key;
			std::string to;
			std::shared_ptr<Wire> wire;
			bool isSent{};
		};

		Hooks hooks;
		std::optional<Asking> asking;
		std::vector<Giving> giving;
	};
}
