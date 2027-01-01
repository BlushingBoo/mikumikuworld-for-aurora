#pragma once
#include <set>
#include "ImGui/imgui_internal.h"

#include "Background.h"
#include "Constants.h"
#include "Rendering/Camera.h"
#include "Rendering/Framebuffer.h"
#include "Rendering/Renderer.h"
#include "ScoreContext.h"
#include "TimelineMode.h"

namespace MikuMikuWorld::Live
{
	class Editor;
}

namespace MikuMikuWorld
{
	class CopyHistoryManager;

	class ScoreEditorTimeline
	{
		// A reference to the score context to avoid needing to pass it all over the place
		ScoreContext &scoreContext;

		// A reference to the score renderer to avoid needing to pass it all over the place
		std::unique_ptr<Renderer> &scoreRenderer;

		/// @brief The maximum height in ticks where the hold extension by hold mid is performed
		static constexpr auto MAX_TICK_DIFF_FOR_HOLD_ENTENSION = (uint16_t)TICKS_PER_BEAT * 4;

		static constexpr auto HOLD_CUTOFF_X = (uint8_t)33;
		static constexpr auto HOLD_SLICE_WIDTH = (uint8_t)10;
		static constexpr auto HOLD_SLICE_SIZE = (uint8_t)5;

		TimelineMode currentMode{TimelineMode::Select};
		float laneOffset{};
		float maxOffset = 10'000.f;
		float minOffset{};
		float offset{};
		float visualOffset{};
		float scrollStartY{};

		/// @brief Timeline zoom. Affects elements' height only.
		float zoom = 1.f;

		static constexpr auto UNIT_HEIGHT = .15f;
		static constexpr auto SCROLL_UNIT = 50.f;
		static constexpr auto MIN_ZOOM = .10f;
		static constexpr auto MAX_ZOOM = 1'920.f;
		static constexpr auto WAVEFORM_SECONDS_PER_PIXEL = .005;

		/// @brief The width of the area around a note where the hand mouse cursor is displayed
		static constexpr auto NOTE_CONTROL_WIDTH = 32.f;

		/// @brief The height of the full note hitbox at zoom level 1 and 60 BPM
		static constexpr auto HITBOX_BASE_HEIGHT = TICKS_PER_BEAT / 20;

		/// @brief The minimum accepted playback speed
		static constexpr auto MIN_PLAYBACK_SPEED = .2f;

		/// @brief The maximum accepted playback speed
		static constexpr auto MAX_PLAYBACK_SPEED = 1.f;

		/// @brief The step size for increasing/decreasing the playback speed
		static constexpr auto PLAYBACK_SPEED_CHANGE_STEP = .1f;

		float minNoteYDistance{};
		int hoverLane{};
		int hoverTick{};

		/// @brief The ID of the hovered note
		int hoveredNoteID{};

		/// @brief Whether a tempo change has been right clicked
		bool hasRightClickedBPM{false};

		/// @brief The ID of the right clicked tempo change
		int rightClickedTempoTick{};

		bool estimateBpmDialogOpen{false};
		int estimateBpmStartTick{0};
		int estimateBpmEndTick{0};
		float estimateBpmDuration{0.0f};
		float estimateBpmOriginalEndBpm{120.0f};
		int estimateBpmBeats{1};

		int holdingNote{};
		int holdLane{};
		int holdTick{};
		int lastSelectedTick{};
		int division = 8;
		SnapMode snapMode = SnapMode::Absolute;

		bool mouseInTimeline{false};
		bool isHoveringNote{false};
		bool isHoldingNote{false};
		bool isMovingNote{false};
		bool skipUpdateAfterSortingSteps{false};
		bool dragging{false};
		bool dragBoxReleased{false};
		bool insertingHold{false};

		float time{};
		float timeLastFrame{};
		float playStartTime{};
		float engineStartTime{};
		float songPos{};
		float songPosLastFrame{};
		float playbackSpeed{1.f};
		bool playing{false};
		bool firstFrameOfPlayback{false};

		Camera camera;
		std::unique_ptr<Framebuffer> framebuffer;
		ImVec2 size;
		ImVec2 position;
		ImVec2 prevPos;
		ImVec2 prevSize;
		ImRect boundaries;
		bool mouseBlocked{ false };

		ImVec2 ctrlMousePos;
		ImVec2 dragStart;
		ImVec2 mousePos;

		Score prevUpdateScore;

