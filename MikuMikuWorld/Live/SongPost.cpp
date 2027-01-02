#include "SongPost.h"

#ifdef MMW_SONG_TRANSFER

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <random>
#include <thread>

#include <rtc/rtc.hpp>

#include "../IO.h"

namespace MikuMikuWorld::Live
{
	using json = nlohmann::json;
	using Clock = std::chrono::steady_clock;

	namespace
	{
		constexpr size_t PIECE = 16'000;
		/// @brief Nobody has a song that big, and nobody should be able to fill up the memory
		constexpr double MAX_SIZE = 1'000'000'000;
		/// @brief Without any progress for so long, it isn't going to work
		constexpr auto PATIENCE = std::chrono::seconds(25);
		/// @brief One letter each way has to be enough, so it waits until the library knows its own addresses, but not forever
		constexpr auto GATHERING = std::chrono::milliseconds(2500);

		bool wasUsed = false;

		std::string makeKey()
		{
			static std::mt19937_64 random{ std::random_device{}() };
			std::string key;
			for (int i = 0; i < 11; ++i)
				key += "0123456789abcdefghijklmnopqrstuvwxyz"[random() % 36];
			return key;
		}

		std::string field(const json& o, const char* key)
		{
			const auto it = o.find(key);
			return it != o.end() && it->is_string() ? it->get<std::string>() : std::string{};
		}

		std::string readFile(const std::string& filename)
		{
			std::ifstream file(std::filesystem::path{ IO::mbToWideStr(filename) }, std::ios::binary);
			return { std::istreambuf_iterator<char>(file), {} };
		}

		const char* typeOf(const std::string& bytes)
		{
			const auto starts = [&](const char* mark) { return bytes.compare(0, 4, mark) == 0; };
			return starts("OggS") ? "audio/ogg" : starts("RIFF") ? "audio/wav" : starts("fLaC") ? "audio/flac" : "audio/mpeg";
		}
	}

	struct SongPost::Wire
	{
		std::mutex mutex;
		std::condition_variable changed;
		std::shared_ptr<rtc::PeerConnection> connection;
		std::shared_ptr<rtc::DataChannel> line;
		Clock::time_point start{ Clock::now() };
		Clock::time_point progressAt{ start };
		bool gathered{};
		/// @brief The connection is of no use any more
		bool ended{};
		bool complete{};
		double size{};
		std::string bytes;

		static std::shared_ptr<Wire> open()
		{
			wasUsed = true;
			rtc::Configuration settings;
			settings.iceServers = { { "stun:stun.l.google.com:19302" }, { "stun:stun.cloudflare.com:3478" } };
			settings.disableAutoNegotiation = true;
			auto wire = std::make_shared<Wire>();
			wire->connection = std::make_shared<rtc::PeerConnection>(settings);
			// Only weak pointers, as the connection belongs to the wire and would keep it forever
			wire->connection->onGatheringStateChange(
			    [weak = std::weak_ptr{ wire }](rtc::PeerConnection::GatheringState state)
			    {
				    if (const auto wire = weak.lock(); wire && state == rtc::PeerConnection::GatheringState::Complete)
				    {
					    std::scoped_lock lock{ wire->mutex };
					    wire->gathered = true;
				    }
			    });
			wire->connection->onStateChange(
			    [weak = std::weak_ptr{ wire }](rtc::PeerConnection::State state)
			    {
				    if (state != rtc::PeerConnection::State::Failed && state != rtc::PeerConnection::State::Closed)
					    return;
				    if (const auto wire = weak.lock())
					    wire->end();
			    });
			return wire;
		}

		~Wire() { close(); }

		void end()
		{
			std::scoped_lock lock{ mutex };
			ended = true;
			changed.notify_all();
		}

		void close()
		{
			end();
			std::shared_ptr<rtc::DataChannel> oldLine;
			{
				std::scoped_lock lock{ mutex };
				oldLine.swap(line);
			}
			// Without the lock, because this waits for callbacks that are running
			if (oldLine)
				oldLine->resetCallbacks();
			connection->resetCallbacks();
			connection->close();
		}

		bool isOver()
		{
			std::scoped_lock lock{ mutex };
			return ended || Clock::now() - progressAt > PATIENCE;
		}

