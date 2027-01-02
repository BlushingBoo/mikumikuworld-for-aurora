#pragma once

#include <chrono>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "../ScoreContext.h"
#include "LiveConvert.h"
#include "LiveSession.h"

namespace MikuMikuWorld::Live
{
	/// @brief The color of somebody, as everyone sees it
	uint32_t colorOf(int slot);
	/// @brief The name of somebody, or a made-up one
	std::string nameOf(int slot, const std::string& name);

	/// @brief Keeps the open chart and a shared one the same
	class Editor
	{
	  public:
		enum class Status
		{
			Off,
			/// @brief Sharing the open chart, or joining the one of somebody else
			Connecting,
			On,
			/// @brief In a session whose server doesn't answer. Edits are kept and sent once it does.
			Interrupted
		};

		/// @brief A chart that was open until the host opened another one
		struct OldChart
		{
			MikuMikuWorld::Score score;
			EditorScoreData data;
			std::string name;
			/// @brief There is nothing in it
			bool isEmpty{};
		};

		/// @brief Something the rest of the program has to do
		struct Hooks
		{
			/// @brief Ask whether the open chart may be replaced. Gives whether it may.
			std::function<bool()> mayReplace;
			/// @brief Put an empty chart in place of the open one
			std::function<void()> reset;
			/// @brief The host has opened another chart. Gets the one from before, which is no longer open.
			std::function<void(const OldChart& old, const std::string& name)> replaced;
			/// @brief The chart has changed without the person doing anything
			std::function<void()> changed;
			std::function<void(const std::string& filename)> openMusic;
			/// @brief Music files that were open before, to look for the song of a shared chart
			std::function<std::vector<std::string>()> knownMusic;
			/// @brief Where songs from others go unless the person picks a folder
			std::string songFolder;
		};

		explicit Editor(ScoreContext& context) : context{ context } {}
		~Editor();
		void setHooks(Hooks next) { hooks = std::move(next); }

		/// @brief Share the open chart
		void share(const std::string& server);
		/// @brief Edit the chart behind an invite link together with others
		void join(const Address& address);
		/// @brief The chart stays here as one's own copy
		/// @param forGood A host hands over the role right away. Otherwise it is kept for a while.
		void leave(bool forGood = true);
		/// @brief Leave and go on with one's own copy, which a notice tells
		void leaveWithCopy();
		/// @brief Another chart is about to be opened. A host takes everyone along, anybody else leaves.
		/// @param leaveAnyway Leave even as the host
		void beforeAnotherChart(bool leaveAnyway);
		/// @brief Another chart was opened. A host shares it with the next update, when its song is known as well.
		void afterAnotherChart() { isReplaced = isHost(); }
		/// @brief Leave because the program ends, and wait a moment for the last edits to be sent
		void shutDown();

		/// @brief Has to be called with every frame
		/// @param busy Whether the person is in the middle of something, when the chart must not change underneath
		void update(bool busy);

		Status getStatus() const;
		bool isActive() const { return session && session->getState() == Session::State::On; }
		/// @brief Why the last attempt failed or the session ended
		Why getWhy() const { return why; }
		std::string getLink() const { return session ? session->getAddress().link() : ""; }

		/// @brief Whether one is the host of a shared chart
		bool isHost() const { return session && context.takeStep && session->isHost(); }
		/// @brief Whether somebody else is, so that one can't change the song or open another chart without leaving
		bool isGuest() const { return session && context.takeStep && session->hasHosts() && !session->isHost(); }
		/// @brief Whether the song may be changed. That goes for one's own copy of a song that is missing here as well.
		bool mayChangeSong() const { return !isGuest() || missingSong || ownSong; }
		/// @brief Hand over the role of the host
		void makeHost(const Person& person);
		/// @brief Send someone away
		/// @param rollBack Also go back to the chart from before their first edit
		void kick(const Person& person, bool rollBack);
		/// @brief What the chart was like before somebody's first edit
		std::pair<Visits::Kind, const Before*> getBefore(const Person& person) const;

		const std::vector<Person>& getPeople() const;
		int getSlot() const { return session ? session->getSlot() : 0; }
		/// @brief The selected objects of somebody in the numbers of this editor
		const std::vector<std::pair<Converter::Kind, int>>& getSelection(const Person& person) const;

