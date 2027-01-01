#pragma once

#include <functional>
#include <unordered_set>

#include "Audio/AudioManager.h"
#include "Audio/Waveform.h"
#include "HistoryManager.h"
#include "Score.h"
#include "ScoreStats.h"
#include "TimelineMode.h"

namespace MikuMikuWorld
{
	struct EditArgs
	{
		int noteWidth{1};
		HoldStepType stepType{HoldStepType::Normal};

		float bpm{160.f};
		int timeSignatureNumerator{4};
		int timeSignatureDenominator{4};
		float speedChangeValue{1.f};
		bool speedChangeInterpolation{false};
		bool speedChangeSpeedProduct{false};
		float timeSkipValue{1.f};
		bool timeSkipLate{false};
		int hiderOpacity{100};
		bool hiderInterpolation{false};
		bool isConnectorHider{false};
	};

	class EditorScoreData
	{
		public:
		std::string filename;
		std::string musicFilename;
		float musicOffset{};

		/// @brief The number of hitpoints associated to the score
		int life = DEFAULT_HITPOINTS_NUMBER;

		EditorScoreData() = default;
		EditorScoreData(const ScoreMetadata &metadata, const std::string &filename);
		ScoreMetadata toScoreMetadata() const;
	};

	struct PasteData
	{
		std::unordered_map<int, Note> notes;
		std::unordered_map<int, HoldNote> holds;
		std::unordered_map<int, SpeedChange> speedChanges;
		std::unordered_map<int, TimeSkip> timeSkips;
		std::unordered_map<int, Hider> hiders;
		bool pasting{false};
		bool isFlipped{false};
		int offsetTicks{};
		int offsetLane{};
		int midLane{};
		int minLaneOffset{};
		int maxLaneOffset{};
	};

	/// @brief The score manager
	class ScoreContext
	{
		/// @brief How much a note is moved when clamping or spreading a bunch of notes
		static constexpr auto NOTE_TANDEM_MOVE_STEP = 1.f;

		/// @brief Specify if there are chart elements for which cut has been selected
		bool cutSelected{};

		/// @brief Specify if this is the first time the cut elements are being pasted
		bool isCutSelectionAlreadyPasted{};

		/// @brief The projection required to get the tick of a selected note.
		/// @brief Needed because the selected notes are just a bunch of note IDs.
		const std::function<int(int)> noteIDToTickProjection;

		/// @brief The projection required to get a selected note.
		/// @brief Needed because the selected notes are just a bunch of note IDs.
		const std::function<Note(int)> noteIDToNoteProjection;

		/// @brief The projection required to get a selected speed change.
		/// @brief Needed because the selected speed changes are just a bunch of speed change IDs.
		const std::function<SpeedChange(int)> speedChangeIDToSpeedChangeProjection;

		public:

		/// @brief The score managed by the context
		Score score;

		EditorScoreData workingData;
		ScoreStats scoreStats;
		HistoryManager history;
		Audio::AudioManager audio;
		PasteData pasteData{};
		std::unordered_set<int> selectedNotes;
		std::unordered_set<int> selectedSpeedChanges;
		std::unordered_set<int> selectedTimeSkips;
		std::unordered_set<int> selectedHiders;
		Audio::WaveformMipChain waveformL, waveformR;

		/// @brief The tick where the playing bar (the cursor) is located currently.
		int cursorTick{};

		/// @brief Specifies if we should ask the user to save the changes on exit or not
		/// @brief It is true if the user made some sort of changes and she closes the window or the current score
		bool upToDate{true};

		/// @brief Specify if there are chart elements for which copy or cut has been selected
		bool copyOrCutSelected{};

		/// @brief Specify if we are currently loading a chart file.
		bool isLoadingScore{};

		int selectedLayer = 0;
		bool showAllLayers = false;

		std::function<void(const std::string&)> onClipboardCopy{ nullptr };

		/// @brief Takes the place of a plain undo or redo while others edit the same chart, whose edits have to stay.
		/// @brief Gets the state before and after the step.
		std::function<void(const Score &from, const Score &to)> takeStep{ nullptr };

		ScoreContext();

		struct SelectionStats
		{
			int total{ 0 };
			int combo{ 0 };
			int modifiers{ 0 };
			int taps{ 0 };
			int holds{ 0 };
			int ticks{ 0 };
			int flicks{ 0 };
			std::string formattedText;
		};

		SelectionStats getSelectionStats() const;

		bool hasSelection() const;
		bool hasHoldInSelection() const;
		std::unordered_set<int> getHoldsFromSelection() const;
		double getTimeAtCurrentTick() const;
		bool selectionHasStep() const;
		bool selectionCanConnect() const;

		/// @brief Check if the currently selected notes can be aligned
		/// @return True if the selected notes can be aligned
		bool selectionCanAlign() const;

