#include "LiveWindow.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>

#include "ImGui/imgui.h"
#include "ImGui/imgui_internal.h"
#include "ImGui/imgui_stdlib.h"

#include "../Application.h"
#include "../ApplicationConfiguration.h"
#include "../File.h"
#include "../IconsFontAwesome5.h"
#include "../IO.h"
#include "../Localization.h"
#include "../ScoreEditorTimeline.h"
#include "../UI.h"

namespace MikuMikuWorld::Live
{
	namespace
	{
		constexpr const char* WINDOW_ID = "###live";
		constexpr const char* CHAT_ID = "##live_chat";
		/// @brief How long a new message stays over the timeline while the chat is closed, and how many do at a time
		constexpr double STAY = 8;
		constexpr size_t AT_ONCE = 3;

		const char* describe(Why why)
		{
			switch (why)
			{
				case Why::None: return "";
				case Why::Gone: return getString("live_gone");
				case Why::Full: return getString("live_full");
				case Why::Kicked: return getString("live_kicked");
				case Why::Database: return getString("live_database");
				default: return getString("live_failed");
			}
		}

		void hint(const char* text, bool isWarning = false)
		{
			ImGui::PushStyleColor(ImGuiCol_Text, isWarning ? ImVec4(1.0f, 0.72f, 0.35f, 1.0f) : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
			ImGui::PushTextWrapPos(0.0f);
			ImGui::TextUnformatted(text);
			ImGui::PopTextWrapPos();
			ImGui::PopStyleColor();
		}

		void drawDot(ImU32 color)
		{
			const float size = ImGui::GetFontSize(), height = ImGui::GetFrameHeight();
			const ImVec2 at = ImGui::GetCursorScreenPos();
			ImGui::GetWindowDrawList()->AddCircleFilled({ at.x + size * 0.5f, at.y + height * 0.5f }, size * 0.3f, color);
			ImGui::Dummy({ size, height });
			ImGui::SameLine();
			ImGui::AlignTextToFramePadding();
		}

		/// @brief A text with somebody's name in it
		std::string named(const char* key, const std::string& name, const char* mark = "{name}")
		{
			std::string text = getString(key);
			if (const size_t at = text.find(mark); at != std::string::npos)
				text.replace(at, std::strlen(mark), name);
			return text;
		}

		/// @brief The crown behind the name of the host
		void drawCrown()
		{
			ImGui::SameLine();
			ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "%s", ICON_FA_CROWN);
			UI::tooltip(getString("live_host"));
		}

		std::string timeOf(double at)
		{
			const auto seconds = static_cast<std::time_t>(at / 1000);
			const std::tm* local = at > 0 && at < 4e12 ? std::localtime(&seconds) : nullptr;
			char text[8]{};
			if (local)
				std::strftime(text, sizeof(text), "%H:%M", local);
			return text;
		}

		ImU32 withAlpha(ImU32 color, float alpha)
		{
			const float own = static_cast<float>(color >> IM_COL32_A_SHIFT & 0xff);
			return (color & ~IM_COL32_A_MASK) | static_cast<ImU32>(own * std::clamp(alpha, 0.0f, 1.0f)) << IM_COL32_A_SHIFT;
		}
	}

	bool Window::isInUse() const
	{
		const ImGuiContext& g = *ImGui::GetCurrentContext();
		const ImGuiWindow* window = g.ActiveId ? g.ActiveIdWindow : ImGui::IsMouseDown(ImGuiMouseButton_Left) ? g.HoveredWindow : nullptr;
		if (!window)
			return false;
		const ImGuiID root = window->RootWindow->ID;
		return root == ImHashStr(WINDOW_ID) || root == ImHashStr(CHAT_ID);
	}

	// ---- Toolbar -------------------------------------------------------------------------------------------------

	void Window::drawToolbar(Editor& live)
	{
		const bool isOff = live.getStatus() == Editor::Status::Off;
		UI::toolbarSeparator();
		if (UI::toolbarButton(ICON_FA_USERS, getString("live"), "", true, open))
			open = !open;
		if (UI::toolbarButton(ICON_FA_BOLT, (std::string(getString("live_quick")) + "\n" + getString("live_quick_hint")).c_str(), "", isOff))
			quickConnect(live);
		if (UI::toolbarButton(ICON_FA_UNLINK, getString("live_leave"), "", !isOff))
			live.leave();
		drawStatus(live);
	}

