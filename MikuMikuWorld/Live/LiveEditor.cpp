#include "LiveEditor.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>

#include "../ApplicationConfiguration.h"
#include "../Audio/Sound.h"
#include "../File.h"
#include "../IO.h"
#include "../Localization.h"

namespace MikuMikuWorld::Live
{
	namespace
	{
		/// @brief As many selected objects are shown to the others
		constexpr size_t MAX_SELECTION = 300;
		constexpr size_t MAX_NAME = 40;

		std::string trimmed(const std::string& text)
		{
			const auto isSpace = [](unsigned char c) { return std::isspace(c) != 0; };
			const auto from = std::ranges::find_if_not(text, isSpace);
			auto to = text.end();
			while (to != from && isSpace(*(to - 1)))
				--to;
			return { from, to };
		}
	}

	uint32_t colorOf(int slot)
	{
		// ABGR, the same colors as in Aurora Eclipse Editor
		static constexpr uint32_t COLORS[SLOTS]{ 0xff5c8aff, 0xffc6e15c, 0xffff9bc7, 0xff5ae08c,
			                                     0xffc07aff, 0xffffc16b, 0xff2eb5ff, 0xffe6d8d8 };
		return COLORS[slot >= 0 && slot < SLOTS ? slot : 0];
	}

	std::string nameOf(int slot, const std::string& name)
	{
		return name.empty() ? getString("live_person") + (" " + std::to_string(slot + 1)) : name;
	}

	std::optional<Song> identifySong(const std::string& filename)
	{
		if (filename.empty())
			return std::nullopt;
		try
		{
			const std::filesystem::path path{ IO::mbToWideStr(filename) };
			std::ifstream file(path, std::ios::binary);
			std::string start(65536, '\0');
			if (!file)
				return std::nullopt;
			file.read(start.data(), static_cast<std::streamsize>(start.size()));
			start.resize(static_cast<size_t>(file.gcount()));
			uint32_t hash = 2166136261u;
			for (const unsigned char byte : start)
				hash = (hash ^ byte) * 16777619u;
			std::string digest;
			do
				digest.insert(digest.begin(), "0123456789abcdefghijklmnopqrstuvwxyz"[hash % 36]);
			while (hash /= 36);
			const std::string name = IO::File::getFilename(filename);
			return Song{ name + "/" + std::to_string(std::filesystem::file_size(path)) + "/" + digest, name };
		}
		catch (const std::exception&)
		{
			return std::nullopt;
		}
	}

	Editor::~Editor() { stop(); }

	Editor::Status Editor::getStatus() const
	{
		if (!converter || !context.takeStep)
			return session || next ? Status::Connecting : Status::Off;
		return !isActive() || session->isOffline() ? Status::Interrupted : Status::On;
	}

	const std::vector<Person>& Editor::getPeople() const
	{
		static const std::vector<Person> nobody;
		return session ? session->getPeople() : nobody;
	}

	Here Editor::here() const
	{
		Here out;
		out.name = shorten(trimmed(config.liveName), MAX_NAME);
		out.tick = context.cursorTick;
		if (converter)
			out.selection = converter->selection(context.selectedNotes, context.selectedSpeedChanges,
			                                     context.selectedTimeSkips, context.selectedHiders, MAX_SELECTION);
		if (context.selectedLayer >= 0 && context.selectedLayer < static_cast<int>(context.score.layers.size()))
			out.layer = context.score.layers[context.selectedLayer].key;
		if (openSong)
			out.song = openSong->id;
		return out;
	}

	void Editor::share(const std::string& server)
	{
		if (session || next)
			return;
		const std::string place = Address::cleanServer(server);
		if (place.empty())
		{
			why = Why::Offline;
			return;
		}
		why = Why::None;
		notice.clear();
		Converter::mendLayerKeys(context.score);
		converter.emplace([note = Id{ 1 }, other = OTHER_ID_BASE](bool isNote) mutable { return isNote ? note++ : other++; });
		baseline = {};
		seenRevision = context.history.revision;
		baseline = converter->toLive(context.score, Converter::toLife(context.workingData.life),
		                             exact(context.workingData.musicOffset), {});
		songFile = context.workingData.musicFilename;
		openSong = identifySong(songFile);
		wantedSong = openSong;
		missingSong.reset();
		ownSong = false;
		suggestedName = IO::File::getFilenameWithoutExtension(context.workingData.filename);
		session = Session::start({ place, "" }, makeTransport(place), baseline, openSong, shorten(suggestedName, 200));
	}

