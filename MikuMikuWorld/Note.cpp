#include <algorithm>
#include <execution>
#include <stdexcept>

#include "Note.h"
#include "Score.h"

using namespace std::string_view_literals;

namespace MikuMikuWorld
{
	int nextNoteID = 1;
	int nextSpeedChangeID = 1;
	int nextTimeSkipID = 1;
	int nextHiderID = 1;

	HoldStep &HoldNote::operator[](const int index)
	{
		if (index < -1 || index >= (int)steps.size())
		{
			throw std::out_of_range("Index out of range in HoldNote[]");
		}
		return index == -1 ? hold_start : steps[index];
	}

	const HoldStep &HoldNote::operator[](const int index) const
	{
		if (index < -1 || index >= (int)steps.size())
		{
			throw std::out_of_range("Index out of range in HoldNote[]");
		}
		return index == -1 ? hold_start : steps[index];
	}

	int HoldNote::getHoldStepIndex(const int stepID) const
	{
		for (int index = 0; index < steps.size(); ++index)
		{
			if (steps[index].ID == stepID)
			{
				return index;
			}
		}

		return -1;
	}

	void HoldNote::sortHoldSteps(const Score &score)
	{
		std::erase_if(steps, [&score](const HoldStep& step) {
			return score.notes.find(step.ID) == score.notes.end();
		});
		std::ranges::stable_sort(steps, [&score](const HoldStep &s1, const HoldStep &s2)
		{
			const auto it1 = score.notes.find(s1.ID);
			const auto it2 = score.notes.find(s2.ID);
			if (it1 == score.notes.end() || it2 == score.notes.end()) return false;
			const Note &n1 = it1->second;
			const Note &n2 = it2->second;
			return n1.tick == n2.tick ? n1.lane < n2.lane : n1.tick < n2.tick;
		});
	}

	Note::Note(NoteType _type)
		: tick{0}
		, lane{0}
		, width{1}
		, ID{-1}
	{
		setType(_type);
	}

	Note::Note(NoteType _type, int _tick, float _lane, int _id, float _width)
		: tick{_tick}
		, lane{_lane}
		, ID{_id}
		, width{_width}
	{
		setType(_type);
	}

	Note::Note()
		: tick{0}
		, lane{0}
		, width{1}
		, ID{-1}
	{
		setType(NoteType::Tap);
	}

	NoteType Note::getType() const
	{
		return note_type;
	}

	void Note::setType(const NoteType nt)
	{
		note_type = nt;

		flick = note_type == NoteType::FlickDown ? FlickType::Down :
			note_type == NoteType::FlickUp ? FlickType::Up :
			note_type == NoteType::FlickRight ? FlickType::Right :
			note_type == NoteType::FlickLeft ? FlickType::Left :
			FlickType::None;

		if (note_type == NoteType::HoldStart || note_type == NoteType::HoldEnd)
		{
			if (step_type == HoldStepType::Skip)
			{
				step_type = HoldStepType::Normal;
			}
		}

		if (isFlick())
		{
			if (step_type == HoldStepType::Hidden)
			{
				step_type = HoldStepType::Normal;
			}
		}
	}

	HoldStepType Note::getStepType() const
	{
		return step_type;
	}

	void Note::setStepType(const HoldStepType hst)
	{
		step_type = hst;
	}

	std::string_view Note::getTypeName4Aurora() const
	{
		return isFlick() ? "FlickNote" :
			note_type == NoteType::Tap ? "TapNote" :
			note_type == NoteType::HoldStart ? "HoldStartNote" : "HoldTickNote";
	}

	uint8_t Note::getFlickDirectionID() const
	{
		return note_type == NoteType::FlickDown ? 3 :
			note_type == NoteType::FlickUp ? 2 :
			note_type == NoteType::FlickRight ? 1 :
			note_type == NoteType::FlickLeft ? 0 : -1;
	}

	bool Note::isHold(const std::unordered_map<int, HoldNote> &holdNotes) const
	{
		return isHoldStart(holdNotes) ||
			note_type == NoteType::HoldMid ||
			note_type == NoteType::HoldEnd ||
			(isFlick() && parentID != -1);
	}

