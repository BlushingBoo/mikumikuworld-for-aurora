#include "ImGui/imgui.h"
#include "ImGui/imgui_internal.h"

#include "InputBinding.h"
#include "IO.h"

using IO::trim, IO::split;

struct ImGuiKeyInfo
{
	ImGuiKey key;
	const char* name;
	const char* displayName;
};

static char keyInfoNameBuffer[128]{};

static constexpr ImGuiKeyInfo imguiKeysTable[] = {
	{ ImGuiKey_Tab, "Tab", "Tab" },
	{ ImGuiKey_LeftArrow, "LeftArrow", "Left" },
	{ ImGuiKey_RightArrow, "RightArrow", "Right" },
	{ ImGuiKey_UpArrow, "UpArrow", "Up" },
	{ ImGuiKey_DownArrow, "DownArrow", "Down" },
	{ ImGuiKey_PageUp, "PageUp", "Page Up" },
	{ ImGuiKey_PageDown, "PageDown", "Page Down" },
	{ ImGuiKey_Home, "Home", "Home" },
	{ ImGuiKey_End, "End", "End" },
	{ ImGuiKey_Insert, "Insert", "Insert" },
	{ ImGuiKey_Delete, "Delete", "Delete" },
	{ ImGuiKey_Backspace, "Backspace", "Backspace" },
	{ ImGuiKey_Space, "Space", "Space" },
	{ ImGuiKey_Enter, "Enter", "Enter" },
	{ ImGuiKey_Escape, "Escape", "Escape" },
	{ ImGuiKey_LeftCtrl, "LeftCtrl", "Left Ctrl" },
	{ ImGuiKey_LeftShift, "LeftShift", "Left Shift" },
	{ ImGuiKey_LeftAlt, "LeftAlt", "Left Alt" },
	{ ImGuiKey_LeftSuper, "LeftSuper", "Left Super" },
	{ ImGuiKey_RightCtrl, "RightCtrl", "Right Ctrl" },
	{ ImGuiKey_RightShift, "RightShift", "Right Shift" },
	{ ImGuiKey_RightAlt, "RightAlt", "Right Alt" },
	{ ImGuiKey_RightSuper, "RightSuper", "Right Super" },
	{ ImGuiKey_Menu, "Menu", "Menu" },
	{ ImGuiKey_0, "0", "0" },
	{ ImGuiKey_1, "1", "1" },
	{ ImGuiKey_2, "2", "2" },
	{ ImGuiKey_3, "3", "3" },
	{ ImGuiKey_4, "4", "4" },
	{ ImGuiKey_5, "5", "5" },
	{ ImGuiKey_6, "6", "6" },
	{ ImGuiKey_7, "7", "7" },
	{ ImGuiKey_8, "8", "8" },
	{ ImGuiKey_9, "9", "9" },
	{ ImGuiKey_A, "A", "A" },
	{ ImGuiKey_B, "B", "B" },
	{ ImGuiKey_C, "C", "C" },
	{ ImGuiKey_D, "D", "D" },
	{ ImGuiKey_E, "E", "E" },
	{ ImGuiKey_F, "F", "F" },
	{ ImGuiKey_G, "G", "G" },
	{ ImGuiKey_H, "H", "H" },
	{ ImGuiKey_I, "I", "I" },
	{ ImGuiKey_J, "J", "J" },
	{ ImGuiKey_K, "K", "K" },
	{ ImGuiKey_L, "L", "L" },
	{ ImGuiKey_M, "M", "M" },
	{ ImGuiKey_N, "N", "N" },
	{ ImGuiKey_O, "O", "O" },
	{ ImGuiKey_P, "P", "P" },
	{ ImGuiKey_Q, "Q", "Q" },
	{ ImGuiKey_R, "R", "R" },
	{ ImGuiKey_S, "S", "S" },
	{ ImGuiKey_T, "T", "T" },
	{ ImGuiKey_U, "U", "U" },
	{ ImGuiKey_V, "V", "V" },
	{ ImGuiKey_W, "W", "W" },
	{ ImGuiKey_X, "X", "X" },
	{ ImGuiKey_Y, "Y", "Y" },
	{ ImGuiKey_Z, "Z", "Z" },
	{ ImGuiKey_F1, "F1", "F1" },
	{ ImGuiKey_F2, "F2", "F2" },
	{ ImGuiKey_F3, "F3", "F3" },
	{ ImGuiKey_F4, "F4", "F4" },
	{ ImGuiKey_F5, "F5", "F5" },
	{ ImGuiKey_F6, "F6", "F6" },
	{ ImGuiKey_F7, "F7", "F7" },
	{ ImGuiKey_F8, "F8", "F8" },
	{ ImGuiKey_F9, "F9", "F9" },
	{ ImGuiKey_F10, "F10", "F10" },
	{ ImGuiKey_F11, "F11", "F11" },
	{ ImGuiKey_F12, "F12", "F12" },
	{ ImGuiKey_F13, "F13", "F13" },
	{ ImGuiKey_F14, "F14", "F14" },
	{ ImGuiKey_F15, "F15", "F15" },
	{ ImGuiKey_F16, "F16", "F16" },
	{ ImGuiKey_F17, "F17", "F17" },
	{ ImGuiKey_F18, "F18", "F18" },
	{ ImGuiKey_F19, "F19", "F19" },
	{ ImGuiKey_F20, "F20", "F20" },
	{ ImGuiKey_F21, "F21", "F21" },
	{ ImGuiKey_F22, "F22", "F22" },
	{ ImGuiKey_F23, "F23", "F23" },
	{ ImGuiKey_F24, "F24", "F24" },
	{ ImGuiKey_Apostrophe, "Apostrophe", "'" },   // '
	{ ImGuiKey_Comma, "Comma", "," },             // ,
	{ ImGuiKey_Minus, "Minus", "-" },             // -
	{ ImGuiKey_Period, "Period", "." },           // .
	{ ImGuiKey_Slash, "Slash", "/" },             // /
	{ ImGuiKey_Semicolon, "Semicolon", ";" },     // ;
	{ ImGuiKey_Equal, "Equal", "=" },             // =
	{ ImGuiKey_LeftBracket, "LeftBracket", "[" }, // [
	{ ImGuiKey_Backslash, "Backslash", "\\" },    // \ (this text inhibits multiline comment caused by backslash)
	{ ImGuiKey_RightBracket, "RightBracket", "]" }, // ]
	{ ImGuiKey_GraveAccent, "GraveAccent", "`" },   // `
	{ ImGuiKey_CapsLock, "CapsLock", "Caps Lock" },
	{ ImGuiKey_ScrollLock, "ScrollLock", "Scroll Lock" },
	{ ImGuiKey_NumLock, "NumLock", "Num Lock" },
	{ ImGuiKey_PrintScreen, "PrintScreen", "Print Screen" },
	{ ImGuiKey_Pause, "Pause", "Pause" },
	{ ImGuiKey_Keypad0, "Keypad0", "Keypad 0" },
	{ ImGuiKey_Keypad1, "Keypad1", "Keypad 1" },
	{ ImGuiKey_Keypad2, "Keypad2", "Keypad 2" },
	{ ImGuiKey_Keypad3, "Keypad3", "Keypad 3" },
	{ ImGuiKey_Keypad4, "Keypad4", "Keypad 4" },
	{ ImGuiKey_Keypad5, "Keypad5", "Keypad 5" },
	{ ImGuiKey_Keypad6, "Keypad6", "Keypad 6" },
	{ ImGuiKey_Keypad7, "Keypad7", "Keypad 7" },
	{ ImGuiKey_Keypad8, "Keypad8", "Keypad 8" },
	{ ImGuiKey_Keypad9, "Keypad9", "Keypad 9" },
	{ ImGuiKey_KeypadDecimal, "KeypadDecimal", "Keypad Decimal" },
	{ ImGuiKey_KeypadDivide, "KeypadDivide", "Keypad Divide" },
	{ ImGuiKey_KeypadMultiply, "KeypadMultiply", "Keypad Multiply" },
	{ ImGuiKey_KeypadSubtract, "KeypadSubtract", "Keypad Subtract" },
	{ ImGuiKey_KeypadAdd, "KeypadAdd", "Keypad Add" },
	{ ImGuiKey_KeypadEnter, "KeypadEnter", "Keypad Enter" },
	{ ImGuiKey_KeypadEqual, "KeypadEqual", "Keypad Equal" },
	{ ImGuiMod_Ctrl, "Ctrl", "Ctrl" },
	{ ImGuiMod_Shift, "Shift", "Shift" },
	{ ImGuiMod_Alt, "Alt", "Alt" },
	{ ImGuiMod_Super, "Super", "Super" }
};