	void Editor::join(const Address& address)
	{
		if (session || next || !hooks.mayReplace())
			return;
		why = Why::None;
		notice.clear();
		joinRevision = context.history.revision;
		next = Session::join(address, makeTransport(address.server));
	}

	void Editor::begin()
	{
		converter->setNewId([this](bool isNote) { return session->doc->newId(isNote); });
		MikuMikuWorld::Score::sublayerShare = session->getSlot();
		context.takeStep = [this](const MikuMikuWorld::Score& from, const MikuMikuWorld::Score& to) { takeStep(from, to); };
		session->songFile = [this](const std::string& song) { return openSong && openSong->id == song ? songFile : std::string{}; };
		config.liveLastLink = getLink();
		++chatRevision;
	}

	void Editor::enter(std::unique_ptr<Session> joined)
	{
		if (context.takeStep)
		{
			// Back in the chart that was already open
			joined->doc->takeOver(*session->doc);
			session = std::move(joined);
			begin();
			show(session->doc->view());
			return;
		}
		if (context.history.revision != joinRevision && !hooks.mayReplace())
		{
			joined->leave();
			return;
		}
		const std::string lastSong = context.workingData.musicFilename;
		hooks.reset();
		suggestedName = joined->getName();
		session = std::move(joined);
		converter.emplace(nullptr);
		songFile.clear();
		openSong.reset();
		wantedSong.reset();
		missingSong.reset();
		ownSong = false;
		earlierSong = lastSong;
		begin();
		show(session->doc->view());
	}

	void Editor::stop()
	{
		if (session)
			session->leave();
		if (next)
			next->leave();
		session.reset();
		next.reset();
		converter.reset();
		context.takeStep = nullptr;
		MikuMikuWorld::Score::sublayerShare = -1;
		missingSong.reset();
		songTarget.clear();
		retrySong();
		baseline = {};
		selections.clear();
		++chatRevision;
	}

	void Editor::leave()
	{
		sendEdits(false);
		stop();
		why = Why::None;
		notice.clear();
	}

	void Editor::leaveForAnotherChart()
	{
		suggestedName.clear();
		if (!session && !next)
			return;
		const bool wasIn = context.takeStep != nullptr;
		leave();
		if (wasIn)
			notice = "live_left";
	}

	void Editor::shutDown()
	{
		if (session || next)
			leave();
		Session::finish(2500);
	}

	void Editor::update(bool busy)
	{
		if (!session && !next)
			return;
		const Here place = here();
		const double every = std::clamp(config.livePolling, 0.2f, 2.0f) * 1000.0;

		if (session)
		{
			session->update(place, every);
			if (!context.takeStep)
			{
				if (session->getState() == Session::State::Ended)
				{
					const Why reason = session->getWhy();
					stop();
					why = reason;
					return;
				}
				if (session->getState() == Session::State::On)
					begin();
			}
			else if (session->getState() == Session::State::Ended && !next)
			{
				const Why reason = session->getWhy();
				const auto time = std::chrono::steady_clock::now();
				if (reason != Why::Left)
				{
					// What was done in the meantime stays in the chart here
					stop();
					why = reason;
					return;
				}
				// The server let go of the place in the meantime. The chart is still there, and so are one's edits.
				if (time >= rejoinAt)
				{
					rejoinAt = time + std::chrono::seconds(5);
					next = Session::join(session->getAddress(), makeTransport(session->getAddress().server));
				}
			}
		}

		if (next)
		{
			next->update(place, every);
			if (next->getState() == Session::State::Ended)
			{
				const Why reason = next->getWhy();
				next.reset();
				if (!context.takeStep || (reason != Why::Offline && reason != Why::Other))
				{
					stop();
					why = reason;
					return;
				}
			}
			else if (next->getState() == Session::State::On && !busy)
			{
				if (context.takeStep)
					sendEdits(busy);
				enter(std::move(next));
				next.reset();
			}
		}

		if (!session || !context.takeStep)
			return;
		converter->raiseCounters();
		sendEdits(busy);
		const Doc::News news = session->receive(busy);
		if (news.chart)
			show(session->doc->view());
		if (news.chat)
			++chatRevision;
		updateSong(busy);
	}