		struct InputNotes
		{
			Note tap;
			Note holdStart;
			Note holdEnd;
			Note holdStep;
			Note flickLeft;
			Note flickRight;
			Note flickUp;
			Note flickDown;
		}
		inputNotes
		{
			Note(NoteType::Tap),
			Note(NoteType::HoldStart),
			Note(NoteType::HoldEnd),
			Note(NoteType::HoldMid),
			Note(NoteType::FlickLeft),
			Note(NoteType::FlickRight),
			Note(NoteType::FlickUp),
			Note(NoteType::FlickDown),
		};

		struct NoteTransform
		{
			int tick{};

			float lane{}, width{};

			static NoteTransform fromNote(const Note &note);

			bool isSame(const Note &note) const;

		} noteTransformOrigin;

		std::unordered_set<std::string> playingNoteSounds;
		mutable std::set<std::pair<int, int>> drawnOverlapPositions;
		static constexpr auto AUDIO_LOOK_AHEAD = .05f;

		/// @brief The details of the currently edited event
		struct EventEditParams
		{
			EventType editEventType = EventType::None;

			int editIndex = -1;

			float editBpm = 120.f;
			float editTimeSkip = 1.0f;

			int editTimeSignatureNumerator = 4;
			int editTimeSignatureDenominator = 4;

			float editSpeedChange = 1.f;
			int editHiderOpacity = 100;
			bool editInterpolation = false;
			bool editIsConnectorHider = false;
			bool editSpeedAddition = false;
			bool editOpacityMultiplication = false;

			std::string editWaypointName;
		} eventEdit{};

		void updateScrollbar();
		void updateScrollingPosition();
		void drawWaveform() const;

		enum class EaseState {
			None,
			Start,
			Mid,
			End
		};

		EaseState getSpeedChangeEaseState(const SpeedChange& sc) const;

		void drawSpeedChangeNote(const SpeedChange& speedChange, const Color& tint,
		                         const int offsetTick = 0, const int offsetLane = 0,
		                         const bool isOnSelectedLayer = true, bool isPreview = false) const;

		void drawSpeedChangeText(const SpeedChange& speedChange, const int offsetTick = 0,
		                         const int offsetLane = 0) const;

		float getHiderOpacityAt(const int tick, bool isConnector, const int selectedLayer) const;
		const char* getHiderTextureName(const Hider& hider) const;

		/// @brief Draw the line/curve connecting 2 consecutive notes in a hold
		/// @param n1 
		/// @param n2 
		/// @param tint - The color tint with which to draw the curve. If the curve is on a different layer then a different dedicated tint is used.
		/// @param offsetTick 
		/// @param offsetLane 
		/// @param startAlpha 
		/// @param endAlpha 
		/// @param selectedLayer - The currently selected layer. It's set to -1 if the Show All Layers button is active.
		void drawHoldCurve(const Note &n1,
						   const Note &n2,
						   const Color &tint,
						   const int offsetTick = 0,
						   const int offsetLane = 0,
						   const float startAlpha = 1.f,
						   const float endAlpha = 1.f,
						   const int selectedLayer = -1,
						   CustomSoundEffect connectorSfx = CustomSoundEffect::Default,
						   bool isPreview = false);

		/// @brief Draw hold notes (start, end and mids) on the timeline and the lines/curves connecting them
		/// @param notes - A list of notes; this is where we search for details that are not stored in a hold note
		/// @param note - The hold note to be drawn
		/// @param tint - The color tint with which to draw the hold note. If it's on a different layer then a different dedicated tint is used.
		/// @param selectedLayer - The currently selected layer. It's set to -1 if the Show All Layers button is active.
		/// @param offsetTicks 
		/// @param offsetLane 
		void drawHoldNote(std::unordered_map<int, Note> &notes,
						  const HoldNote &note,
						  const Color &tint,
						  const int selectedLayer = -1,
						  const int offsetTicks = 0,
						  const int offsetLane = 0,
						  bool drawNotes = true,
						  bool drawConnectors = true,
						  bool isPreview = false);

		/// @brief Draw notes that are not hold mids
		/// @param note 
		/// @param tint - The color tint with which to draw the note. If it's on a different layer then a different dedicated tint is used.
		/// @param offsetTick 
		/// @param offsetLane 
		/// @param isOnSelectedLayer - Whether the note is on the currently selected layer or not. Used to control the sprite's Z-order.
		void drawNote(Note &note,
					  const Color &tint,
					  const int offsetTick = 0,
					  const int offsetLane = 0,
					  const bool isOnSelectedLayer = true,
					  bool isPreview = false) const;