static constexpr auto CTRL_KEY_INDEX = std::distance(imguiKeysTable, std::find_if(std::begin(imguiKeysTable),
																	 std::end(imguiKeysTable),
																	 [](const auto &elem)
{
	return elem.key == ImGuiMod_Ctrl;
}));

static constexpr auto SHIFT_KEY_INDEX = std::distance(imguiKeysTable, std::find_if(std::begin(imguiKeysTable),
																	 std::end(imguiKeysTable),
																	 [](const auto &elem)
{
	return elem.key == ImGuiMod_Shift;
}));

static constexpr auto ALT_KEY_INDEX = std::distance(imguiKeysTable, std::find_if(std::begin(imguiKeysTable),
																	 std::end(imguiKeysTable),
																	 [](const auto &elem)
{
	return elem.key == ImGuiMod_Alt;
}));

static constexpr auto SUPER_KEY_INDEX = std::distance(imguiKeysTable, std::find_if(std::begin(imguiKeysTable),
																	 std::end(imguiKeysTable),
																	 [](const auto &elem)
{
	return elem.key == ImGuiMod_Super;
}));

static constexpr auto KEYS_TABLE_SIZE = sizeof(imguiKeysTable) / sizeof(imguiKeysTable[0]);

static constexpr std::array modIndices = {CTRL_KEY_INDEX, SHIFT_KEY_INDEX, ALT_KEY_INDEX, SUPER_KEY_INDEX};

