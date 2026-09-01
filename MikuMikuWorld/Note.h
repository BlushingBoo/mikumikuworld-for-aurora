#pragma once

#include <vector>
#include <unordered_map>

#include "NoteTypes.h"
#include "ResourceManager.h"

namespace MikuMikuWorld
{
	constexpr auto MIN_NOTE_WIDTH = (uint8_t)1;
	constexpr auto MAX_NOTE_WIDTH = (uint8_t)1;
	constexpr auto MIN_LANE = (uint8_t)0;
	constexpr auto MAX_LANE = (uint8_t)16;
	constexpr uint8_t NUM_LANES = MAX_LANE - MIN_LANE + (uint8_t)1;

	constexpr const char *const SE_NONE = "";
	constexpr const char *const SE_PERFECT  = "perfect";  // Tap default
	constexpr const char *const SE_FLICK    = "flick";
	constexpr const char *const SE_TICK     = "tick";     // Hold mid / end default
	constexpr const char *const SE_CONNECT  = "connect";
	constexpr const char *const SE_PERFECT2 = "perfect2";
	constexpr const char *const SE_FLICK2   = "flick2";
	constexpr const char *const SE_TICK2    = "tick2";
	constexpr const char *const SE_CONNECT2 = "connect2";
	constexpr const char *const SE_PERFECT3 = "perfect3";
	constexpr const char *const SE_FLICK3   = "flick3";
	constexpr const char *const SE_TICK3    = "tick3";
	constexpr const char *const SE_CONNECT3 = "connect3";
	constexpr const char *const SE_PERFECT4 = "perfect4";
	constexpr const char *const SE_FLICK4   = "flick4";
	constexpr const char *const SE_TICK4    = "tick4";
	constexpr const char *const SE_CONNECT4 = "connect4";
	constexpr const char *const SE_METRONOME_STRONG = "metronome_strong";
	constexpr const char *const SE_METRONOME_WEAK   = "metronome_weak";

	constexpr const char *const SE_NAMES[] =
	{
		SE_PERFECT,
		SE_FLICK,
		SE_TICK,
		SE_CONNECT,
		SE_PERFECT2,
		SE_FLICK2,
		SE_TICK2,
		SE_CONNECT2,
		SE_PERFECT3,
		SE_FLICK3,
		SE_TICK3,
		SE_CONNECT3,
		SE_PERFECT4,
		SE_FLICK4,
		SE_TICK4,
		SE_CONNECT4,
	};

	enum class ZIndex : uint8_t
	{
		HoldLine,
		HoldTick,
		Note,
		zCount
	};

	enum class CustomSoundEffect : uint8_t
	{
		Default = 0,
		Alt2,
		Alt3,
		Alt4,
		Mute,
		Count
	};

	constexpr int toSfxInt(CustomSoundEffect sfx)
	{
		switch (sfx)
		{
			case CustomSoundEffect::Mute: return 1;
			case CustomSoundEffect::Alt2: return 2;
			case CustomSoundEffect::Alt3: return 3;
			case CustomSoundEffect::Alt4: return 4;
			default: return 0;
		}
	}

	constexpr CustomSoundEffect fromSfxInt(int val)
	{
		switch (val)
		{
			case 1: return CustomSoundEffect::Mute;
			case 2: return CustomSoundEffect::Alt2;
			case 3: return CustomSoundEffect::Alt3;
			case 4: return CustomSoundEffect::Alt4;
			default: return CustomSoundEffect::Default;
		}
	}

	extern int nextNoteID;

	struct HoldStep
	{
		int ID;
		HoldStepType step_type = HoldStepType::Normal;
	};

	struct Score;

	class HoldNote
	{
		public:

		HoldStep hold_start;
		std::vector<HoldStep> steps;
		HoldStep hold_end;

		///
		/// @brief Retrieve HoldStep according to given `index` within `[-1, steps.size()-1]`,
		///        where -1 stands for the start step
		/// @throw `std::out_of_range` if `index` is invalid
		/// @warning Reference returned by this method can be invalidated by vector reallocation
		///
		HoldStep &operator[](const int index);

		///
		/// @brief Retrieve HoldStep according to given `index` within `[-1, steps.size()-1]`,
		///       where -1 stands for the start step
		/// @throw `std::out_of_range` if `index` is invalid
		/// @warning Reference returned by this method can be invalidated by vector reallocation
		///
		const HoldStep &operator[](const int index) const;

