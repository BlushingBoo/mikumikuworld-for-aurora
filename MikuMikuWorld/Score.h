#pragma once

#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include <json.hpp>

#include "IconsFontAwesome5.h"

#include "Constants.h"
#include "Math.h"
#include "Note.h"
#include "Tempo.h"

using namespace std::string_literals;

namespace MikuMikuWorld
{
	extern int nextSpeedChangeID;
	extern int nextTimeSkipID;
	extern int nextHiderID;

	/// @brief Notes' layer
	struct Layer
	{
		/// @brief The minimum valid value for a layer's note speed
		static constexpr auto MIN_NOTE_SPEED = 1.f;

		/// @brief The maximum valid value for a layer's note speed
		static constexpr auto MAX_NOTE_SPEED = 20.f;

		/// @brief The layer name
		std::string layer_name;

		/// @brief Player speed override (originally note_speed)
		std::string note_speed;

		/// @brief The layer's visibility
		bool hidden{};

		/// @brief Tells layers apart while others rename or move them in a shared session. Not saved in the chart.
		std::string key{makeKey()};

		static std::string makeKey();
	};

	/// @brief Bookmark-like functionality for the score
	struct Waypoint
	{
		/// @brief The archetype of this entity. Only relevant for (de)serialization.
		std::string archetype{"Waypoint"s};

		/// @brief The name of the waypoint
		std::string waypoint_name;

		/// @brief The tick on the score where the waypoint is located
		int tick{0};

		/// @brief The data corresponding to this entity. Only relevant for (de)serialization.
		/// @brief Should always be empty as waypoints don't carry any other informations (hence the `bool` element data type).
		std::vector<bool> data{};

		/// @brief The lane where Aurora Eclipse Editor shows this waypoint, in the units of the chart file.
		/// @brief Not used by this editor, only kept so that saving a chart doesn't lose it.
		double lane{-6.0};

		/// @brief The screen position of the waypoint editing control.
		/// @brief Necessary because by default it's positioned where the mouse pointer is,
		/// therefore when a new one is created it's confined to the lower right side of the screen,
		/// because that's where the waypoint creation button is placed. To fix this the position is
		/// stored when the waypoint editing control is created.
		Vector2 waypoint_control_position{};
	};

	// Missing members keep their default value, as charts saved by older versions have no lane
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Waypoint, archetype, waypoint_name, tick, data, lane)

	struct TimeSkip
	{
		static constexpr auto GROUP_MARKER{ICON_FA_LOCK};

		int ID{-1};
		int tick{0};
		float skip{0.0f}; // Distance offset in beats (e.g. +1.0 = +1 beat = +480 ticks)
		int layer_id = 0;
		uint8_t sublayer_id{0};
		float lane{0.0f};
		float width{1.0f};
		bool speedProduct{false};
		int marker{0};
		std::string comment;
		bool late{false};
	};

	struct SpeedChange
	{
		static constexpr auto GROUP_MARKER{ICON_FA_LOCK};

		int ID{-1};
		int tick{0};
		float speed{1.0f};
		int layer_id = 0;
		uint8_t sublayer_id{0};
		float lane{0.0f};
		float width{1.0f};
		bool interpolation{false};
		bool speedProduct{false};
		bool speedAddition{false};
		int marker{0};
		std::string comment;
	};

	struct Hider
	{
		int ID{-1};
		int tick{0};
		int opacity{100};
		int layer_id = 0;
		uint8_t sublayer_id{0};
		float lane{0.0f};
		float width{1.0f};
		bool interpolation{false};
		bool isConnector{false};
		bool opacityMultiplication{false};
		int marker{0};
		std::string comment;
	};

	struct ScoreMetadata
	{
		std::string musicFile;
		float musicOffset = 0.f;

		/// @brief How many half lanes the timeline shows past lane 5 on each side. Not saved in the chart.
		/// @see ScoreContext::updateLaneExtension
		uint8_t laneExtension = 2;

		/// @brief The number of hitpoints associated to the score
		int life = DEFAULT_HITPOINTS_NUMBER;
	};

	struct Score
	{
		inline static uint8_t nextSublayerID{1};

		ScoreMetadata metadata;
		std::unordered_map<int, Note> notes;
		std::unordered_map<int, HoldNote> holdNotes;

		/// @brief The list of tempo (BPM) changes on the timeline. Sorted.
		std::vector<Tempo> tempoChanges;

		std::map<int, TimeSignature> timeSignatures;
		std::unordered_map<int, SpeedChange> speedChanges;
		std::unordered_map<int, TimeSkip> timeSkips;
		std::unordered_map<int, Hider> hiders;
		std::vector<Layer> layers;

		// Needed because sublayers can be created and removed randomly and we need to serialize only those that exist at the time of saving
		std::vector<uint8_t> sublayers;

		/// @brief The list of waypoints on the timeline. Sorted ascendingly by tick.
		std::vector<Waypoint> waypoints;

		/// @brief Construct a new score
		/// @param isDefault - Specify whether this is a new score or an existing score; allows pre-defining certain elements when the score is new
		Score(const bool = true);

		/// @brief Which share of the sublayer IDs to use while editing together with others, or -1 when alone
		inline static int sublayerShare{-1};

		/// @brief Allocate and return a new unique sublayer ID that does not collide with any existing elements in the score
		uint8_t getNextSublayerID();
	};

	Score deserializeScore(const std::string &filename);
	void serializeScore(const Score &score, const std::string &filename);
}
