#define CPPHTTPLIB_ZLIB_SUPPORT
#include <cpp-httplib/httplib.h>

#include "LiveSession.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <random>
#include <thread>

#ifdef _WIN32
#include <Windows.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")
#endif

namespace MikuMikuWorld::Live
{
	using json = nlohmann::json;

	namespace
	{
		/// Between two questions to the server in ms: when someone else is there and something happens (unless set
		/// otherwise), when nothing does, and when alone for a while
		constexpr double QUICK = 1000, CALM = 3000, ALONE = 6000;
		/// @brief The host publishes no limits or prices for requests, so nobody gets to ask more often than this
		constexpr double FASTEST = 200;
		constexpr double FIRST_SEND = 200;
		/// @brief After a failure it doesn't ask faster than usual for so long
		constexpr double CAREFUL = 60'000;
		/// @brief A server refuses what is too big
		constexpr size_t MAX_SEND = 1'500'000;
		constexpr size_t MAX_ENTRIES = 100;
		constexpr size_t MAX_MAIL = 8;
		/// @brief Someone who was away for so long has come anew, and didn't just lose the connection
		constexpr double NEW_VISIT = 600'000;
		constexpr size_t MAX_UNPACKED = 200'000'000;

		double now()
		{
			using namespace std::chrono;
			return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
		}

		std::string dump(const json& o) { return o.dump(-1, ' ', false, json::error_handler_t::replace); }

		std::string makeId(int length)
		{
			constexpr std::string_view letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
			std::random_device random;
			std::string id;
			for (int i = 0; i < length; ++i)
				id += letters[random() & 63];
			return id;
		}

		bool isRoom(std::string_view room)
		{
			return room.size() >= 8 && room.size() <= 64 &&
			       std::ranges::all_of(room, [](unsigned char c) { return std::isalnum(c) || c == '_' || c == '-'; });
		}

		std::string encode(const json& packed)
		{
			const std::string plain = dump(packed);
			std::string zipped;
			httplib::detail::gzip_compressor compressor;
			compressor.compress(plain.data(), plain.size(), true,
			                    [&zipped](const char* data, size_t length)
			                    {
				                    zipped.append(data, length);
				                    return true;
			                    });
			return httplib::detail::base64_encode(zipped);
		}

		json decode(const std::string& text)
		{
			std::string zipped;
			zipped.reserve(text.size() * 3 / 4);
			uint32_t bits = 0;
			int count = 0;
			for (const char c : text)
			{
				const int value = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 :
				                  c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
				if (value < 0)
					continue;
				bits = bits << 6 | value;
				count += 6;
				if (count >= 8)
				{
					count -= 8;
					zipped += static_cast<char>(bits >> count & 0xFF);
				}
			}
			std::string plain;
			httplib::detail::gzip_decompressor decompressor;
			const bool ok = decompressor.decompress(zipped.data(), zipped.size(),
			                                        [&plain](const char* data, size_t length)
			                                        {
				                                        plain.append(data, length);
				                                        return plain.size() < MAX_UNPACKED;
			                                        });
			if (!ok)
				throw std::runtime_error("Could not unpack the chart");
			return json::parse(plain);
		}

		Why reasonOf(const Transport::Reply& reply, json& answer)
		{
			// 429: asked too often for the host's taste
			if (reply.status == 0 || reply.status == 429)
				return Why::Offline;
			// Without the mark this is the host's own page, for a function that it doesn't run
			if (!reply.marked)
				return reply.status >= 500 ? Why::Offline : Why::Database;
			answer = json::parse(reply.body, nullptr, false);
			if (!answer.is_object())
				return Why::Offline;
			if (reply.status >= 200 && reply.status < 300)
				return Why::None;
			const std::string why = text(answer, "why");
			return why == "gone" ? Why::Gone : why == "full" ? Why::Full : why == "left" ? Why::Left : why == "kicked" ? Why::Kicked :
			       why == "database" ? Why::Database : reply.status >= 500 ? Why::Offline : Why::Other;
		}