	void Window::quickConnect(Editor& live)
	{
		const char* clipboard = ImGui::GetClipboardText();
		auto address = Address::parse(clipboard ? clipboard : "", "");
		if (!address)
			address = Address::parse(config.liveLastLink, "");
		if (address)
			live.join(*address);
		else
			open = true;
	}

	void Window::drawStatus(Editor& live)
	{
		const auto status = live.getStatus();
		std::string label = getString(status == Editor::Status::Off ? "live_status_off" : status == Editor::Status::Connecting ? "live_joining" :
		                             status == Editor::Status::On ? "live_status_on" : "live_status_interrupted");
		if (const auto progress = live.getSongProgress(); progress && status == Editor::Status::On)
			label = IO::formatString("%s %d%%", getString("live_song_loading"), static_cast<int>(*progress * 100));
		const char* text = label.c_str();
		std::vector<ImU32> dots;
		if (status == Editor::Status::On)
		{
			dots.push_back(colorOf(live.getSlot()));
			for (const auto& person : live.getPeople())
				dots.push_back(colorOf(person.slot));
		}
		else
		{
			dots.push_back(status == Editor::Status::Off ? IM_COL32(128, 128, 128, 255) :
			               status == Editor::Status::Connecting ? IM_COL32(255, 200, 60, 255) : IM_COL32(255, 90, 90, 255));
		}

		const float radius = std::floor(ImGui::GetFontSize() * 0.3f);
		const float step = radius * 2 + 4;
		const ImVec2 textSize = ImGui::CalcTextSize(text);
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const ImVec2 size{ 8 + step * dots.size() + 4 + textSize.x + 8, UI::toolbarBtnSize.y };
		if (ImGui::InvisibleButton("##live_status", size))
			open = true;
		const bool hovered = ImGui::IsItemHovered();
		ImDrawList* drawList = ImGui::GetWindowDrawList();
		if (hovered)
			drawList->AddRectFilled(at, { at.x + size.x, at.y + size.y }, ImGui::GetColorU32(ImGuiCol_ButtonHovered), ImGui::GetStyle().FrameRounding);
		float x = at.x + 8 + radius;
		for (const ImU32 dot : dots)
		{
			drawList->AddCircleFilled({ x, at.y + size.y * 0.5f }, radius, dot);
			x += step;
		}
		drawList->AddText({ x - radius + 4, at.y + std::floor((size.y - textSize.y) * 0.5f) },
		                  ImGui::GetColorU32(status == Editor::Status::Off ? ImGuiCol_TextDisabled : ImGuiCol_Text), text);

		std::string tip;
		if (status == Editor::Status::On || status == Editor::Status::Interrupted)
		{
			const std::string crown = std::string(" ") + ICON_FA_CROWN;
			tip = nameOf(live.getSlot(), config.liveName) + " (" + getString("live_you") + ")" + (live.isHost() ? crown : "");
			for (const auto& person : live.getPeople())
				tip += "\n" + nameOf(person.slot, person.here.name) + (person.host ? crown : "");
			if (status == Editor::Status::Interrupted)
				tip += std::string("\n") + getString("live_offline");
		}
		else if (status == Editor::Status::Off && live.getWhy() != Why::None)
		{
			tip = describe(live.getWhy());
		}
		if (hovered && !tip.empty() && ImGui::BeginTooltip())
		{
			ImGui::TextUnformatted(tip.c_str());
			ImGui::EndTooltip();
		}
		ImGui::SameLine();
	}

	// ---- Window --------------------------------------------------------------------------------------------------

	void Window::join(Editor& live, const std::string& text)
	{
		const auto address = Address::parse(text, Address::cleanServer(config.liveServer));
		linkError = address ? "" : getString("live_bad_link");
		if (!address)
			return;
		live.join(*address);
		if (live.getStatus() != Editor::Status::Off)
			link.clear();
	}

