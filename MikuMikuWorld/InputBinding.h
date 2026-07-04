#pragma once

#include <array>
#include <string>

#include "ImGui/imgui.h"

#include "Utilities.h"

struct InputBinding
{
	int keyCode{};
	int keyModifiers{};

	InputBinding(const ImGuiKey key = ImGuiKey_None, const ImGuiKeyChord mods = ImGuiMod_None)
	    : keyCode{ key }
		, keyModifiers{ mods }
	{
	}

	constexpr bool operator==(const InputBinding& other) const
	{
		return keyModifiers == other.keyModifiers && keyCode == other.keyCode;
	}

	constexpr bool operator!=(const InputBinding& other) const 
	{
		return !(*this == other); 
	}
};

DECLARE_ENUM_FLAG_OPERATORS(ImGuiKey);

struct MultiInputBinding
{
	int count = 0;
	const char* name;
	std::array<InputBinding, 4> bindings;

	MultiInputBinding(const char* name);

	MultiInputBinding(const char* name, const InputBinding binding);

	MultiInputBinding(const char* name, const InputBinding b1, const InputBinding b2);

	void moveUp(const int index);

	void moveDown(const int index);

	void addBinding(const InputBinding binding);

	void removeAt(const int index);
};

const char* ToShortcutString(const MultiInputBinding& binding);
const char* ToShortcutString(const InputBinding& binding);
const char* ToShortcutString(ImGuiKey key, ImGuiKeyChord mods);
const char* ToShortcutString(ImGuiKey key);

std::string ToFullShortcutsString(const MultiInputBinding& binding);
std::string ToSerializedString(const InputBinding& binding);
InputBinding FromSerializedString(const std::string string);

namespace ImGui
{
	bool TestModifiers(const ImGuiKeyChord mods);

	/// @brief Wrapper of the ImGui similar method that also handles modifier keys
	/// @param binding The key binding to test, possibly with modifiers
	/// @return True if the key associated to the function is currently down, false otherwise
	bool IsDown(const InputBinding& binding);

	/// @brief Wrapper of the ImGui similar method that also handles modifier keys
	/// @param binding The key binding to test, possibly with modifiers
	/// @param repeat True, if we want to test for taps, false for continuous press
	/// @return True if the key associated to the function is currently pressed, false otherwise
	bool IsPressed(const InputBinding& binding, bool repeat = false);

	/// @brief Extension to the ImGui similar method that can handle multiple key bindings for the same function
	/// @param binding The bindings to test (MMW specific)
	/// @return True if any of the keys associated to the function is currently down, false otherwise
	bool IsAnyDown(const MultiInputBinding& binding);

	/// @brief Get the maximum down duration of any key associated to the function
	/// @param binding The bindings to test (MMW specific)
	/// @return The down duration in seconds, or -1.f if not down
	float GetAnyDownDuration(const MultiInputBinding& binding);

	/// @brief Extension to the ImGui similar method that can handle multiple key bindings for the same function
	/// @param binding The bindings to test (MMW specific)
	/// @param repeat True, if we want to test for taps, false for continuous press
	/// @return True if any of the keys associated to the function is currently pressed, false otherwise
	bool IsAnyPressed(const MultiInputBinding& binding, bool repeat = false);
}
