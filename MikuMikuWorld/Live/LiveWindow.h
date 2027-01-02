#pragma once

#include <string>
#include <unordered_map>
#include <unordered_set>

#include "LiveEditor.h"

struct ImRect;

namespace MikuMikuWorld
{
	class ScoreEditorTimeline;
}

namespace MikuMikuWorld::Live
{
	/// @brief Everything there is to see about editing together: the buttons in the toolbar, the window with the
	/// invite link and the settings, and the chat
	class Window
	{
	  public:
		/// @brief Whether the window with the invite link and the settings is open
		bool open{ false };

		void drawToolbar(Editor& live);
		/// @param openSong Called when the person wants to choose the song file of the shared chart
		void update(Editor& live, ScoreContext& context, ScoreEditorTimeline& timeline, const std::function<void()>& openSong);
		/// @brief Draw the chat on top of everything else. Without a session there is none.
		/// @param timeline The area of the timeline, whose lower left corner the chat sits in until it is moved elsewhere
		void updateChat(Editor& live, const ImRect& timeline);

		/// @brief Whether the chat is being moved or resized
		bool isDragging() const { return dragging; }
		/// @brief Whether the person is using one of these windows, and not the editor itself
		bool isInUse() const;

	  private:
		std::string link;
		std::string linkError;
		std::string serverEdit;
		std::string nameEdit;
		bool settingsRead{ false };
		Why lastWhy{};
		double copiedUntil{ 0 };
		bool neededSong{ false };
		std::string lastNotice;
		double noticeUntil{ 0 };

		// Chat
		bool started{ false };
		bool chatOpen{ false };
		int unread{ 0 };
		int chatRevision{ -1 };
		std::vector<ChatLine> lines;
		std::unordered_set<std::string> known;
		/// @brief Messages that came a moment ago, and until when they are shown
		std::unordered_map<std::string, double> fresh;
		std::string message;
		bool focusMessage{ false };
		bool toEnd{ true };
		bool dragging{ false };
		float dragStart[6]{};

		void quickConnect(Editor& live);
		void drawStatus(Editor& live);
		void chooseSongFile(Editor& live);
		void drawPeople(Editor& live, ScoreContext& context, ScoreEditorTimeline& timeline);
		void drawSettings(Editor& live);
		void join(Editor& live, const std::string& text);
		void readChat(Editor& live);
		void drawLines(const std::vector<const ChatLine*>& shown, float width) const;
		void setChatOpen(bool isOpen);
	};
}