	void Window::update(Editor& live, ScoreContext& context, ScoreEditorTimeline& timeline, const std::function<void()>& openSong)
	{
		// What went wrong has to be seen
		if (live.getWhy() != lastWhy)
		{
			lastWhy = live.getWhy();
			open = open || lastWhy != Why::None;
		}
		// So does the question where to save the song
		const bool needsSong = live.needsSongFile() || live.hasSongSaveFailed();
		open = open || (needsSong && !neededSong);
		neededSong = needsSong;
		if (live.getNoticeCount() != lastNotice)
		{
			lastNotice = live.getNoticeCount();
			noticeUntil = ImGui::GetTime() + STAY;
		}
		drawQuestion();
		if (!open)
			return;

		const float unit = ImGui::GetFontSize();
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		ImGui::SetNextWindowSize({ unit * 27, 0 }, ImGuiCond_Always);
		ImGui::SetNextWindowSizeConstraints({ 0, 0 }, { FLT_MAX, viewport->WorkSize.y * 0.95f });
		ImGui::SetNextWindowPos(viewport->GetWorkCenter(), ImGuiCond_FirstUseEver, { 0.5f, 0.5f });
		ImGui::SetNextWindowViewport(viewport->ID);
		if (!ImGui::Begin((std::string(ICON_FA_USERS) + " " + getString("live") + WINDOW_ID).c_str(), &open,
		                  ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoResize))
		{
			ImGui::End();
			return;
		}

		const ImVec2 full{ -1, 0 };
		const auto status = live.getStatus();
		const bool isIn = status == Editor::Status::On || status == Editor::Status::Interrupted;
		if (!isIn)
		{
			hint(getString("live_hint"));
			const bool connecting = status == Editor::Status::Connecting;
			ImGui::BeginDisabled(connecting);
			if (ImGui::Button(getString(connecting ? "live_joining" : "live_start"), full))
			{
				linkError.clear();
				live.share(config.liveServer);
			}
			ImGui::Spacing();
			const float joinWidth = ImGui::CalcTextSize(getString("live_join")).x + ImGui::GetStyle().FramePadding.x * 4;
			ImGui::SetNextItemWidth(-joinWidth - ImGui::GetStyle().ItemSpacing.x);
			const bool entered = ImGui::InputTextWithHint("##live_link", getString("live_link"), &link, ImGuiInputTextFlags_EnterReturnsTrue);
			if (ImGui::IsItemEdited())
				linkError.clear();
			ImGui::SameLine();
			if (ImGui::Button(getString("live_join"), { joinWidth, 0 }) || entered)
				join(live, link);
			ImGui::EndDisabled();
			if (!linkError.empty())
				hint(linkError.c_str(), true);
			else if (live.getWhy() != Why::None)
				hint(describe(live.getWhy()), true);
			else if (ImGui::GetTime() < noticeUntil)
				hint(live.getNotice().c_str(), true);
			hint(getString("live_song_hint"));
		}
		else
		{
			if (ImGui::Button(getString("live_copy"), full))
			{
				ImGui::SetClipboardText(live.getLink().c_str());
				copiedUntil = ImGui::GetTime() + STAY;
			}
			if (ImGui::GetTime() < copiedUntil)
				hint(getString("live_copied"));
			std::string shown = live.getLink();
			ImGui::SetNextItemWidth(-1);
			ImGui::InputText("##live_own_link", &shown, ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_AutoSelectAll);

			drawPeople(live, context, timeline);
			if (live.isGuest())
				hint(getString("live_host_hint"));
			if (status == Editor::Status::Interrupted)
				hint(getString("live_offline"), true);
			if (const auto progress = live.getSongProgress())
			{
				hint(getString("live_song_loading"));
				ImGui::ProgressBar(*progress, { -1, 0 }, IO::formatString("%d%%", static_cast<int>(*progress * 100)).c_str());
			}
			else if (const auto& song = live.getMissingSong())
			{
				const bool canAsk = live.canAskForSong(), needsFile = live.needsSongFile();
				const char* text = live.hasSongSaveFailed() ? "live_song_unsaved" : needsFile ? "live_song_waiting" :
				                   canAsk && live.hasSongFailed() ? "live_song_failed" : "live_song_missing";
				hint((std::string(getString(text)) + " " + song->name).c_str(), true);
				if (needsFile)
				{
					if (ImGui::Button(getString("live_song_save"), full))
						chooseSongFile(live);
				}
				else if (canAsk)
				{
					if (ImGui::Button(getString("live_song_again"), { (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f, 0 }))
						live.retrySong();
					ImGui::SameLine();
				}
				if (ImGui::Button(getString("live_open_song"), full))
					openSong();
			}
			ImGui::Spacing();
			if (ImGui::Button(getString("live_leave"), full))
				live.leave();
			hint(getString("live_leave_hint"));
		}

		drawSettings(live);
		ImGui::End();
	}

	void Window::chooseSongFile(Editor& live)
	{
		IO::FileDialog dialog("Save Song", Application::windowState.windowHandle);
		dialog.inputFilename = live.getSongFilename();
		dialog.defaultExtension = IO::File::getFileExtension(dialog.inputFilename);
		if (dialog.saveFile() == IO::FileDialogResult::OK)
			live.setSongFile(dialog.outputFilename);
	}

	void Window::askToKick(Editor& live, const Person& person)
	{
		Question question{ .text = named("live_kick_ask", nameOf(person.slot, person.here.name)), .yes = getString("live_kick"), .no = getString("cancel") };
		const auto [kind, before] = live.getBefore(person);
		if (before)
		{
			const std::string time = timeOf(before->at);
			question.option = getString("live_back") + (time.empty() ? "" : " (" + time + ")");
		}
		question.hint = getString(before ? "live_back_hint" : kind == Visits::Kind::NoEdits ? "live_back_none" : "live_back_unknown");
		question.answered = [&live, person](bool isYes, bool isOptionSet)
		{
			if (isYes)
				live.kick(person, isOptionSet);
		};
		ask(std::move(question));
	}

	void Window::drawQuestion()
	{
		if (questions.empty())
			return;
		const std::string title = std::string(getString("live")) + "###live_question";
		if (!ImGui::IsPopupOpen(title.c_str()))
		{
			isOptionSet = false;
			ImGui::OpenPopup(title.c_str());
		}
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(viewport->GetWorkCenter(), ImGuiCond_Always, { 0.5f, 0.5f });
		ImGui::SetNextWindowSize({ ImGui::GetFontSize() * 28, 0 }, ImGuiCond_Always);
		ImGui::SetNextWindowViewport(viewport->ID);
		if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoResize))
			return;
		const Question& question = questions.front();
		ImGui::PushTextWrapPos(0.0f);
		ImGui::TextUnformatted(question.text.c_str());
		ImGui::Spacing();
		if (!question.option.empty())
		{
			ImGui::Checkbox("##option", &isOptionSet);
			ImGui::SameLine();
			ImGui::TextUnformatted(question.option.c_str());
			if (ImGui::IsItemClicked())
				isOptionSet = !isOptionSet;
		}
		ImGui::PopTextWrapPos();
		if (!question.hint.empty())
			hint(question.hint.c_str());
		ImGui::Spacing();