		json toJson(const Entry& entry) { return { { "id", entry.id }, { "change", entry.change } }; }
		json toJson(const Here& here)
		{
			json out{ { "name", here.name }, { "tick", here.tick }, { "sel", here.selection }, { "layer", here.layer } };
			if (!here.song.empty())
				out["song"] = here.song;
			return out;
		}

		std::string shortened(const json& o, const char* key, size_t length)
		{
			// Cuts between letters, not within one
			std::string value = text(o, key);
			if (value.size() <= length)
				return value;
			while (length && (static_cast<unsigned char>(value[length]) & 0xC0) == 0x80)
				--length;
			return value.substr(0, length);
		}

		/// @brief Count of connections that still have something to do, for the end of the program
		std::mutex openMutex;
		std::condition_variable openChanged;
		std::vector<std::weak_ptr<Transport>> openTransports;
		int openCount = 0;
	}

	/// @brief A thread that sends requests and keeps the answers until they are fetched
	struct Session::Link
	{
		enum class Purpose
		{
			Start,
			Join,
			Sync,
			Save,
			Leave,
			Host,
			Kick
		};
		struct Request
		{
			Purpose purpose;
			std::function<std::string()> body;
		};
		struct Answer
		{
			Purpose purpose;
			Why why;
			json body;
		};

		std::mutex mutex;
		std::condition_variable changed;
		std::deque<Request> requests;
		std::deque<Answer> answers;
		bool closing{};
		std::shared_ptr<Transport> transport;

		static std::shared_ptr<Link> open(std::unique_ptr<Transport> transport)
		{
			auto link = std::make_shared<Link>();
			link->transport = std::move(transport);
			{
				std::scoped_lock lock{ openMutex };
				++openCount;
				openTransports.push_back(link->transport);
			}
			// It may outlive the session, because the last edits are still on their way then
			std::thread{ [link] { link->run(); } }.detach();
			return link;
		}

		void run()
		{
			for (;;)
			{
				Request request;
				{
					std::unique_lock lock{ mutex };
					changed.wait(lock, [this] { return closing || !requests.empty(); });
					if (requests.empty())
						break;
					request = std::move(requests.front());
					requests.pop_front();
				}
				Answer answer{ request.purpose, Why::Other, {} };
				try
				{
					answer.why = reasonOf(transport->post(request.body()), answer.body);
				}
				catch (const std::exception&)
				{
				}
				std::scoped_lock lock{ mutex };
				answers.push_back(std::move(answer));
			}
			std::scoped_lock lock{ openMutex };
			std::erase_if(openTransports, [this](const auto& other) { return other.expired() || other.lock() == transport; });
			--openCount;
			openChanged.notify_all();
		}

		void ask(Purpose purpose, std::function<std::string()> body)
		{
			std::scoped_lock lock{ mutex };
			requests.push_back({ purpose, std::move(body) });
			changed.notify_all();
		}
		void ask(Purpose purpose, const json& body)
		{
			ask(purpose, [body] { return dump(body); });
		}

		std::optional<Answer> next()
		{
			std::scoped_lock lock{ mutex };
			if (answers.empty())
				return std::nullopt;
			Answer answer = std::move(answers.front());
			answers.pop_front();
			return answer;
		}

		/// @brief Sends what is left and ends
		void close()
		{
			std::scoped_lock lock{ mutex };
			closing = true;
			changed.notify_all();
		}
	};

	// ---- Addresses -----------------------------------------------------------------------------------------------

