#pragma once

#include <optional>

#include "InputBinding.h"
#include "NotesPreset.h"
#include "ScoreEditorTimeline.h"
#include "Stopwatch.h"
#include "CopyHistory.h"

namespace MikuMikuWorld
{
	enum class DialogResult : uint8_t
	{
		None,
		Ok,
		Cancel,
		Yes,
		No,
		Retry
	};

	class ScorePropertiesWindow
	{
		public:
		std::string pendingLoadMusicFilename;
		bool isPendingLoadMusic{};
		/// @brief The song file that the person wants to have, which a shared chart may not allow
		std::optional<std::string> chosenMusicFilename;
		void update(ScoreContext &context);
	};

	class ScoreNotePropertiesWindow
	{
		public:
		void update(ScoreContext &context);
	};

	class PresetsWindow
	{
		private:
		ImGuiTextFilter presetFilter;
		std::string presetName{};
		std::string presetDesc{};
		bool dialogOpen = false;

		DialogResult updateCreationDialog();

		public:
		void update(ScoreContext &context, PresetManager &presetManager);
	};

	class DebugWindow
	{
		public:
		void update(ScoreContext &context, ScoreEditorTimeline &timeline);
	};

	class SettingsWindow
	{
		private:
		Stopwatch inputTimer;
		const int inputTimeoutSeconds = 5;
		bool listeningForInput = false;
		int editBindingIndex = -1;
		int selectedBindingIndex = 0;

		void updateKeyConfig(MultiInputBinding *bindings[], int count);

		public:
		bool open = false;
		bool isBackgroundChangePending = false;

		/// @brief Application settings management
		/// @param context The score context
		void update(ScoreContext &context);
	};

	class RecentFileNotFoundDialog
	{
		public:
		std::string removeFilename;
		size_t removeIndex{0};
		bool open{false};

		DialogResult update();
		inline void close()
		{
			ImGui::CloseCurrentPopup();
		}
	};

	class UnsavedChangesDialog
	{
		public:
		bool open = false;
		inline void close()
		{
			ImGui::CloseCurrentPopup();
			open = false;
		}

		/// @brief Draw the confirmation popup displayed when there are unsaved changes
		/// @return The user choice
		DialogResult update();
	};

	class AboutDialog
	{
		public:
		bool open = false;
		DialogResult update();
	};

	class FirstLaunchDialog
	{
		public:
		bool open = false;
		inline void close()
		{
			ImGui::CloseCurrentPopup();
			open = false;
		}

		DialogResult update();
	};

	class CopyHistoryWindow
	{
		ImGuiTextFilter historyFilter;
		bool createPresetDialogOpen = false;
		nlohmann::json pendingPresetData;
		std::string presetName;
		std::string presetDesc;
		DialogResult updateCreationDialog();
		int copiedFeedbackId = -1;

		public:
		bool open = false;
		inline void close()
		{
			open = false;
		}

		void update(ScoreContext &context, PresetManager &presetManager, CopyHistoryManager &historyManager, ScoreEditorTimeline *timeline = nullptr);
	};

	/// @brief The layers manager
	class LayersWindow
	{
		/// @brief The layer's name
		std::string layerName;

		/// @brief The associated note speed for the layer
		std::string layerNoteSpeed;

		/// @brief Whether to open the editing dialog or not
		bool dialogOpen = false;

		/// @brief The index of the layer that is modified
		int layerIndex = -1;

		/// @brief The layer editing window
		/// @return Whether the user confirmed or canceled the changes
		DialogResult updateCreationDialog(ScoreContext &context);

		public:

		/// @brief The layers management panel
		/// @param context The score context
		void update(ScoreContext &context);
	};

	class WaypointsWindow
	{
		public:
		void update(ScoreContext &context, ScoreEditorTimeline &timeline);
	};

	class OptionsWindow
	{
		public:
		void update(ScoreContext &context, EditArgs &edit);
	};
}