		const ImVec2 size{ (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f, 0 };
		const bool isYes = ImGui::Button(question.yes.c_str(), size);
		ImGui::SameLine();
		const bool isNo = ImGui::Button(question.no.c_str(), size) || (question.canEscape && ImGui::IsKeyPressed(ImGuiKey_Escape));
		if (isYes || isNo)
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		if (isYes || isNo)
		{
			// What follows may ask something else
			const auto answered = std::move(questions.front().answered);
			questions.pop_front();
			if (answered)
				answered(isYes, isOptionSet);
		}
	}

	void Window::drawPeople(Editor& live, ScoreContext& context, ScoreEditorTimeline& timeline)
	{
		ImGui::Spacing();
		drawDot(colorOf(live.getSlot()));
		ImGui::TextUnformatted((nameOf(live.getSlot(), config.liveName) + " (" + getString("live_you") + ")").c_str());
		if (live.isHost())
			drawCrown();
		for (const auto& person : live.getPeople())
		{
			ImGui::PushID(person.me.c_str());
			drawDot(colorOf(person.slot));
			// The host may be here a second time
			const bool canOrder = live.isHost() && !person.host;
			const float button = ImGui::GetFrameHeight() * 1.2f, gap = ImGui::GetStyle().ItemInnerSpacing.x;
			const float right = ImGui::GetContentRegionMax().x - button * (canOrder ? 3 : 1) - gap * (canOrder ? 2 : 0);
			const ImVec2 at = ImGui::GetCursorScreenPos();
			ImGui::PushClipRect(at, { ImGui::GetWindowPos().x + right - 4, at.y + ImGui::GetFrameHeight() }, true);
			const std::string name = nameOf(person.slot, person.here.name);
			ImGui::TextUnformatted(name.c_str());
			if (person.host)
				drawCrown();
			ImGui::PopClipRect();
			ImGui::SameLine(right);
			if (ImGui::Button(ICON_FA_MAP_MARKER_ALT, { button, 0 }))
			{
				timeline.setPlaying(context, false);
				timeline.scrollTimeline(context, person.here.tick);
			}
			UI::tooltip(getString("live_goto"));
			if (canOrder)
			{
				ImGui::SameLine(0, gap);
				if (ImGui::Button(ICON_FA_CROWN, { button, 0 }))
					ask({ .text = named("live_host_ask", name), .yes = getString("live_host_give"), .no = getString("cancel"),
					      .answered = [&live, person](bool isYes, bool) { if (isYes) live.makeHost(person); } });
				UI::tooltip(getString("live_host_give"));
				ImGui::SameLine(0, gap);
				if (ImGui::Button(ICON_FA_USER_TIMES, { button, 0 }))
					askToKick(live, person);
				UI::tooltip(getString("live_kick"));
			}
			ImGui::PopID();
		}
		if (live.getPeople().empty())
			hint(getString("live_alone"));
		ImGui::Spacing();
	}