		/// @brief Check if the currently selected notes and speed changes can be grouped
		/// @return True if the selected notes and speed changes can be grouped
		bool selectionCanGroup() const;

		/// @brief Check if the currently selected notes and speed changes can be ungrouped
		/// @return True if the selected notes and speed changes can be ungrouped
		bool selectionCanUngroup() const;

		/// @brief Normalizes a hold note so start, steps, and end are ordered by tick and have correct types and parentIDs
		void normalizeHold(int holdID);

		bool isNoteSelected(const Note &note) const;
		void selectAll();
		void clearSelection();

		void setLayer(int layer);

		/// @brief Deletes notes, speed changes, and / or time skips
		/// @param noteList - A list of note IDs
		/// @param highSpeedChangeList - A list of high speed change IDs
		/// @param timeSkipList - A list of time skip IDs
		void deleteSelection(const std::unordered_set<int> noteList, const std::unordered_set<int> highSpeedChangeList = {}, const std::unordered_set<int> timeSkipList = {}, const std::unordered_set<int> hiderList = {}, bool pushToHistory = true);

		/// @brief Flip a bunch of notes symmetrically over the score middle lane
		void flipSelection();

		/// @brief Flip a bunch of notes symmetrically over the middle lane between the leftmost and the rightmost selected notes
		void mirrorSelection();

		/// @brief Cram a bunch of notes closer
		void clampSelection();

		/// @brief Spread a bunch of notes wider
		void spreadSelection();

		/// @brief Diagonally align a bunch of notes
		void alignSelection();

		/// @brief Group together a bunch of notes with a bunch of speed changes
		void groupSelection();

		/// @brief Ungroup a bunch of grouped notes and speed changes
		void ungroupSelection();

		/// @brief Double the BPM while spreading the affected notes vertically
		void doubleBPM(const int currentTick);

		/// @brief Halve the BPM while crunching the affected notes vertically
		void halveBPM(const int currentTick);

		/// @brief Estimate BPM between two notes and adjust timing
		void estimateBPM(int startTick, int endTick, int beats, float newBpm, float originalEndBpm, int division);

		void cutSelection();
		void copySelection();
		void expandSublayerSelection();
		void deselectSublayer(int sublayer_id);
		std::unordered_set<int> getNotesActuallyDeleted(const std::unordered_set<int>& noteList) const;
		std::unordered_set<int> getExpandedNotes(const std::unordered_set<int>& notesToProcess) const;
		std::unordered_set<int> getPartialSublayerIDs(const std::unordered_set<int>& notesToProcess, const std::unordered_set<int>& scToProcess, const std::unordered_set<int>& tsToProcess, const std::unordered_set<int>& hidersToProcess, bool expandHolds = false);
		void ungroupPartialSublayers(const std::unordered_set<int>& notesToProcess, const std::unordered_set<int>& scToProcess, const std::unordered_set<int>& tsToProcess, const std::unordered_set<int>& hidersToProcess);
		void paste(const bool flip);
		void duplicateSelection(const bool flip);
		void flipPasteData();
		void mirrorPasteData();

		/// @brief Paste the copied/cut elements and put them in placement mode (i.e. follow the mouse)
		/// @param data The JSON serialization of the copied/cut elements
		/// @param flip Whether to flip the copied/cut elements or not
		void doPasteData(const nlohmann::json &data, const bool flip);

		/// @brief Cancel pasting the copied/cut elements.
		/// @brief Called when pressing ESC while in placement mode.
		void cancelPaste();

		/// @brief Update just pasted elements
		void confirmPaste();

		void shrinkSelection(Direction direction);

		void connectHoldsInSelection();
		void splitHoldInSelection();
		void repeatMidsInSelection(ScoreContext &context);

		void lerpSpeedChanges(const int division);

		/// @brief The lane extension setting the timeline was last adapted to
		int appliedLaneExtension{};

		/// @brief Make the timeline as wide as the lane extension setting says, or as wide as the chart needs if that's more.
		/// @brief The lanes of BPM changes, time signatures and waypoints don't count, since this editor doesn't use them.
		void updateLaneExtension();

		/// @brief Show another version of the chart, for example one with the edits of others.
		/// @brief Keeps the selection, the selected layer and the undo history.
		void replaceScore(Score next, int life, float musicOffset);

		/// @brief Keep the selected layer valid after the list of layers was replaced by another one
		void clampSelectedLayer();

		void undo();
		void redo();

		/// @brief Update what depends on the chart after a step through the history
		void afterStep();
		void pushHistory(std::string_view description, const Score &prev, const Score &current);

		/// @brief Get the description of the last change performed by the user via the UI
		/// @return The said description
		std::string_view getLastUserChange() const;
	};
}