	bool Note::isFlick() const
	{
		return note_type == NoteType::FlickLeft ||
			note_type == NoteType::FlickRight ||
			note_type == NoteType::FlickUp ||
			note_type == NoteType::FlickDown
			;
	}

	bool Note::isSimlineTarget(const std::unordered_map<int, HoldNote> &holdNotes) const
	{
		if (step_type == HoldStepType::Hidden)
		{
			return false;
		}
		if (isFlick())
		{
			return true;
		}
		return !isHoldMid(holdNotes) &&
			!isHoldEnd(holdNotes);
	}

	bool Note::isSimlineDefault(const std::unordered_map<int, HoldNote> &holdNotes) const
	{
		return isSimlineTarget(holdNotes);
	}

	bool Note::hasEase() const
	{
		return note_type == NoteType::HoldStart ||
			note_type == NoteType::HoldMid;
	}

	bool Note::isHoldStart(const std::unordered_map<int, HoldNote> &holdNotes) const
	{
		return parentID != -1 ? false : holdNotes.contains(ID);
	}

	bool Note::isHoldEnd(const std::unordered_map<int, HoldNote> &holdNotes) const
	{
		if (note_type == NoteType::HoldEnd)
		{
			return true;
		}

		if (parentID == -1)
		{
			return false;
		}

		const auto &holdNote = holdNotes.find(parentID);
		if (holdNote == holdNotes.cend())
		{
			// This should never happen
			return false;
		}

		return holdNote->second.hold_end.ID == ID;
	}

	bool Note::isHoldMid(const std::unordered_map<int, HoldNote> &holdNotes) const
	{
		if (note_type == NoteType::HoldMid)
		{
			return true;
		}

		if (parentID == -1)
		{
			return false;
		}

		const auto &holdNote = holdNotes.find(parentID);
		if (holdNote == holdNotes.cend())
		{
			// This should never happen
			return false;
		}

		return std::ranges::find(std::as_const(holdNote->second.steps), ID, &HoldStep::ID) != holdNote->second.steps.cend();
	}

	void Note::setHoldType(std::unordered_map<int, HoldNote> &holdNotes, const HoldStepType holdType)
	{
		if (parentID == -1 && // Includes taps, standalone flicks and hold starts
			!isHoldStart(holdNotes) ||
			(isFlick() && holdType == HoldStepType::Hidden))
		{
			// Only hold elements are to be handled
			return;
		}
		auto holdNote = holdNotes.find(isHoldStart(holdNotes) ? ID : parentID);
		if (holdNote == holdNotes.end())
		{
			// This should never happen
			return;
		}

		if (ID == holdNote->second.hold_start.ID)
		{
			HoldStepType actualType = (holdType == HoldStepType::Skip) ? HoldStepType::Normal : holdType;
			holdNote->second.hold_start.step_type = actualType;
			setStepType(actualType);
			return;
		}

		if (ID == holdNote->second.hold_end.ID)
		{
			HoldStepType actualType = (holdType == HoldStepType::Skip) ? HoldStepType::Normal : holdType;
			holdNote->second.hold_end.step_type = actualType;
			setStepType(actualType);
			return;
		}

		auto holdStep = std::find_if(holdNote->second.steps.begin(), holdNote->second.steps.end(), [this](const auto &step)
		{
			return step.ID == ID;
		});
		if (holdStep == holdNote->second.steps.end())
		{
			// This should never happen
			return;
		}

		holdStep->step_type = holdType;
	}

	void Note::flip()
	{
		if (note_type == NoteType::FlickLeft)
		{
			setType(NoteType::FlickRight);
		}
		else if (note_type == NoteType::FlickRight)
		{
			setType(NoteType::FlickLeft);
		}
	}