		/// @brief What the other side needs to know, or nothing as long as it isn't complete
		std::string letter()
		{
			{
				std::scoped_lock lock{ mutex };
				if (!gathered && Clock::now() - start < GATHERING)
					return {};
			}
			const auto description = connection->localDescription();
			return description ? std::string(*description) : std::string{};
		}

		void take(const std::string& words)
		{
			const json head = json::parse(words, nullptr, false);
			std::scoped_lock lock{ mutex };
			const auto it = head.is_object() ? head.find("size") : head.end();
			if (!head.is_object() || it == head.end() || !it->is_number() || it->get<double>() < 1 || it->get<double>() > MAX_SIZE)
			{
				ended = true;
				return;
			}
			size = it->get<double>();
			progressAt = Clock::now();
		}

		void take(const rtc::binary& piece)
		{
			std::scoped_lock lock{ mutex };
			if (!size || complete)
				return;
			bytes.append(reinterpret_cast<const char*>(piece.data()), piece.size());
			progressAt = Clock::now();
			complete = static_cast<double>(bytes.size()) >= size;
		}

		/// @brief Sends the whole file. Runs in a thread of its own.
		void give(const std::string& filename)
		{
			std::shared_ptr<rtc::DataChannel> to;
			{
				std::scoped_lock lock{ mutex };
				to = line;
			}
			if (!to)
				return;
			try
			{
				const std::string file = readFile(filename);
				to->send(json{ { "size", file.size() }, { "type", typeOf(file) } }.dump());
				for (size_t at = 0; at < file.size(); at += PIECE)
				{
					std::unique_lock lock{ mutex };
					while (!ended && to->bufferedAmount() > PIECE * 32)
						changed.wait_for(lock, std::chrono::milliseconds(50));
					if (ended)
						return;
					progressAt = Clock::now();
					lock.unlock();
					to->send(reinterpret_cast<const std::byte*>(file.data()) + at, std::min(PIECE, file.size() - at));
				}
			}
			catch (const std::exception&)
			{
				end();
			}
		}
	};

	SongPost::SongPost(Hooks hooks) : hooks{ std::move(hooks) } {}

	SongPost::~SongPost()
	{
		if (asking)
			asking->wire->close();
		for (const auto& g : giving)
			g.wire->close();
	}

	bool SongPost::isAvailable() { return true; }

	void SongPost::finish()
	{
		if (wasUsed)
			rtc::Cleanup().wait_for(std::chrono::seconds(1));
	}

	void SongPost::ask(const std::string& from, const std::string& song)
	{
		if (asking)
			return;
		Asking next{ makeKey(), from, song, nullptr };
		try
		{
			next.wire = Wire::open();
			const std::weak_ptr weak{ next.wire };
			next.wire->line = next.wire->connection->createDataChannel("song");
			next.wire->line->onMessage(
			    [weak](rtc::binary piece)
			    {
				    if (const auto wire = weak.lock())
					    wire->take(piece);
			    },
			    [weak](std::string words)
			    {
				    if (const auto wire = weak.lock())
					    wire->take(words);
			    });
			next.wire->line->onClosed(
			    [weak]
			    {
				    if (const auto wire = weak.lock())
					    wire->end();
			    });
			next.wire->connection->setLocalDescription(rtc::Description::Type::Offer);
		}
		catch (const std::exception&)
		{
			if (!next.wire)
				return;
			next.wire->end();
		}
		asking = std::move(next);
	}