	std::string Address::cleanServer(const std::string& text)
	{
		std::string out = text;
		const auto isSpace = [](unsigned char c) { return std::isspace(c) != 0; };
		out.erase(out.begin(), std::ranges::find_if_not(out, isSpace));
		while (!out.empty() && isSpace(out.back()))
			out.pop_back();
		out = out.substr(0, out.find_first_of("?#"));
		if (out.empty() || std::ranges::any_of(out, [](unsigned char c) { return c <= ' ' || c == '"' || c == '\\'; }))
			return "";
		if (out.find("://") == std::string::npos)
			out = "https://" + out;
		const size_t host = out.find("://") + 3;
		std::string scheme = out.substr(0, host);
		std::ranges::transform(scheme, scheme.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		if ((scheme != "https://" && scheme != "http://") || host >= out.size() || out[host] == '/')
			return "";
		out = scheme + out.substr(host);
		const size_t path = out.find('/', host);
		if (path == std::string::npos)
			return out + "/";
		// The last part is the name of the page
		return out.substr(0, out.rfind('/') + 1);
	}

	std::optional<Address> Address::parse(const std::string& text, const std::string& server)
	{
		const auto isSpace = [](unsigned char c) { return std::isspace(c) != 0; };
		const auto from = std::ranges::find_if_not(text, isSpace);
		const std::string link{ from, std::find_if(from, text.end(), isSpace) };
		if (isRoom(link) && !server.empty())
			return Address{ server, link };
		const size_t query = link.find('?');
		if (query == std::string::npos)
			return std::nullopt;
		for (size_t at = query; at != std::string::npos; at = link.find('&', at + 1))
		{
			if (link.compare(at + 1, 5, "live=") != 0)
				continue;
			const std::string room = link.substr(at + 6, link.find_first_of("&#", at + 6) - (at + 6));
			const std::string place = cleanServer(link.substr(0, query));
			if (isRoom(room) && !place.empty())
				return Address{ place, room };
		}
		return std::nullopt;
	}

	// ---- Visits --------------------------------------------------------------------------------------------------

	void Visits::see(const std::string& id, const std::string& me, double now)
	{
		Visit& visit = known[id];
		if (now - visit.seen > NEW_VISIT)
			visit.mes.clear();
		visit.mes.insert(me);
		visit.seen = now;
	}

	std::pair<Visits::Kind, const Before*> Visits::of(const std::string& id, const BeforeList& before) const
	{
		const auto visit = known.find(id);
		const Before* first = nullptr;
		if (visit != known.end())
			for (const auto& [me, chart] : before)
			{
				if (!visit->second.mes.contains(me))
					continue;
				if (!chart)
					return { Kind::Unknown, nullptr };
				if (!first || chart->at < first->at)
					first = &*chart;
			}
		return { first ? Kind::Known : Kind::NoEdits, first };
	}

	void Visits::early(const std::vector<Person>& people, BeforeList& before) const
	{
		for (const auto& person : people)
		{
			const auto visit = known.find(person.id);
			if ((visit == known.end() || !visit->second.mes.contains(person.me)) &&
			    std::ranges::find(before, person.me, &BeforeList::value_type::first) == before.end())
				before.push_back({ person.me, std::nullopt });
		}
	}

	// ---- Session -------------------------------------------------------------------------------------------------

	Session::Session(Address address, std::unique_ptr<Transport> transport, std::string known)
	    : address{ std::move(address) }, me{ makeId(16) }, key{ isRoom(known) ? std::move(known) : makeId(22) }, link{ Link::open(std::move(transport)) },
	      post{ { [this](const std::string& to, const json& letter)
	              {
		              mail.push_back({ { "to", to }, { "body", dump(letter) } });
		              wake(0);
	              },
	              [this](const std::string& song) { return songFile ? songFile(song) : std::string{}; } } },
	      lastAction{ now() }
	{
	}

	Session::~Session()
	{
		if (state == State::On)
			leave(false);
		link->close();
	}

	std::unique_ptr<Session> Session::start(const Address& address, std::unique_ptr<Transport> transport, Score score,
	                                        const std::optional<Song>& song, const std::string& name)
	{
		std::unique_ptr<Session> session{ new Session({ address.server, makeId(22) }, std::move(transport), "") };
		session->starting = session->host = true;
		session->name = name;
		session->doc.emplace(score, song, 0, session->me);
		session->link->ask(Link::Purpose::Start,
		                   [body = session->request("create"), name, song, score = std::move(score)]() mutable
		                   {
			                   body["name"] = name;
			                   body["doc"] = encode(pack(score, song));
			                   return dump(body);
		                   });
		return session;
	}

	std::unique_ptr<Session> Session::join(const Address& address, std::unique_ptr<Transport> transport, const std::string& key,
	                                       const Session* earlier)
	{
		std::unique_ptr<Session> session{ new Session(address, std::move(transport), key) };
		if (earlier && earlier->doc)
		{
			session->visits = earlier->visits;
			session->earlierBefore = earlier->doc->before;
		}
		session->link->ask(Link::Purpose::Join, session->request("join"));
		return session;
	}

	json Session::request(const char* op) const
	{
		return { { "op", op }, { "room", address.room }, { "me", me }, { "key", key } };
	}

	void Session::makeHost(const std::string& whom)
	{
		json body = request("host");
		body["whom"] = whom;
		link->ask(Link::Purpose::Host, body);
	}

	void Session::kick(const std::string& whom)
	{
		json body = request("kick");
		body["whom"] = whom;
		link->ask(Link::Purpose::Kick, body);
	}

	std::optional<Session::Outcome> Session::nextOutcome()
	{
		if (outcomes.empty())
			return std::nullopt;
		const Outcome outcome = outcomes.front();
		outcomes.pop_front();
		return outcome;
	}

	void Session::update(const Here& here, double wish)
	{
		every = wish;
		while (state != State::Ended)
		{
			const auto answer = link->next();
			if (!answer)
				break;
			try
			{
				switch (answer->purpose)
				{
					case Link::Purpose::Start:
						if (answer->why != Why::None)
						{
							end(answer->why);
							break;
						}
						state = State::On;
						due = now();
						break;

					case Link::Purpose::Join:
					{
						if (answer->why != Why::None)
						{
							end(answer->why);
							break;
						}
						const json packed = decode(text(answer->body, "doc"));
						name = shortened(answer->body, "name", 200);
						seq = static_cast<int64_t>(number(answer->body, "seq"));
						doc.emplace(unpack(packed), songFrom(packed), std::clamp(static_cast<int>(number(answer->body, "slot")), 0, SLOTS - 1), me);
						doc->before = std::move(earlierBefore);
						// The saved chart may be older than the last edits
						doc->replaying = true;
						due = now();
						break;
					}

					case Link::Purpose::Sync:
						asking = false;
						if (answer->why != Why::None)
							failed(answer->why);
						else
							answered(answer->body);
						break;

					case Link::Purpose::Save:
						saving = false;
						break;

					case Link::Purpose::Leave:
						break;

					case Link::Purpose::Host:
					case Link::Purpose::Kick:
					{
						const bool isKick = answer->purpose == Link::Purpose::Kick;
						Outcome outcome{ isKick ? Outcome::Kind::Kick : Outcome::Kind::Host, answer->why == Why::None };
						if (outcome.done)
						{
							outcome.missing = truth(answer->body, "missing");
							outcome.address = truth(answer->body, "address");
							// The next answer has everything from before they went
							caughtUp = caughtUp && !isKick;
						}
						outcomes.push_back(outcome);
						tell();
						break;
					}
				}
			}
			catch (const std::exception&)
			{
				if (state == State::Joining)
					end(Why::Other);
				else
					failed(Why::Other);
			}
		}
		if (state == State::Ended || !doc || (starting && state == State::Joining))
			return;
		// Someone who moves or selects something is at work
		const std::string place = dump(toJson(here));
		if (place != sentHere && !people.empty())
			wake(quick());
		if (!asking && now() >= due)
			ask(here);
	}

	void Session::ask(const Here& here)
	{
		const json place = toJson(here);
		sentHere = dump(place);
		mailSent = std::min(mail.size(), MAX_MAIL);
		json entries = json::array();
		for (const auto& entry : waitingEntries())
			entries.push_back(toJson(entry));
		asking = true;
		json body = request("sync");
		body["since"] = seq;
		body["here"] = place;
		body["entries"] = std::move(entries);
		body["mail"] = std::vector<json>(mail.begin(), mail.begin() + static_cast<std::ptrdiff_t>(mailSent));
		link->ask(Link::Purpose::Sync, body);
	}

	std::vector<Entry> Session::waitingEntries() const
	{
		// Not too much at a time
		std::vector<Entry> entries;
		size_t size = 0;
		for (const auto& entry : doc->waiting)
		{
			if (entries.size() >= MAX_ENTRIES)
				break;
			size += dump(entry.change).size() + entry.id.size();
			if (!entries.empty() && size > MAX_SEND)
				break;
			entries.push_back(entry);
		}
		return entries;
	}

	void Session::answered(const json& answer)
	{
		fails = 0;
		offline = false;
		mail.erase(mail.begin(), mail.begin() + static_cast<std::ptrdiff_t>(std::min(mailSent, mail.size())));
		mailSent = 0;

		int count = 0;
		for (const auto& e : answer.at("entries"))
		{
			const auto number = static_cast<int64_t>(Live::number(e, "seq"));
			seq = std::max(seq, number);
			heldBack.push_back({ text(e, "id"), e.at("change") });
			++count;
		}
		const json& list = answer.at("people");
		const std::string shown = dump(list) + sentHere;
		if (shown != lastHere || count)
			lastAction = now();
		lastHere = shown;

		hosts = answer.contains("host");
		host = truth(answer, "host");
		people.clear();
		for (const auto& p : list)
		{
			const json& here = p.at("here");
			Person person;
			person.me = text(p, "me");
			person.id = text(p, "id");
			person.host = truth(p, "host");
			person.slot = std::clamp(static_cast<int>(number(p, "slot")), 0, SLOTS - 1);
			if (here.is_object())
			{
				person.here.name = shortened(here, "name", 160);
				person.here.tick = static_cast<int>(std::clamp(number(here, "tick"), 0.0, 1e8));
				person.here.layer = text(here, "layer");
				person.here.song = text(here, "song");
				if (here.contains("sel") && here["sel"].is_array())
					for (const auto& id : here["sel"])
						if (id.is_number() && person.here.selection.size() < 1000)
							person.here.selection.push_back(static_cast<Id>(std::clamp(id.get<double>(), 0.0, 9e15)));
			}
			people.push_back(std::move(person));
		}
		std::vector<std::string> present;
		for (const auto& person : people)
			present.push_back(person.me);
		post.present(present);
		if (const auto letters = answer.find("mail"); letters != answer.end() && letters->is_array())
			for (const auto& letter : *letters)
				post.receive(text(letter, "from"), json::parse(text(letter, "body"), nullptr, false));

		const auto last = static_cast<int64_t>(number(answer, "last"));
		if (state == State::Joining)
		{
			receive(false);
			if (seq < last && count)
			{
				due = now();
				return;
			}
			doc->replaying = false;
			visits.early(people, doc->before);
			state = State::On;
		}
		for (const auto& person : people)
			visits.see(person.id, person.me, now());
		caughtUp = caughtUp || seq >= last;
		// One of those present saves for everyone
		if (truth(answer, "long") && seq == last && heldBack.empty() &&
		    std::ranges::all_of(people, [this](const Person& p) { return p.slot > getSlot(); }))
			save();
		due = now() + pause();
	}

	void Session::failed(Why reason)
	{
		if (state == State::Joining)
			return end(reason);
		// It was there a moment ago, so the host is most likely just being updated
		if (reason == Why::Database)
			reason = Why::Offline;
		if (reason != Why::Offline && reason != Why::Other)
			return end(reason);
		++fails;
		failedAt = now();
		offline = offline || fails > 1;
		due = now() + pause();
	}

	void Session::end(Why reason)
	{
		state = State::Ended;
		why = reason;
		people.clear();
		link->close();
	}

	void Session::save()
	{
		if (saving)
			return;
		saving = true;
		link->ask(Link::Purpose::Save,
		          [body = request("save"), seq = seq, score = doc->agreed, song = doc->agreedSong]() mutable
		          {
			          body["seq"] = seq;
			          body["doc"] = encode(pack(score, song));
			          return dump(body);
		          });
	}

	Doc::News Session::receive(bool busy)
	{
		Doc::News news;
		if (heldBack.empty() || !doc)
			return news;
		// Messages don't touch the chart, so they needn't wait for it
		if (busy)
			return doc->receive(heldBack, true);
		std::vector<Entry> ready;
		ready.swap(heldBack);
		return doc->receive(ready);
	}

	void Session::sentSomething() { acted(sendAfter()); }

	void Session::acted(double soon)
	{
		lastAction = now();
		wake(soon);
	}

	void Session::wake(double milliseconds)
	{
		// When an answer is still to come, the pause after it is right for what waits
		if (state == State::On)
			due = std::min(due, now() + milliseconds);
	}

	double Session::quick() const
	{
		const double wish = std::max(FASTEST, every);
		return now() - failedAt < CAREFUL ? std::max(QUICK, wish) : wish;
	}

	double Session::sendAfter() const { return std::min(FIRST_SEND, quick()); }

	double Session::pause() const
	{
		if (fails)
			return std::min(15'000.0, 1000 * std::pow(2, std::min(fails, 10) - 1));
		if (!mail.empty())
			return 0;
		if (!doc->waiting.empty())
			return sendAfter();
		if (post.isActive())
			return std::min(QUICK, quick());
		const double still = now() - lastAction;
		// Someone who has just gone may only be opening the page again
		if (people.empty())
			return still < 120'000 ? CALM : ALONE;
		return still < 30'000 ? quick() : std::max(CALM, quick());
	}

	void Session::leave(bool forGood)
	{
		if (left)
			return;
		left = true;
		if (state != State::Ended)
		{
			json entries = json::array();
			// What was done in the last moment still belongs to the others
			if (doc && state == State::On)
				for (const auto& entry : waitingEntries())
					entries.push_back(toJson(entry));
			json body = request("leave");
			body["entries"] = std::move(entries);
			if (forGood)
				body["bye"] = true;
			link->ask(Link::Purpose::Leave, body);
		}
		end(Why::None);
	}

	void Session::finish(int milliseconds)
	{
		SongPost::finish();
		std::unique_lock lock{ openMutex };
		const auto isDone = [] { return openCount == 0; };
		if (openChanged.wait_for(lock, std::chrono::milliseconds(milliseconds), isDone))
			return;
		const auto transports = openTransports;
		lock.unlock();
		for (const auto& transport : transports)
			if (const auto open = transport.lock())
				open->cancel();
		lock.lock();
		openChanged.wait_for(lock, std::chrono::milliseconds(500), isDone);
	}

	// ---- HTTP ----------------------------------------------------------------------------------------------------

#ifdef _WIN32
	namespace
	{
		std::wstring widen(const std::string& text)
		{
			const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
			std::wstring out(size, L'\0');
			MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
			return out;
		}

		/// @brief Keeps the connection open, as a new one for each question would take several times as long
		class WinHttpTransport : public Transport
		{
			HINTERNET session{}, connection{}, request{};
			std::wstring path;
			bool secure{ true };
			bool cancelled{};
			std::mutex mutex;

			void closeRequest()
			{
				std::scoped_lock lock{ mutex };
				if (request)
					WinHttpCloseHandle(request);
				request = nullptr;
			}

		  public:
			explicit WinHttpTransport(const std::string& server)
			{
				const std::wstring url = widen(server + "api/live");
				URL_COMPONENTS parts{};
				parts.dwStructSize = sizeof(parts);
				parts.dwSchemeLength = parts.dwHostNameLength = parts.dwUrlPathLength = static_cast<DWORD>(-1);
				if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts))
					return;
				secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
				path.assign(parts.lpszUrlPath, parts.dwUrlPathLength);
				for (const DWORD access : { WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY })
					if (!session)
						session = WinHttpOpen(L"MikuMikuWorld-for-Aurora/5.2", access, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
				if (!session)
					return;
				WinHttpSetTimeouts(session, 10'000, 10'000, 20'000, 20'000);
				const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
				connection = WinHttpConnect(session, host.c_str(), parts.nPort, 0);
			}

			~WinHttpTransport() override
			{
				closeRequest();
				if (connection)
					WinHttpCloseHandle(connection);
				if (session)
					WinHttpCloseHandle(session);
			}

			Reply post(const std::string& body) override
			{
				Reply reply;
				if (!connection)
					return reply;
				{
					std::scoped_lock lock{ mutex };
					if (cancelled)
						return reply;
					request = WinHttpOpenRequest(connection, L"POST", path.c_str(), nullptr, WINHTTP_NO_REFERER,
					                             WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0);
				}
				if (!request)
					return reply;
				const bool done = receive(body, reply);
				closeRequest();
				if (!done)
					reply.status = 0;
				return reply;
			}

			void cancel() override
			{
				{
					std::scoped_lock lock{ mutex };
					cancelled = true;
				}
				closeRequest();
			}

		  private:
			bool receive(const std::string& body, Reply& reply)
			{
				const auto size = static_cast<DWORD>(body.size());
				if (!WinHttpSendRequest(request, L"Content-Type: application/json\r\n", static_cast<DWORD>(-1),
				                        const_cast<char*>(body.data()), size, size, 0) ||
				    !WinHttpReceiveResponse(request, nullptr))
					return false;
				DWORD status{}, length = sizeof(status);
				if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
				                         &status, &length, WINHTTP_NO_HEADER_INDEX))
					return false;
				reply.status = static_cast<int>(status);
				wchar_t mark[16]{};
				length = sizeof(mark);
				reply.marked = WinHttpQueryHeaders(request, WINHTTP_QUERY_CUSTOM, L"x-aurora-live", mark, &length, WINHTTP_NO_HEADER_INDEX) ||
				               GetLastError() == ERROR_INSUFFICIENT_BUFFER;
				for (;;)
				{
					DWORD available{};
					if (!WinHttpQueryDataAvailable(request, &available))
						return false;
					if (!available)
						return true;
					if (reply.body.size() + available > MAX_UNPACKED)
						return false;
					const size_t at = reply.body.size();
					reply.body.resize(at + available);
					DWORD read{};
					if (!WinHttpReadData(request, reply.body.data() + at, available, &read))
						return false;
					reply.body.resize(at + read);
				}
			}
		};
	}

	std::unique_ptr<Transport> makeTransport(const std::string& server) { return std::make_unique<WinHttpTransport>(server); }
#else
	namespace
	{
		/// @brief Without OpenSSL this only reaches servers without encryption, such as one for tests
		class HttplibTransport : public Transport
		{
			httplib::Client client;
			std::string path;

		  public:
			explicit HttplibTransport(const std::string& server)
			    : client{ server.substr(0, server.find('/', server.find("://") + 3)) },
			      path{ server.substr(server.find('/', server.find("://") + 3)) + "api/live" }
			{
				client.set_keep_alive(true);
				client.set_connection_timeout(10);
				client.set_read_timeout(20);
			}

			Reply post(const std::string& body) override
			{
				const auto result = client.Post(path, body, "application/json");
				return result ? Reply{ result->status, result->has_header("x-aurora-live"), result->body } : Reply{};
			}

			void cancel() override { client.stop(); }
		};
	}

	std::unique_ptr<Transport> makeTransport(const std::string& server) { return std::make_unique<HttplibTransport>(server); }
#endif
}