		void updateSpeedChange(SpeedChange& speedChange, EditArgs& edit);
		bool speedChangeNoteControl(SpeedChange& speedChange, const ImVec2& pos, const ImVec2& sz, const char* const id, const ImGuiMouseCursor cursor, EditArgs& edit);

		/// @brief Status bar: playback controls, division, zoom, current time and rhythm
		void drawStatusbar();

		/// @brief Manage dragging notes on the timeline
		/// @brief For holds, it's updating them so that the hold start is always below the hold mids and the hold end
		///	@brief and the hold mids are always below the hold end
		/// @param note 
		/// @param pos 
		/// @param sz 
		/// @param id 
		/// @param cursor 
		/// @return `true` when holding the note, `false` otherwise
		bool noteControl(Note &note,
						 const ImVec2 &pos,
						 const ImVec2 &sz,
						 const char *const id,
						 const ImGuiMouseCursor cursor);

		/// @brief The event editor popup
		void eventEditor(EditArgs& edit);

		/// @brief This function draws the graphical element associated with an event and the horizontal line that connects it to the timeline.
		/// @brief The graphical element is currently a button.
		/// @param xPos The position of the line
		/// @param pos The position of the graphical element
		/// @param color The color of the graphical element and of the line
		/// @param txt The label of the graphical element
		/// @param enabled Whether the control representing the graphical element should be enabled or not
		/// @return Whether the graphical element has been interacted with or not
		bool eventControl(const float xPos, Vector2 pos, const ImU32 color, const char * const txt, const bool enabled);

		bool bpmControl(const Score &score, const Tempo &tempo);
		bool bpmControl(const Score &score, const float bpm, const int tick, const bool enabled);
		bool timeSignatureControl(const Score &score, const int numerator, const int denominator, const int tick, const bool enabled);
		void drawTimeSkipNote(const TimeSkip &timeSkip, const Color &tint, const int offsetTick = 0, const int offsetLane = 0, const bool isOnSelectedLayer = true, bool isPreview = false) const;
		void drawTimeSkipText(const TimeSkip &timeSkip, const Color &tint, const int offsetTick = 0, const int offsetLane = 0, const bool isOnSelectedLayer = true, bool isPreview = false) const;
		void updateTimeSkip(TimeSkip &timeSkip, EditArgs &edit);
		bool timeSkipNoteControl(const TimeSkip &timeSkip, const ImVec2 &pos, const ImVec2 &size, const char *id, ImGuiMouseCursor cursor, EditArgs &edit);
		
		void drawHiderNote(const Hider &hider, const Color &tint, const int offsetTick = 0, const int offsetLane = 0, const bool isOnSelectedLayer = true, bool isPreview = false) const;
		void drawHiderText(const Hider &hider, const Color &tint, const int offsetTick = 0, const int offsetLane = 0, const bool isOnSelectedLayer = true, bool isPreview = false) const;
		void updateHider(Hider &hider, EditArgs &edit);
		bool hiderNoteControl(const Hider &hider, const ImVec2 &pos, const ImVec2 &size, const char *id, ImGuiMouseCursor cursor, EditArgs &edit);

		/// @brief The waypoint graphical representation
		/// @param score A reference to the score necessary for relative positioning
		/// @param waypoint The associated waypoint
		/// @return True if the (graphical) waypoint has been interacted with (i.e. "pressed")
		bool waypointControl(const Score &score, const Waypoint &waypoint);

		void previewInput(const EditArgs &edit);

		/// @brief Displays the copied elements in a shade after pasting (and before clicking to place)
		void previewPaste();
		void drawDragBoundIndicators();

		void executeInput(const EditArgs &edit);
		void insertTap(const EditArgs &edit) const;
		void insertHold(const EditArgs &edit) const;
		void insertHoldStep(const EditArgs &edit, const int holdId);
		void insertFlickLeft(const EditArgs &edit) const;
		void insertFlickRight(const EditArgs &edit) const;
		void insertFlickUp(const EditArgs &edit) const;
		void insertFlickDown(const EditArgs &edit) const;
		void insertHider(const EditArgs &edit) const;
		void insertEvent(const EditArgs &edit);
		void updateNoteSE();
		void updateMetronomeSE();
		void contextMenu();
		void openEstimateBpmDialog();
		void updateEstimateBpmDialog();