	void Window::drawSettings(Editor& live)
	{
		ImGui::Spacing();
		ImGui::SeparatorText(getString("settings"));
		if (!settingsRead)
		{
			nameEdit = config.liveName;
			serverEdit = config.liveServer;
			settingsRead = true;
		}

		UI::beginPropertyColumns("live_settings");
		UI::propertyLabel(getString("live_name"));
		ImGui::InputTextWithHint("##live_name", getString("live_person"), &nameEdit);
		if (ImGui::IsItemDeactivatedAfterEdit())
		{
			config.liveName = nameEdit = shorten(nameEdit, 40);
			live.tell();
		}
		ImGui::NextColumn();

		UI::propertyLabel(getString("live_every"));
		float seconds = config.livePolling;
		if (ImGui::SliderFloat("##live_every", &seconds, 0.2f, 2.0f, "%.1f s", ImGuiSliderFlags_AlwaysClamp))
			config.livePolling = std::round(seconds * 10) / 10;
		UI::tooltip(getString("live_every_hint"));
		ImGui::NextColumn();

		UI::propertyLabel(getString("live_server"));
		const bool isOff = live.getStatus() == Editor::Status::Off;
		ImGui::BeginDisabled(!isOff);
		ImGui::InputText("##live_server", &serverEdit);
		if (ImGui::IsItemDeactivatedAfterEdit())
		{
			const std::string clean = Address::cleanServer(serverEdit);
			// An empty field brings back the usual one
			config.liveServer = serverEdit = clean.empty() ? ApplicationConfiguration::DEFAULT_LIVE_SERVER : clean;
		}
		ImGui::EndDisabled();
		UI::tooltip(getString("live_server_hint"));
		ImGui::NextColumn();

		UI::propertyLabel(getString("live_songs"));
		const char* places[]{ getString("live_songs_folder"), getString("live_songs_ask") };
		int place = config.songAskWhere;
		if (ImGui::Combo("##live_songs", &place, places, 2))
			config.songAskWhere = place == 1;
		ImGui::NextColumn();

		if (!config.songAskWhere)
		{
			UI::propertyLabel(getString("live_song_folder"));
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - UI::btnSmall.x - ImGui::GetStyle().ItemSpacing.x);
			ImGui::InputTextWithHint("##live_song_folder", live.getDefaultSongFolder().c_str(), &config.songFolder);
			UI::tooltip((config.songFolder.empty() ? live.getDefaultSongFolder() : config.songFolder).c_str());
			ImGui::SameLine();
			if (ImGui::Button("...##live_song_folder_pick", UI::btnSmall))
			{
				IO::FileDialog dialog("Choose Folder", Application::windowState.windowHandle);
				dialog.initialDirectory = config.songFolder;
				if (dialog.openFolder() == IO::FileDialogResult::OK)
					config.songFolder = dialog.outputFilename;
			}
			ImGui::NextColumn();
		}

		UI::propertyLabel(getString("chat_opacity"));
		float opacity = config.chatOpacity * 100;
		if (ImGui::SliderFloat("##chat_opacity", &opacity, 0, 100, "%.0f%%", ImGuiSliderFlags_AlwaysClamp))
			config.chatOpacity = opacity / 100;
		ImGui::NextColumn();
		UI::endPropertyColumns();