	void SongPost::receive(const std::string& from, const json& mail)
	{
		if (!mail.is_object())
			return;
		const std::string type = field(mail, "type"), key = field(mail, "key");
		if (type != "ask")
		{
			if (!asking || asking->key != key || asking->from != from)
				return;
			try
			{
				if (type != "answer")
					asking->wire->end();
				else
					asking->wire->connection->setRemoteDescription({ field(mail, "sdp"), rtc::Description::Type::Answer });
			}
			catch (const std::exception&)
			{
				asking->wire->end();
			}
			return;
		}

		const std::string file = hooks.file(field(mail, "song"));
		if (file.empty())
			return hooks.send(from, { { "type", "no" }, { "key", key } });
		try
		{
			const auto wire = Wire::open();
			wire->connection->onDataChannel(
			    [weak = std::weak_ptr{ wire }, file](std::shared_ptr<rtc::DataChannel> line)
			    {
				    const auto wire = weak.lock();
				    if (!wire)
					    return;
				    {
					    std::scoped_lock lock{ wire->mutex };
					    if (wire->ended || wire->line)
						    return;
					    wire->line = line;
				    }
				    line->setBufferedAmountLowThreshold(PIECE * 8);
				    line->onBufferedAmountLow(
				        [weak]
				        {
					        if (const auto wire = weak.lock())
						        wire->changed.notify_all();
				        });
				    // The other side hangs up once it has everything
				    line->onClosed(
				        [weak]
				        {
					        if (const auto wire = weak.lock())
						        wire->end();
				        });
				    line->onOpen([weak, file]
				                 {
					                 if (const auto wire = weak.lock())
						                 std::thread{ [wire, file] { wire->give(file); } }.detach();
				                 });
			    });
			wire->connection->setRemoteDescription({ field(mail, "sdp"), rtc::Description::Type::Offer });
			wire->connection->setLocalDescription(rtc::Description::Type::Answer);
			giving.push_back({ key, from, wire });
		}
		catch (const std::exception&)
		{
			hooks.send(from, { { "type", "no" }, { "key", key } });
		}
	}

	void SongPost::present(const std::vector<std::string>& people)
	{
		if (asking && std::ranges::find(people, asking->from) == people.end())
			asking->wire->end();
	}

	std::optional<SongPost::Arrival> SongPost::update()
	{
		for (auto& g : giving)
		{
			if (g.isSent)
				continue;
			if (const std::string sdp = g.wire->letter(); !sdp.empty())
			{
				hooks.send(g.to, { { "type", "answer" }, { "key", g.key }, { "sdp", sdp } });
				g.isSent = true;
			}
		}
		std::erase_if(giving,
		              [](const Giving& g)
		              {
			              if (!g.wire->isOver())
				              return false;
			              g.wire->close();
			              return true;
		              });

		if (!asking)
			return std::nullopt;
		Wire& wire = *asking->wire;
		bool isComplete;
		{
			std::scoped_lock lock{ wire.mutex };
			isComplete = wire.complete;
		}
		if (!isComplete && !wire.isOver())
		{
			if (asking->isSent)
				return std::nullopt;
			if (const std::string sdp = wire.letter(); !sdp.empty())
			{
				hooks.send(asking->from, { { "type", "ask" }, { "key", asking->key }, { "song", asking->song }, { "sdp", sdp } });
				asking->isSent = true;
			}
			return std::nullopt;
		}
		wire.close();
		Arrival arrival{ asking->song, isComplete ? std::move(wire.bytes) : std::string{} };
		asking.reset();
		return arrival;
	}

	bool SongPost::isActive() const { return asking || !giving.empty(); }

	std::optional<float> SongPost::getProgress() const
	{
		if (!asking)
			return std::nullopt;
		std::scoped_lock lock{ asking->wire->mutex };
		return asking->wire->size ? static_cast<float>(std::min(1.0, asking->wire->bytes.size() / asking->wire->size)) : 0.0f;
	}
}

#else

// The build without CMake doesn't have the library for it. Songs have to be opened by hand there, and others are told so.
namespace MikuMikuWorld::Live
{
	struct SongPost::Wire
	{
	};

	SongPost::SongPost(Hooks hooks) : hooks{ std::move(hooks) } {}
	SongPost::~SongPost() = default;
	bool SongPost::isAvailable() { return false; }
	void SongPost::finish() {}
	void SongPost::ask(const std::string&, const std::string&) {}
	void SongPost::receive(const std::string& from, const nlohmann::json& mail)
	{
		if (mail.is_object() && mail.value("type", nlohmann::json{}) == "ask")
			hooks.send(from, { { "type", "no" }, { "key", mail.value("key", nlohmann::json{}) } });
	}
	void SongPost::present(const std::vector<std::string>&) {}
	std::optional<SongPost::Arrival> SongPost::update() { return std::nullopt; }
	bool SongPost::isActive() const { return false; }
	std::optional<float> SongPost::getProgress() const { return std::nullopt; }
}

#endif