		int snapTickFromPos(const double posY) const;
		int positionToTick(const double pos) const;
		float tickToPosition(const int tick) const;
		float getNoteYPosFromTick(const int tick) const;
		int laneFromCenterPosition(const Score &score, const int lane, const int width);
		int speedChangeLaneFromCenterPosition(const Score &score, const int lane, const int width);
		float positionToLane(const float pos) const;
		float laneToPosition(const float lane) const;

		constexpr float getTimelineStartX() const;
		constexpr float getTimelineEndX() const;
		constexpr float getTimelineStartX(const Score &score) const;
		constexpr float getTimelineEndX(const Score &score) const;

		bool isNoteVisible(const Note &note, const int offsetTicks = 0) const;

		/// @brief Find the index of the closest hold note to a mid we want to place
		/// @param lane - The lane of the mid we want to place
		/// @param tick - The tick (beat) of the mid we want to place
		/// @return The index of the closest hold note to a mid we want to place
		int findClosestHold(const int lane,	const int tick) const;

		/// @brief Checks whether a hold mid is near enough to be joined to a hold note
		/// @param n1 - Lower end of the hold note
		/// @param n2 - Upper end of the hold note
		/// @param x - The horizontal coordinate of the mid
		/// @param y - The vertical coordintate of the mid
		/// @return True if the hold mid is near enough to be joined to a hold note
		bool isMouseInHoldPath(const Note &n1,
							   const Note &n2,
							   const float x,
							   const float y) const;

		/// @brief Update all holds after changing them
		/// @brief It makes sure that the hold starts are the lowest, the hold ends are the highest and the mids are in between
		/// @brief For reference, a hold is composed of a hold start note, a hold end note and any number of hold mid notes, including none
		void updateHolds();

		void updateNotes(EditArgs &edit);
		void updateNote(Note &note);
		void updateInputNotes(const Score &score, const EditArgs &edit);

		int roundTickDown(const int tick, const int division);
		void focusCursor(const ScoreContext &context, const Direction direction);

		void setPlaybackSpeed(const float speed);

		/// @brief Perform respective actions when pressing keyboard shortcuts.
		/// @brief The actions are performed on the selected notes.
		void handleKeyboardShortcuts();

		/// @brief Select all notes and speed changes in a group when:
		/// @brief - clicking on a grouped note
		/// @brief - selecting a grouped speed change
		/// @brief - selecting multiple notes and / or speed changes out of which at least one is grouped
		void handleGroupSelection();

		/// @brief Draw the cursors and the selections of those who edit the same chart
		void drawOthers(const ScoreContext &context) const;

		public:

		float laneWidth = 26.f;
		float notesHeight = 28.f;
		bool drawHoldStepOutlines = true;
		bool drawHitBoxes = false;
		bool newWaypointCreated{};
		Background background;

		ScoreEditorTimeline(ScoreContext &context, std::unique_ptr<Renderer> &renderer);

		float getZoom() const;
		void setZoom(const float zoom);

		int getDivision() const;
		void setDivision(const int div);

		SnapMode getSnapMode() const;
		void setSnapMode(const SnapMode sm);

		bool isPlaying() const;
		float getTime() const { return time; }

		/// @brief The part of the window where the lanes are, in screen coordinates
		const ImRect& getArea() const { return boundaries; }

		/// @brief Whether notes are being moved or placed right now
		bool isBusy() const { return isHoldingNote || isMovingNote || dragging || insertingHold; }

		/// @brief Shows where the people are who edit the same chart
		const Live::Editor* live{ nullptr };

		/// Keeps the timeline from reacting to the mouse while something on top of it is dragged
		void setMouseBlocked(bool blocked) { mouseBlocked = blocked; }
		void setPlaying(ScoreContext &context, const bool state);
		void stopPlaying(ScoreContext &context);
		void seekToTime(ScoreContext &context, float sec);

		void calculateMaxOffsetFromScore(const Score &score);

		/// @brief Draw the score timeline
		/// @param edit The changed note or event parameters
		/// @param renderer The renderer
		void update(ScoreContext &context, EditArgs &edit);

		void debug(const ScoreContext &context) const;

		void previousTick(ScoreContext &context);
		void nextTick(ScoreContext &context);

		TimelineMode getMode() const;
		void changeMode(const TimelineMode mode);

		void quantizeSelection();

		void scrollTimeline(ScoreContext &context, const int tick);

		void copySelectionWithPreview(const std::string &clipboardText, CopyHistoryManager *historyManager = nullptr);
	};
}