	void Editor::sendEdits(bool busy)
	{
		if (!session || !context.takeStep)
			return;
		const double life = busy ? baseline.life : Converter::toLife(context.workingData.life);
		const double offset = busy ? baseline.musicOffset : exact(context.workingData.musicOffset);
		if (context.history.revision == seenRevision && life == baseline.life && offset == baseline.musicOffset)
			return;
		seenRevision = context.history.revision;
		Converter::mendLayerKeys(context.score);
		Score now = converter->toLive(context.score, life, offset, { &baseline });
		const Change change = diff(baseline, now);
		if (change.is_null())
			return;
		const Score mended = attemptChange(baseline, change);
		session->doc->send(change);
		session->sentSomething();
		// Two edits may not fit together, or the rules for everybody are a bit stricter than those of this editor
		if (!diff(now, mended).is_null())
			show(session->doc->view());
		else
			baseline = std::move(now);
	}

	void Editor::show(const Score& view, const MikuMikuWorld::Score* hiddenAs)
	{
		session->doc->raiseIds(view);
		auto shown = converter->toEditor(view, context.score);
		if (hiddenAs)
		{
			for (auto& layer : shown.layers)
			{
				const auto same = std::ranges::find(hiddenAs->layers, layer.key, &MikuMikuWorld::Layer::key);
				if (same != hiddenAs->layers.end())
					layer.hidden = same->hidden;
			}
		}
		// Only what really is another value gets set, so that rounding never looks like an edit
		const int life = shown.metadata.life;
		const float offset = shown.metadata.musicOffset;
		context.replaceScore(std::move(shown), life, offset);
		baseline = converter->toLive(context.score, life, exact(offset), { &view });
		seenRevision = context.history.revision;
		selections.clear();
		if (hooks.changed)
			hooks.changed();
	}

	void Editor::takeStep(const MikuMikuWorld::Score& from, const MikuMikuWorld::Score& to)
	{
		sendEdits(false);
		const Score before = converter->toLive(from, baseline.life, baseline.musicOffset, { &baseline });
		const Score after = converter->toLive(to, baseline.life, baseline.musicOffset, { &before, &baseline });
		// Whatever others touched since then stays as it is
		const Change change = diff(before, after, baseline);
		if (!change.is_null())
		{
			session->doc->send(change);
			session->sentSomething();
		}
		show(session->doc->view(), &to);
	}

	bool Editor::canAskForSong() const
	{
		return missingSong && SongPost::isAvailable() &&
		       std::ranges::any_of(getPeople(), [this](const Person& p) { return p.here.song == missingSong->id; });
	}

	void Editor::askForSong()
	{
		constexpr int TRIES = 3;
		if (!canAskForSong() || needsSongFile() || songUnsaved || session->getPost().getProgress())
			return;
		const Person* from = nullptr;
		for (const auto& person : getPeople())
			if (person.here.song == missingSong->id && songAsked[person.me] < TRIES && (!from || songAsked[person.me] < songAsked[from->me]))
				from = &person;
		if (!from)
			return;
		++songAsked[from->me];
		session->getPost().ask(from->me, missingSong->id);
	}

	void Editor::retrySong()
	{
		songAsked.clear();
		songUnsaved = false;
	}

	bool Editor::needsSongFile() const
	{
		return config.songAskWhere && songTarget.empty() && canAskForSong() && !getSongProgress();
	}

	void Editor::setSongFile(const std::string& filename)
	{
		songTarget = filename;
		retrySong();
	}

	std::string Editor::getSongFilename() const
	{
		// The name comes from somebody else, so it mustn't lead anywhere
		std::string name = missingSong ? missingSong->name : "";
		for (char& c : name)
			if (static_cast<unsigned char>(c) < ' ' || std::string_view{ "/\\:*?\"<>|" }.find(c) != std::string_view::npos)
				c = '_';
		std::string extension = IO::File::getFileExtension(name);
		std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		if (!Audio::isSupportedFileFormat(extension))
			extension = ".mp3";
		else
			name.resize(name.size() - extension.size());
		name = trimmed(shorten(name, 120));
		return (name.empty() ? "song" : name) + extension;
	}

	std::string Editor::findSong(const Song& song) const
	{
		// The id ends with the size and the beginning of the file. The name may be another one here.
		const auto contents = [](const std::string& id)
		{
			const size_t digest = id.rfind('/');
			const size_t size = digest == std::string::npos || digest == 0 ? std::string::npos : id.rfind('/', digest - 1);
			return size == std::string::npos ? id : id.substr(size);
		};
		std::vector<std::string> files = hooks.knownMusic ? hooks.knownMusic() : std::vector<std::string>{};
		files.push_back(earlierSong);
		files.insert(files.end(), config.receivedSongs.begin(), config.receivedSongs.end());
		for (const auto& file : files)
			if (const auto found = identifySong(file); found && contents(found->id) == contents(song.id))
				return file;
		return {};
	}