static constexpr ImGuiKeyInfo GetImGuiKeyInfo(ImGuiKey key)
{
	if (key == ImGuiKey_None)
		return { key, "None", "" };
	else if (key == ImGuiMod_Ctrl) // not very elegant but will do for now
		return imguiKeysTable[CTRL_KEY_INDEX];
	else if (key == ImGuiMod_Shift)
		return imguiKeysTable[SHIFT_KEY_INDEX];
	else if (key == ImGuiMod_Alt)
		return imguiKeysTable[ALT_KEY_INDEX];
	else if (key == ImGuiMod_Super)
		return imguiKeysTable[SUPER_KEY_INDEX];
	else if (key < ImGuiKey_NamedKey_BEGIN || 
			 key > ImGuiMod_Super ||
	         (key > ImGuiKey_KeypadEqual && key < ImGuiMod_Ctrl))
		return { key, "Unknown", "Unknown" };

	const auto keyIndex = key - ImGuiKey_NamedKey_BEGIN;
	return keyIndex >= 0 && keyIndex < KEYS_TABLE_SIZE ? imguiKeysTable[keyIndex] : ImGuiKeyInfo{ key, "Unknown", "Unknown" };
}

const char* ToShortcutString(const MultiInputBinding& binding)
{
	for (int i = 0; i < binding.count; ++i)
		if (binding.bindings[i].keyCode != ImGuiKey_None)
			return ToShortcutString(binding.bindings[i]);

	return GetImGuiKeyInfo(ImGuiKey_None).displayName;
}

const char* ToShortcutString(const InputBinding& binding)
{
	return ToShortcutString((ImGuiKey)binding.keyCode, (ImGuiKeyChord)binding.keyModifiers);
}

const char* ToShortcutString(ImGuiKey key, ImGuiKeyChord mods)
{
	strcpy(keyInfoNameBuffer, "\0"); // start from the beginning of the buffer
	if (mods & ImGuiMod_Ctrl)
	{
		strcat(keyInfoNameBuffer, GetImGuiKeyInfo(ImGuiMod_Ctrl).displayName);
		strcat(keyInfoNameBuffer, " + ");
	}
	if (mods & ImGuiMod_Shift)
	{
		strcat(keyInfoNameBuffer, GetImGuiKeyInfo(ImGuiMod_Shift).displayName);
		strcat(keyInfoNameBuffer, " + ");
	}
	if (mods & ImGuiMod_Alt)
	{
		strcat(keyInfoNameBuffer, GetImGuiKeyInfo(ImGuiMod_Alt).displayName);
		strcat(keyInfoNameBuffer, " + ");
	};

	strcat(keyInfoNameBuffer, GetImGuiKeyInfo(key).displayName);
	return keyInfoNameBuffer;
}

const char* ToShortcutString(ImGuiKey key) 
{
	return GetImGuiKeyInfo(key).displayName; 
}

std::string ToSerializedString(const InputBinding& binding)
{
	std::string string{};
	if (binding.keyModifiers & ImGuiMod_Ctrl)
		string.append(GetImGuiKeyInfo(ImGuiMod_Ctrl).name).append(" + ");
	if (binding.keyModifiers & ImGuiMod_Shift)
		string.append(GetImGuiKeyInfo(ImGuiMod_Shift).name).append(" + ");
	if (binding.keyModifiers & ImGuiMod_Alt)
		string.append(GetImGuiKeyInfo(ImGuiMod_Alt).name).append(" + ");

	return string.append(GetImGuiKeyInfo((ImGuiKey)binding.keyCode).name);
}

std::string ToFullShortcutsString(const MultiInputBinding& binding)
{
	if (!binding.count)
		return "None";

	std::string shortcuts{};
	for (int i = 0; i < binding.count; ++i)
	{
		const ImGuiKeyInfo keyInfo = GetImGuiKeyInfo((ImGuiKey)binding.bindings.at(i).keyCode);
		if (strcmp(keyInfo.name, "None"))
			shortcuts.append(ToShortcutString(binding.bindings[i]));

		if (i < binding.count - 1)
			shortcuts.append(", ");
	}

	return shortcuts;
}