		std::vector<ChatLine> getLines() const;
		/// @brief Raised whenever there are new messages
		int getChatRevision() const { return chatRevision; }
		void say(const std::string& text);
		/// @brief The name or the cursor is another one now
		void tell();

		/// @brief The name of the shared chart, which has no file here yet
		const std::string& getSuggestedName() const { return suggestedName; }
		/// @brief The song of the shared chart, if it isn't open here
		const std::optional<Song>& getMissingSong() const { return missingSong; }
		/// @brief How much of the song has arrived, if somebody is sending it
		std::optional<float> getSongProgress() const { return session ? session->getPost().getProgress() : std::nullopt; }
		/// @brief Whether the song couldn't be sent
		bool hasSongFailed() const { return !songAsked.empty(); }
		/// @brief Whether anyone there has it
		bool canAskForSong() const;
		/// @brief Ask for the song again
		void retrySong();
		/// @brief Whether somebody could send the song, but the person has to choose a place for it first
		bool needsSongFile() const;
		/// @brief Whether the song came, but couldn't be saved
		bool hasSongSaveFailed() const { return songUnsaved; }
		/// @brief Save the song under this name as soon as it is here
		void setSongFile(const std::string& filename);
		/// @brief The name of the missing song as a file name
		std::string getSongFilename() const;
		const std::string& getDefaultSongFolder() const { return hooks.songFolder; }

		/// @brief A short notice, such as that one has left because another chart was opened
		const std::string& getNotice() const { return notice; }
		/// @brief Raised with every notice
		int getNoticeCount() const { return noticeCount; }

	  private:
		ScoreContext& context;
		Hooks hooks;
		std::unique_ptr<Session> session;
		/// @brief The session that is being joined, while an interrupted one may still take in edits
		std::unique_ptr<Session> next;
		std::optional<Converter> converter;
		/// @brief The chart as the editor shows it, in terms of the shared one
		Score baseline;
		int seenRevision{};
		int joinRevision{};
		Why why{};
		int chatRevision{};
		std::string suggestedName;
		std::string notice;
		int noticeCount{};
		/// @brief The host has opened another chart that the others don't have yet
		bool isReplaced{};
		bool wasHost{};
		/// @brief The persons that the host's orders are about, in the order of these
		struct Order
		{
			std::string name;
			std::optional<Score> rollBack;
		};
		std::deque<Order> orders;
		/// @brief The chart to go back to as soon as the last edits of the one who was sent away are here
		std::optional<Score> rollBackTo;
		/// @brief When to try again to get back into a chart
		std::chrono::steady_clock::time_point rejoinAt{};

		std::string songFile;
		/// @brief The song that was open before a shared chart took its place
		std::string earlierSong;
		std::optional<Song> openSong;
		std::optional<Song> wantedSong;
		std::optional<Song> missingSong;
		/// @brief A file that was opened here because the shared song is missing
		bool ownSong{};
		/// @brief How often each person was asked for the song
		std::map<std::string, int> songAsked;

		mutable std::map<std::string, std::pair<std::vector<Id>, std::vector<std::pair<Converter::Kind, int>>>> selections;

		Here here() const;
		void notify(const char* key, const std::string& name = "");
		const Person* findPerson(const std::string& id) const;
		void begin();
		void forgetSong();
		void shareOtherChart();
		void openOtherChart(const std::string& name);
		void updateOrders(bool busy);
		void rollBack(const Score& then);
		void stop(bool forGood = true);
		void enter(std::unique_ptr<Session> joined);
		void sendEdits(bool busy);
		void show(const Score& view, const MikuMikuWorld::Score* hiddenAs = nullptr);
		void takeStep(const MikuMikuWorld::Score& from, const MikuMikuWorld::Score& to);
		void updateSong(bool busy);
		void askForSong();
		/// @brief The place that was chosen for the missing song
		std::string songTarget;
		bool songUnsaved{};
		/// @brief Look for a song among the files that were open or came from others before
		std::string findSong(const Song& song) const;
		void keepSong(const SongPost::Arrival& arrival);
	};

	/// @brief Tell a song file apart from others by its name, its size and its beginning
	std::optional<Song> identifySong(const std::string& filename);
}