		int getHoldStepIndex(const int stepID) const;

		void sortHoldSteps(const Score &score);
	};

	class Note
	{
		NoteType note_type;

		/// @brief Stores the hold step type locally to speed-up certain operations
		HoldStepType step_type = HoldStepType::Normal;

		public:

		int ID;
		int parentID{-1};
		int tick;

		/// @brief The lane of a note. For skipped hold mids it's the lane of the note outline.
		float lane;

		/// @brief The lane of the note sprite for skipped hold mids
		float skip_lane{-1.f};

		/// @brief The width of a note
		float width{1.f};

		FlickType flick{FlickType::None};

		int layer_id{0};

		// 0 means ungrouped
		uint8_t sublayer_id{0};

		ShortenToWindowType earlyWindowShortenType{ShortenToWindowType::None};
		CustomSoundEffect customSoundEffect{CustomSoundEffect::Default};
		CustomSoundEffect connectorSfx{CustomSoundEffect::Default}; // Used for Hold starts

		int marker{0};
		std::string comment{""};

		bool hasLine{true};
		/// @brief Whether the note overlap warn glow is drawn for this note or not.
		bool overlapWarnShown{};

		explicit Note(NoteType _type);
		explicit Note(NoteType _type, int tick, float lane, int ID, float width = 1.f);
		Note();

		NoteType getType() const;
		void setType(const NoteType nt);

		/// @brief Get the step type for notes that are hold steps
		/// @return The step type for notes that are hold steps
		HoldStepType getStepType() const;

		/// @brief Set the step type for notes that are hold steps
		/// @param hst The step type to set on the note
		void setStepType(const HoldStepType hst);

		std::string_view getTypeName4Aurora() const;

		uint8_t getFlickDirectionID() const;

		bool isHold(const std::unordered_map<int, HoldNote> &holdNotes) const;

		bool isFlick() const;

		bool isSimlineTarget(const std::unordered_map<int, HoldNote> &holdNotes) const;
		bool isSimlineDefault(const std::unordered_map<int, HoldNote> &holdNotes) const;

		bool hasEase() const;

		/// @brief Check if a note is a hold start
		/// @param holdNotes The list of hold notes to search through
		/// @return True if the note is a hold start, false otherwise
		bool isHoldStart(const std::unordered_map<int, HoldNote> &holdNotes) const;

		/// @brief Check if a note is a hold end
		/// @param holdNotes The list of hold notes to search through
		/// @return True if the note is a hold end, false otherwise
		bool isHoldEnd(const std::unordered_map<int, HoldNote> &holdNotes) const;

		/// @brief Check if a note is a hold mid (step)
		/// @param holdNotes The list of hold notes to search through
		/// @return True if the note is a hold mid, false otherwise
		bool isHoldMid(const std::unordered_map<int, HoldNote> &holdNotes) const;

		/// @brief Set the type of a hold element
		/// @param holdNotes The list of hold notes of the score
		/// @param holdType The hold type to set
		void setHoldType(std::unordered_map<int, HoldNote> &holdNotes, const HoldStepType holdType);

		/// @brief Flip a horizontal flick note.
		/// @brief It has no effect on vertical flick notes and non-flick notes.
		void flip();

		/// @brief Get note sound effect
		/// @param score The score
		/// @return The sound effect name
		std::string_view getSE(const Score &score) const;

		/// @brief Get the texture containing the note
		/// @return The texture containing the note
		const Texture &getNoteTexture() const;

		std::pair<const std::optional<const std::reference_wrapper<const Note>>, const std::optional<const std::reference_wrapper<const Note>>>
		getNonSkippedHoldStepNeighbours(const HoldNote &holdNote, const std::unordered_map<int, Note> &notes) const;

		/// @brief Get the non-skipped hold step below and the non-skipped hold step above the note
		/// @brief If no such hold step exists below the note the hold start is returned
		/// @brief If no such hold step exists above the note the hold end is returned
		/// @param score The score
		/// @return The pair of the non-skipped hold step below and the non-skipped hold step above of the note, if applicable, or std::nullopt otherwise
		std::pair<const std::optional<const std::reference_wrapper<const Note>>, const std::optional<const std::reference_wrapper<const Note>>>
		getNonSkippedHoldStepNeighbours(const Score &score) const;
	};
}