InputBinding FromSerializedString(const std::string string)
{
	std::vector<std::string> keys = split(trim(string), "+");

	InputBinding binding{ ImGuiKey_None, ImGuiMod_None };

	// case insensitive comparison
	constexpr auto stringCompare = [](const char a, const char b) 
	{
		return std::tolower(a) == std::tolower(b); 
	};

	for (auto& key : keys)
	{
		// get rid of possible space before/after key name
		key = trim(key);

		// look for a matching key modifier
		int modifiers = 0;
		for (const auto index : modIndices)
		{
			const ImGuiKeyInfo& infoKey = imguiKeysTable[index];
			std::string keyName{ infoKey.name };
			if (std::equal(key.begin(), key.end(), keyName.begin(), keyName.end(), stringCompare))
			{
				// The key code is identical to the modifier key code
				modifiers |= infoKey.key;
				break;
			}
		}

		binding.keyModifiers |= modifiers;

		// determined that this key is a modifier; no need to look at normal keys
		if (modifiers)
		{
			continue;
		}

		for (uint16_t imKey = ImGuiKey_NamedKey_BEGIN; imKey <= ImGuiKey_NamedKey_END; ++imKey)
		{
			const ImGuiKeyInfo infoKey = GetImGuiKeyInfo((ImGuiKey)imKey);
			if (infoKey.name == nullptr)
				continue;

			const std::string infoKeyName{ infoKey.name };
			if (std::equal(key.begin(), key.end(), infoKeyName.begin(), infoKeyName.end(), stringCompare))
			{
				binding.keyCode = infoKey.key;
				break;
			}
		}
	}

	return binding;
}

namespace ImGui
{
	bool TestModifiers(const ImGuiKeyChord mods) 
	{
		return ImGui::GetIO().KeyMods == mods; 
	}

	bool IsDown(const InputBinding& binding)
	{
		if (binding.keyCode == ImGuiKey_None)
			return false;
		return ImGui::TestModifiers((ImGuiKeyChord)binding.keyModifiers) &&
		       ImGui::IsKeyDown((ImGuiKey)binding.keyCode);
	}

	bool IsPressed(const InputBinding& binding, bool repeat)
	{
		if (binding.keyCode == ImGuiKey_None)
			return false;
		return ImGui::TestModifiers((ImGuiKeyChord)binding.keyModifiers) &&
		       ImGui::IsKeyPressed((ImGuiKey)binding.keyCode, repeat);
	}

	bool IsAnyDown(const MultiInputBinding& bindings)
	{
		for (int i = 0; i < bindings.count; ++i)
			if (IsDown(bindings.bindings[i]))
				return true;

		return false;
	}

	float GetAnyDownDuration(const MultiInputBinding& bindings)
	{
		float maxDuration = -1.f;
		for (int i = 0; i < bindings.count; ++i)
		{
			if (bindings.bindings[i].keyCode != ImGuiKey_None && IsDown(bindings.bindings[i]))
			{
				ImGuiKey key = (ImGuiKey)bindings.bindings[i].keyCode;
				auto* keyData = ImGui::GetKeyData(key);
				if (keyData)
				{
					float duration = keyData->DownDuration;
					if (duration > maxDuration)
						maxDuration = duration;
				}
			}
		}
		return maxDuration;
	}

	bool IsAnyPressed(const MultiInputBinding& bindings, bool repeat)
	{
		for (int i = 0; i < bindings.count; ++i)
			if (IsPressed(bindings.bindings[i], repeat))
				return true;

		return false;
	}
}

MultiInputBinding::MultiInputBinding(const char *name)
{
	this->name = name;
}

MultiInputBinding::MultiInputBinding(const char *name, const InputBinding binding)
{
	this->name = name;
	if (binding.keyCode != 0)
		bindings[count++] = binding;
}

MultiInputBinding::MultiInputBinding(const char *name, const InputBinding b1, const InputBinding b2)
{
	this->name = name;
	if (b1.keyCode != 0)
		bindings[count++] = b1;

	if (b2.keyCode != 0)
		bindings[count++] = b2;
}

void MultiInputBinding::moveUp(const int index)
{
	if (index < 1)
		return;

	std::swap(bindings[index - 1], bindings[index]);
}

void MultiInputBinding::moveDown(const int index)
{
	if (index > 2 || count <= index + 1)
		return;

	std::swap(bindings[index + 1], bindings[index]);
}

void MultiInputBinding::addBinding(const InputBinding binding)
{
	if (count == bindings.size())
		return;

	bindings[count++] = binding;
}

void MultiInputBinding::removeAt(const int index)
{
	if (index < 0 || index >= bindings.size())
		return;

	// shift elements to the left
	for (int i = index; i < count - 1; ++i)
		bindings[i] = bindings[i + 1];

	--count;
}