	std::string_view Note::getSE(const Score &score) const
	{
		// Muted notes are always silent
		if (customSoundEffect == CustomSoundEffect::Mute)
			return SE_NONE;

		if (isFlick())
		{
			if (customSoundEffect == CustomSoundEffect::Alt2) return SE_FLICK2;
			if (customSoundEffect == CustomSoundEffect::Alt3) return SE_FLICK3;
			if (customSoundEffect == CustomSoundEffect::Alt4) return SE_FLICK4;
			return SE_FLICK;
		}

		if (step_type == HoldStepType::Hidden)
		{
			return SE_NONE;
		}

		if (note_type == NoteType::HoldMid ||
			note_type == NoteType::HoldEnd)
		{
			if (customSoundEffect == CustomSoundEffect::Alt2) return SE_TICK2;
			if (customSoundEffect == CustomSoundEffect::Alt3) return SE_TICK3;
			if (customSoundEffect == CustomSoundEffect::Alt4) return SE_TICK4;
			return SE_TICK;
		}

		// Tap / HoldStart
		if (customSoundEffect == CustomSoundEffect::Alt2) return SE_PERFECT2;
		if (customSoundEffect == CustomSoundEffect::Alt3) return SE_PERFECT3;
		if (customSoundEffect == CustomSoundEffect::Alt4) return SE_PERFECT4;
		return SE_PERFECT;
	}

	const Texture &Note::getNoteTexture() const
	{
		const auto textureName = step_type == HoldStepType::Hidden ? "timeline_hold_step_hidden"sv :
			                     note_type == NoteType::FlickLeft ? "timeline_flick_left"sv :
								 note_type == NoteType::FlickRight ? "timeline_flick_right"sv :
								 note_type == NoteType::FlickUp ? "timeline_flick_up"sv :
								 note_type == NoteType::FlickDown ? "timeline_flick_down"sv :
								 note_type == NoteType::HoldStart ? "timeline_hold_start"sv :
								 note_type == NoteType::HoldMid ? "timeline_hold_step_normal"sv :
								 note_type == NoteType::HoldEnd ? "timeline_hold_step_normal"sv :
								 "timeline_tap"sv
		;

		const auto noteTexture = std::ranges::find(std::as_const(ResourceManager::app_textures), textureName, &Texture::getName);

		return *noteTexture;
	}

	std::pair<const std::optional<const std::reference_wrapper<const Note>>, const std::optional<const std::reference_wrapper<const Note>>>
	Note::getNonSkippedHoldStepNeighbours(const HoldNote &holdNote, const std::unordered_map<int, Note> &notes) const
	{
		const auto holdMidIndex = holdNote.getHoldStepIndex(ID);
		if (holdMidIndex == -1)
		{
			return std::make_pair(std::nullopt, std::nullopt);
		}

		// The neighbours are sought by taking advantage of the fact that the hold steps are always sorted ascendingly by tick
		auto holdNoteBelow = holdNote.hold_start;
		for (int i = holdMidIndex - 1; i >= 0; i--)
		{
			if (holdNote.steps[i].step_type != HoldStepType::Skip)
			{
				holdNoteBelow = holdNote.steps[i];
				break;
			}
		}

		auto holdNoteAbove = holdNote.hold_end;
		for (size_t i = holdMidIndex + 1; i < holdNote.steps.size(); i++)
		{
			if (holdNote.steps[i].step_type != HoldStepType::Skip)
			{
				holdNoteAbove = holdNote.steps[i];
				break;
			}
		}

		auto belowIt = notes.find(holdNoteBelow.ID);
		auto aboveIt = notes.find(holdNoteAbove.ID);
		if (belowIt == notes.end() || aboveIt == notes.end())
		{
			return std::make_pair(std::nullopt, std::nullopt);
		}

		return std::make_pair(std::make_optional(std::cref(belowIt->second)), std::make_optional(std::cref(aboveIt->second)));
	}

	std::pair<const std::optional<const std::reference_wrapper<const Note>>, const std::optional<const std::reference_wrapper<const Note>>>
	Note::getNonSkippedHoldStepNeighbours(const Score &score) const
	{
		auto holdIt = score.holdNotes.find(parentID);
		if (holdIt == score.holdNotes.end())
		{
			return std::make_pair(std::nullopt, std::nullopt);
		}

		return getNonSkippedHoldStepNeighbours(holdIt->second, score.notes);
	}
}
