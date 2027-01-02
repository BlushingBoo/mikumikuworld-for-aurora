#pragma once

/// Talks to the server of Aurora Eclipse Editor about a shared chart.
/// Translated from src/live/session.ts of that editor (AGPL-3.0, https://github.com/BlushingBoo/aurora-eclipse-editor).

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "LiveModel.h"
#include "SongPost.h"

namespace MikuMikuWorld::Live
{
	/// @brief Why something didn't work
	enum class Why
	{
		None,
		/// @brief There is no such room
		Gone,
		/// @brief All places are taken
		Full,
		/// @brief Away for too long, so the place is gone
		Left,
		/// @brief Sent away by the host
		Kicked,
		/// @brief The server can't store shared charts, or isn't one of these at all
		Database,
		/// @brief No answer
		Offline,
		Other
	};

	/// @brief Sends one request after another
	class Transport
	{
	  public:
		struct Reply
		{
			/// @brief The HTTP status, or 0 if there was no answer
			int status{};
			/// @brief Whether the answer comes from the function and not from the host around it
			bool marked{};
			std::string body;
		};

		virtual ~Transport() = default;
		virtual Reply post(const std::string& body) = 0;
		/// @brief Gives up on a request. Called from another thread.
		virtual void cancel() {}
	};

	/// @brief Where a shared chart lives
	struct Address
	{
		/// @brief The address of the editor in the browser, without the name of the page or a query
		std::string server;
		std::string room;

		std::string link() const { return server + "?live=" + room; }
		/// @brief Read an invite link, or only the name of a room
		/// @param server The server to use when the text doesn't name one
		static std::optional<Address> parse(const std::string& text, const std::string& server);
		/// @brief Bring the address of a server into the form used here
		/// @return An empty text if it isn't one
		static std::string cleanServer(const std::string& text);
	};

	std::unique_ptr<Transport> makeTransport(const std::string& server);

	/// @brief What the others see of someone
	struct Here
	{
		std::string name;
		/// @brief Position of the playback cursor
		int tick{};
		/// @brief Selected objects
		std::vector<Id> selection;
		/// @brief The layer's key
		std::string layer;
		/// @brief Id of the song that is open, which others can ask for
		std::string song;
	};

	struct Person
	{
		std::string me;
		/// @brief Stays the same when they come back after losing the connection
		std::string id;
		int slot{};
		/// @brief The only one who changes the song, opens another chart and sends others away
		bool host{};
		Here here;
	};

	/// @brief Finds the chart from before someone began to change it, over all the times that they connected
	class Visits
	{
	  public:
		enum class Kind
		{
			/// @brief They had begun before one came
			Unknown,
			/// @brief They haven't changed anything
			NoEdits,
			Known
		};

		/// @param now In milliseconds, by any clock
		void see(const std::string& id, const std::string& me, double now);
		std::pair<Kind, const Before*> of(const std::string& id, const BeforeList& before) const;
		/// @brief Those who were here already, and whose first edit isn't among the ones that the server still has
		void early(const std::vector<Person>& people, BeforeList& before) const;

	  private:
		struct Visit
		{
			std::set<std::string> mes;
			double seen{};
		};
		std::map<std::string, Visit> known;
	};

	class Session
	{
	  public:
		enum class State
		{
			Joining,
			On,
			Ended
		};

		/// @brief Share a chart
		static std::unique_ptr<Session> start(const Address& address, std::unique_ptr<Transport> transport, Score score,
		                                      const std::optional<Song>& song, const std::string& name);
		/// @param key What the server knew one by in this chart before, or an empty text
		/// @param earlier A connection to the same chart that was lost
		static std::unique_ptr<Session> join(const Address& address, std::unique_ptr<Transport> transport, const std::string& key,
		                                     const Session* earlier = nullptr);

		~Session();

		/// @brief Handle answers and ask again when it is time. Has to be called all the time.
		/// @param every The wish for how often to ask, in ms
		void update(const Here& here, double every);