		ImGui::Checkbox(getString("chat_popups"), &config.chatPopups);
		ImGui::BeginDisabled(config.chatX < 0);
		if (ImGui::Button(getString("chat_reset"), { -1, 0 }))
			config.chatX = config.chatY = -1;
		ImGui::EndDisabled();
	}

	// ---- Chat ----------------------------------------------------------------------------------------------------

	void Window::setChatOpen(bool isOpen)
	{
		chatOpen = isOpen;
		fresh.clear();
		unread = 0;
		toEnd = true;
		focusMessage = isOpen;
	}

	void Window::readChat(Editor& live)
	{
		const bool isFirst = !started;
		if (!isFirst && live.getChatRevision() == chatRevision)
			return;
		chatRevision = live.getChatRevision();
		lines = live.getLines();
		for (const auto& line : lines)
		{
			// Those from before one came aren't news
			if (!known.insert(line.id).second || isFirst || line.mine || chatOpen)
				continue;
			++unread;
			if (config.chatPopups)
				fresh[line.id] = ImGui::GetTime() + STAY;
		}
		started = true;
	}

	void Window::drawLines(const std::vector<const ChatLine*>& shown, float width) const
	{
		for (const ChatLine* line : shown)
		{
			const float alpha = line->waiting ? 0.6f : 1.0f;
			const std::string name = nameOf(line->slot, line->name);
			const std::string time = timeOf(line->at);
			ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
			ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
			ImGui::PushStyleColor(ImGuiCol_Text, colorOf(line->slot));
			ImGui::TextUnformatted(name.c_str());
			ImGui::PopStyleColor();
			if (!time.empty())
			{
				ImGui::SameLine(0, ImGui::GetFontSize() * 0.4f);
				ImGui::TextDisabled("%s", time.c_str());
			}
			// A short message goes next to the name
			const float used = ImGui::CalcTextSize((name + time).c_str()).x + ImGui::GetFontSize() * 1.2f;
			if (used + ImGui::CalcTextSize(line->text.c_str()).x <= width && line->text.find('\n') == std::string::npos)
				ImGui::SameLine(0, ImGui::GetFontSize() * 0.4f);
			ImGui::TextUnformatted(line->text.c_str());
			ImGui::PopTextWrapPos();
			ImGui::PopStyleVar();
		}
	}

	void Window::updateChat(Editor& live, const ImRect& timeline)
	{
		dragging = false;
		const auto status = live.getStatus();
		if (status != Editor::Status::On && status != Editor::Status::Interrupted)
		{
			if (started)
			{
				started = chatOpen = false;
				unread = 0;
				known.clear();
				fresh.clear();
				lines.clear();
				message.clear();
			}
			return;
		}
		readChat(live);
		std::erase_if(fresh, [](const auto& entry) { return entry.second <= ImGui::GetTime(); });

		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const ImVec2 area = viewport->Size, areaPos = viewport->Pos;
		if (area.x < 80 || area.y < 60)
			return;
		const float unit = ImGui::GetFontSize();
		const float row = std::floor(ImGui::GetFrameHeight() * 1.2f);
		const float handle = row;
		const float pad = std::floor(unit * 0.4f);

		const float minW = std::min(unit * 12, area.x), minH = std::min(unit * 6, area.y);
		const float w = std::floor(chatOpen ? std::clamp(config.chatWidth * unit, minW, area.x) : row + handle);
		const float h = std::floor(chatOpen ? std::clamp(config.chatHeight * unit, minH, area.y) : row);
		// The lower left corner stays where it is when the chat opens. Always entirely inside the main window, so that it stays within reach.
		const bool isPlaced = config.chatX >= 0 && config.chatY >= 0;
		const float left = isPlaced ? config.chatX * area.x : timeline.Min.x - areaPos.x + pad;
		const float bottom = isPlaced ? config.chatY * area.y : timeline.Max.y - areaPos.y - pad;
		const ImVec2 rel(std::floor(std::clamp(left, 0.0f, area.x - w)), std::floor(std::clamp(bottom - h, 0.0f, area.y - h)));
		const ImVec2 boxMin(std::floor(areaPos.x) + rel.x, std::floor(areaPos.y) + rel.y);
		const ImVec2 boxMax(boxMin.x + w, boxMin.y + h);
		const float rounding = 8.0f;
		const ImU32 background = IM_COL32(17, 19, 42, 255);

		ImGui::SetNextWindowViewport(viewport->ID);
		ImGui::SetNextWindowPos(boxMin);
		ImGui::SetNextWindowSize({ w, h });
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1));
		ImGui::Begin(CHAT_ID, nullptr,
		             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoDocking |
		                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
		ImGui::PopStyleVar(3);
		UI::keepAbovePanels();

		ImDrawList* drawList = ImGui::GetWindowDrawList();
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		const bool hovered = mouse.x >= boxMin.x && mouse.x < boxMax.x && mouse.y >= boxMin.y && mouse.y < boxMax.y;
		drawList->AddRectFilled(boxMin, boxMax, withAlpha(background, chatOpen ? config.chatOpacity : std::max(config.chatOpacity, hovered ? 0.8f : 0.45f)), rounding);
		if (chatOpen)
			drawList->AddRect(boxMin, boxMax, IM_COL32(255, 255, 255, 64), rounding);

		const auto dragArea = [&](const char* id, const ImVec2& pos, const ImVec2& size, ImGuiMouseCursor cursor, auto&& onDrag)
		{
			ImGui::SetCursorScreenPos(pos);
			ImGui::InvisibleButton(id, size);
			const bool active = ImGui::IsItemActive();
			if (ImGui::IsItemActivated())
			{
				const float start[]{ mouse.x, mouse.y, rel.x, rel.y, w, h };
				std::ranges::copy(start, dragStart);
			}
			if (active || ImGui::IsItemHovered())
				ImGui::SetMouseCursor(cursor);
			if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f))
			{
				dragging = true;
				onDrag(ImVec2(mouse.x - dragStart[0], mouse.y - dragStart[1]));
			}
			return active || ImGui::IsItemHovered();
		};
		const auto move = [&](const ImVec2& delta)
		{
			config.chatX = std::clamp(dragStart[2] + delta.x, 0.0f, area.x - w) / area.x;
			config.chatY = (std::clamp(dragStart[3] + delta.y, 0.0f, area.y - h) + h) / area.y;
		};
		const auto drawGrip = [&](const ImVec2& p, bool isLit)
		{
			for (const float f : { 0.36f, 0.50f, 0.64f })
			{
				const float y = std::floor(p.y + handle * f);
				drawList->AddRectFilled({ p.x + handle * 0.28f, y }, { p.x + handle * 0.72f, y + 1.5f },
				                        IM_COL32(255, 255, 255, isLit ? 255 : hovered ? 190 : 90));
			}
		};

		// The button that opens and closes it is always in the lower left corner
		const ImVec2 toggle(boxMin.x, boxMax.y - row);
		if (!chatOpen)
		{
			const ImVec2 grip(toggle.x + row, toggle.y);
			drawGrip(grip, dragArea("##move", grip, { handle, row }, ImGuiMouseCursor_ResizeAll, move));
		}
		else
		{
			// The whole upper edge moves it, and its right corner changes the size
			const float corner = std::floor(handle * 0.6f);
			const bool moving = dragArea("##move", { boxMin.x, boxMin.y + 2 }, { w - corner, row - 2 }, ImGuiMouseCursor_ResizeAll, move);
			drawList->AddText({ boxMin.x + pad * 2, boxMin.y + std::floor((row - unit) * 0.5f) }, IM_COL32(255, 255, 255, 220), getString("chat"));
			drawGrip({ boxMax.x - corner - handle, boxMin.y }, moving);
			const bool sizing = dragArea("##size", { boxMax.x - corner, boxMin.y }, { corner, corner }, ImGuiMouseCursor_ResizeNESW,
			                             [&](const ImVec2& delta)
			                             {
				                             const float newW = std::clamp(dragStart[4] + delta.x, minW, std::max(minW, area.x - dragStart[2]));
				                             const float newH = std::clamp(dragStart[5] - delta.y, minH, std::max(minH, dragStart[3] + dragStart[5]));
				                             config.chatWidth = std::clamp(newW / unit, 12.0f, 60.0f);
				                             config.chatHeight = std::clamp(newH / unit, 6.0f, 60.0f);
			                             });
			for (const float f : { 0.35f, 0.7f })
				drawList->AddLine({ boxMax.x - 4 - corner * f, boxMin.y + 4 }, { boxMax.x - 4, boxMin.y + 4 + corner * f },
				                  IM_COL32(255, 255, 255, sizing ? 255 : hovered ? 190 : 90), 1.5f);

			// Messages
			ImGui::SetCursorScreenPos({ boxMin.x + pad, boxMin.y + row });
			const ImVec2 listSize(w - pad * 2, h - row * 2 - pad);
			if (ImGui::BeginChild("##lines", listSize, ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav))
			{
				const bool wasAtEnd = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - unit;
				if (lines.empty())
					hint(getString("chat_empty"));
				std::vector<const ChatLine*> all;
				for (const auto& line : lines)
					all.push_back(&line);
				drawLines(all, listSize.x - ImGui::GetStyle().ScrollbarSize);
				// Whoever scrolled up to read is left there
				if (toEnd || wasAtEnd)
					ImGui::SetScrollHereY(1.0f);
				toEnd = false;
			}
			ImGui::EndChild();

			// What one writes
			const float buttonY = boxMax.y - row + std::floor((row - ImGui::GetFrameHeight()) * 0.5f);
			ImGui::SetCursorScreenPos({ boxMin.x + row, buttonY });
			ImGui::SetNextItemWidth(w - row * 2);
			if (focusMessage)
			{
				ImGui::SetKeyboardFocusHere();
				focusMessage = false;
			}
			bool isSent = ImGui::InputTextWithHint("##message", getString("chat_write"), &message, ImGuiInputTextFlags_EnterReturnsTrue);
			if (ImGui::IsItemDeactivated() && ImGui::IsKeyPressed(ImGuiKey_Escape))
				setChatOpen(false);
			ImGui::SetCursorScreenPos({ boxMax.x - row, boxMax.y - row });
			isSent |= UI::transparentButton(ICON_FA_PAPER_PLANE, { row, row });
			UI::tooltip(getString("chat_send"));
			if (isSent)
			{
				live.say(message);
				message.clear();
				toEnd = true;
				focusMessage = true;
			}
		}

		ImGui::SetCursorScreenPos(toggle);
		if (UI::transparentButton(ICON_FA_COMMENTS, { row, row }))
			setChatOpen(!chatOpen);
		UI::tooltip(getString("chat"));
		if (unread)
		{
			const std::string count = unread > 99 ? "99+" : std::to_string(unread);
			const ImVec2 textSize = ImGui::GetFont()->CalcTextSizeA(unit * 0.75f, FLT_MAX, 0, count.c_str());
			const float height = unit * 0.9f, width = std::max(height, textSize.x + unit * 0.4f);
			const ImVec2 badge(toggle.x + row - width, toggle.y);
			drawList->AddRectFilled(badge, { badge.x + width, badge.y + height }, IM_COL32(230, 70, 70, 255), height * 0.5f);
			drawList->AddText(ImGui::GetFont(), unit * 0.75f, { badge.x + (width - textSize.x) * 0.5f, badge.y + (height - textSize.y) * 0.5f },
			                  IM_COL32_WHITE, count.c_str());
		}
		ImGui::End();

		// New messages over the closed chat. Clicks go through to what is below.
		std::vector<const ChatLine*> shown;
		if (!chatOpen)
			for (const auto& line : lines)
				if (fresh.contains(line.id))
					shown.push_back(&line);
		const bool hasNotice = ImGui::GetTime() < noticeUntil;
		if (shown.empty() && !hasNotice)
			return;
		if (shown.size() > AT_ONCE)
			shown.erase(shown.begin(), shown.end() - AT_ONCE);
		const float width = std::min(unit * 20, area.x - pad * 2);
		const bool isAbove = rel.y > area.y * 0.3f;
		ImGui::SetNextWindowViewport(viewport->ID);
		ImGui::SetNextWindowPos({ std::min(boxMin.x, areaPos.x + area.x - width), isAbove ? boxMin.y - 4 : boxMax.y + 4 }, ImGuiCond_Always, { 0, isAbove ? 1.0f : 0.0f });
		ImGui::SetNextWindowSize({ width, 0 });
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad * 1.5f, pad));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, rounding);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1));
		ImGui::PushStyleColor(ImGuiCol_WindowBg, withAlpha(background, config.chatOpacity));
		ImGui::Begin("##live_chat_new", nullptr,
		             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
		                 ImGuiWindowFlags_NoFocusOnAppearing);
		UI::keepAbovePanels();
		drawLines(shown, width - pad * 3);
		if (hasNotice)
			hint(live.getNotice().c_str(), true);
		ImGui::End();
		ImGui::PopStyleColor();
		ImGui::PopStyleVar(4);
	}
}