	void Editor::keepSong(const SongPost::Arrival& arrival)
	{
		if (arrival.bytes.empty() || !missingSong || missingSong->id != arrival.song)
			return;
		try
		{
			std::filesystem::path path{ IO::mbToWideStr(songTarget) };
			if (songTarget.empty())
			{
				const std::filesystem::path folder{ IO::mbToWideStr(config.songFolder.empty() ? hooks.songFolder : config.songFolder) };
				const std::filesystem::path name{ IO::mbToWideStr(getSongFilename()) };
				std::filesystem::create_directories(folder);
				path = folder / name;
				// Another song may have the same name
				for (int i = 2; std::filesystem::exists(path); ++i)
				{
					path = folder / name.stem();
					path += " (" + std::to_string(i) + ")";
					path += name.extension();
				}
			}
			// First under another name, so that there is never half a song
			std::filesystem::path part = path;
			part += ".part";
			std::ofstream file(part, std::ios::binary | std::ios::trunc);
			file.write(arrival.bytes.data(), static_cast<std::streamsize>(arrival.bytes.size()));
			file.close();
			if (!file)
			{
				std::error_code ignored;
				std::filesystem::remove(part, ignored);
				throw std::runtime_error("Not saved");
			}
			std::filesystem::rename(part, path);
			songFile = IO::wideStringToMb(path.wstring());
		}
		catch (const std::exception&)
		{
			songUnsaved = true;
			songTarget.clear();
			return;
		}
		auto& received = config.receivedSongs;
		std::erase(received, songFile);
		received.insert(received.begin(), songFile);
		if (received.size() > config.MAX_RECEIVED_SONGS)
			received.resize(config.MAX_RECEIVED_SONGS);
		openSong = missingSong;
		missingSong.reset();
		songAsked.clear();
		songTarget.clear();
		hooks.openMusic(songFile);
	}

	void Editor::updateSong(bool busy)
	{
		if (const auto arrival = session->getPost().update())
			keepSong(*arrival);
		const auto song = session->doc->song();
		if (context.workingData.musicFilename != songFile)
		{
			songFile = context.workingData.musicFilename;
			openSong = identifySong(songFile);
			if (openSong && (!song || song->id != openSong->id))
			{
				if (missingSong)
				{
					// With the shared song missing here, this is only one's own copy of it
					ownSong = true;
				}
				else
				{
					ownSong = false;
					wantedSong = openSong;
					session->doc->setSong(*openSong);
					session->sentSomething();
				}
			}
		}
		const auto wanted = session->doc->song();
		if (wanted && (!wantedSong || wantedSong->id != wanted->id))
		{
			wantedSong = wanted;
			ownSong = false;
			songTarget.clear();
			retrySong();
			if (!openSong || openSong->id != wanted->id)
			{
				if (const std::string file = findSong(*wanted); !file.empty())
				{
					songFile = file;
					openSong = wanted;
					hooks.openMusic(file);
				}
			}
		}
		const bool isMissing = wanted && !ownSong && (!openSong || openSong->id != wanted->id);
		missingSong = isMissing ? wanted : std::nullopt;
		if (!busy)
			askForSong();
	}

	const std::vector<std::pair<Converter::Kind, int>>& Editor::getSelection(const Person& person) const
	{
		auto& [ids, found] = selections[person.me];
		if (ids != person.here.selection)
		{
			ids = person.here.selection;
			found.clear();
			for (const Id id : ids)
				if (const auto element = converter->find(id); element.first != Converter::Kind::None)
					found.push_back(element);
		}
		return found;
	}

	std::vector<ChatLine> Editor::getLines() const
	{
		return session && session->doc && context.takeStep ? session->doc->lines() : std::vector<ChatLine>{};
	}

	void Editor::say(const std::string& text)
	{
		const std::string said = trimmed(text);
		if (said.empty() || !session || !session->doc || !context.takeStep)
			return;
		using namespace std::chrono;
		const auto at = duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
		session->doc->say(shorten(trimmed(config.liveName), MAX_NAME), said, static_cast<double>(at));
		session->sentSomething();
		++chatRevision;
	}

	void Editor::tell()
	{
		if (session)
			session->tell();
	}
}