		/// @brief Take in the edits that have come
		/// @param busy Whether the chart must not change right now. Messages come in anyway.
		Doc::News receive(bool busy);

		/// @brief Let the others know right away that something about oneself is different
		void tell() { acted(0); }
		/// @brief Something was added to the document
		void sentSomething();

		/// @brief Give the place back along with the last edits. Doesn't wait for it.
		/// @param forGood A host hands over the role right away. Otherwise it is kept for a while.
		void leave(bool forGood);

		/// @brief What came of an order of the host
		struct Outcome
		{
			enum class Kind
			{
				Host,
				Kick
			};
			Kind kind{};
			/// @brief The server did it
			bool done{};
			/// @brief The person was gone already
			bool missing{};
			/// @brief Nobody else can come back from their internet address either
			bool address{};
		};
		/// @brief Hand over the role of the host
		void makeHost(const std::string& whom);
		/// @brief Send someone away for as long as the room exists
		void kick(const std::string& whom);
		/// @brief The next answer to such an order
		std::optional<Outcome> nextOutcome();
		/// @brief Whether everything that the server had when it last sent someone away is in the chart here
		bool isCaughtUp() const { return caughtUp && heldBack.empty(); }
		/// @brief Wait for the last requests when the program is about to end
		static void finish(int milliseconds);

		State getState() const { return state; }
		Why getWhy() const { return why; }
		/// @brief The last answers failed, so edits are piling up here
		bool isOffline() const { return offline; }
		const Address& getAddress() const { return address; }
		/// @brief The name of the chart, without anything to go by when it was started here
		const std::string& getName() const { return name; }
		const std::vector<Person>& getPeople() const { return people; }
		/// @brief What the server knows one by. Nobody else learns it, so nobody can pass as the host.
		const std::string& getKey() const { return key; }
		bool isHost() const { return host; }
		/// @brief Whether the server knows hosts at all. An older one lets everybody change the song.
		bool hasHosts() const { return hosts; }
		const Visits& getVisits() const { return visits; }
		/// @brief Sends and receives songs. Its hook for files is set by the one who knows them.
		SongPost& getPost() { return post; }
		const SongPost& getPost() const { return post; }
		/// @brief Gives the file of a song, or an empty name if it isn't open here
		std::function<std::string(const std::string& song)> songFile;
		int getSlot() const { return doc ? doc->getSlot() : 0; }

		/// @brief Valid from the moment the state is `On`
		std::optional<Doc> doc;

	  private:
		struct Link;

		Session(Address address, std::unique_ptr<Transport> transport, std::string key);

		Address address;
		std::string me;
		std::string key;
		std::string name;
		bool host{};
		bool hosts{ true };
		Visits visits;
		BeforeList earlierBefore;
		std::deque<Outcome> outcomes;
		bool caughtUp{ true };
		State state{ State::Joining };
		Why why{};
		std::shared_ptr<Link> link;
		std::vector<Person> people;
		/// @brief Letters for others, which the server only passes on
		std::deque<nlohmann::json> mail;
		size_t mailSent{};
		SongPost post;
		bool offline{};

		int64_t seq{};
		std::vector<Entry> heldBack;
		bool starting{};
		bool asking{};
		bool saving{};
		bool left{};
		int fails{};
		double failedAt{ -1e12 };
		double lastAction{};
		double due{};
		double every{ 1000 };
		std::string lastHere;
		std::string sentHere;

		/// @brief The beginning of every request
		nlohmann::json request(const char* op) const;
		void acted(double soon);
		void wake(double milliseconds);
		double quick() const;
		double sendAfter() const;
		double pause() const;
		void ask(const Here& here);
		void answered(const nlohmann::json& answer);
		void failed(Why reason);
		void end(Why reason);
		void save();
		std::vector<Entry> waitingEntries() const;
	};
}
