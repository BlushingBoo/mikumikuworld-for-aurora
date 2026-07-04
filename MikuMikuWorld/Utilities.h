#pragma once

#include <string>
#include <type_traits>
#include <vector>

#include "ImGui/imgui.h"

// Macro to allow usage of flags operators with types enums
#define DECLARE_ENUM_FLAG_OPERATORS(EnumType)                                                      \
	inline constexpr EnumType operator|(EnumType lhs, EnumType rhs)                                \
	{                                                                                              \
		return static_cast<EnumType>(static_cast<std::underlying_type_t<EnumType>>(lhs) |          \
		                             static_cast<std::underlying_type_t<EnumType>>(rhs));          \
	}                                                                                              \
	inline constexpr EnumType operator&(EnumType lhs, EnumType rhs)                                \
	{                                                                                              \
		return static_cast<EnumType>(static_cast<std::underlying_type_t<EnumType>>(lhs) &          \
		                             static_cast<std::underlying_type_t<EnumType>>(rhs));          \
	}                                                                                              \
	inline constexpr EnumType operator^(EnumType lhs, EnumType rhs)                                \
	{                                                                                              \
		return static_cast<EnumType>(static_cast<std::underlying_type_t<EnumType>>(lhs) ^          \
		                             static_cast<std::underlying_type_t<EnumType>>(rhs));          \
	}                                                                                              \
	inline constexpr EnumType operator~(EnumType value)                                            \
	{                                                                                              \
		return static_cast<EnumType>(~static_cast<std::underlying_type_t<EnumType>>(value));       \
	}                                                                                              \
	inline constexpr EnumType& operator|=(EnumType& lhs, EnumType rhs)                             \
	{                                                                                              \
		lhs = lhs | rhs;                                                                           \
		return lhs;                                                                                \
	}                                                                                              \
	inline constexpr EnumType& operator&=(EnumType& lhs, EnumType rhs)                             \
	{                                                                                              \
		lhs = lhs & rhs;                                                                           \
		return lhs;                                                                                \
	}                                                                                              \
	inline constexpr EnumType& operator^=(EnumType& lhs, EnumType rhs)                             \
	{                                                                                              \
		lhs = lhs ^ rhs;                                                                           \
		return lhs;                                                                                \
	}

namespace MikuMikuWorld
{
	class Utilities
	{
	  public:
		static std::string getCurrentDateTime();
		static std::string getSystemLocale();
		static std::string getDivisionString(const int div);
		static std::vector<std::string> splitString(const std::string& base, const char delimiter);
		static float centerImGuiItem(const float width);
		static void ImGuiCenteredText(const std::string& str);
		static void ImGuiCenteredText(const char * const str);

		/// @brief Test floating point numbers equality
		/// @brief It first checks equality within the absolute tolerance to handle numbers very close to 0.
		/// @brief If that fails it tests equality within the relative tolerance to handle every other situation.
		/// @param left The left operand
		/// @param right The right operand
		/// @param absoluteTolerance The absolute tolerence for which we consider the 2 operands equal
		/// @param relativeTolerance The relative tolerence for which we consider the 2 operands equal
		/// @return True if the 2 operands are equal within the given tolerances
		static bool fp_eq(const double left, const double right, const double absoluteTolerance = 1e-12, const double relativeTolerance = 1e-8);
	};

	enum class ResultStatus
	{
		Success,
		Warning,
		Error
	};

	class Result
	{
		ResultStatus status;
		std::string message;

	  public:
		Result(const ResultStatus _status, const std::string _msg = "") : status{ _status }, message{ _msg }
		{
		}

		ResultStatus getStatus() const;
		std::string getMessage() const;
		bool isOk() const;

		static Result Ok();
	};

	constexpr static const char * const boolToString(const bool value)
	{
		return value ? "true" : "false"; 
	}

	template <typename ArrayType> 
	static size_t arrayLength(const ArrayType& arr)
	{
		static_assert(std::is_array_v<ArrayType>);
		return (sizeof(arr) / sizeof(arr[0]));
	}

	template <typename Array>
	static inline bool isArrayIndexInBounds(const size_t index, const Array& arr)
	{
		return index >= 0 && index < arrayLength(arr);
	}

	template <typename T>
	static inline bool isArrayIndexInBounds(const size_t index, const std::vector<T>& arr)
	{
		return index >= 0 && index < arr.size();
	}

	template <typename Type>
	static size_t findArrayItem(const Type& item, const Type array[], const size_t length)
	{
		for (int i = 0; i < length; i++)
		{
			if (array[i] == item)
				return i;
		}

		return -1;
	}

	static size_t findArrayItem(const char * const item, const char * const array[], const size_t length)
	{
		for (int i = 0; i < length; i++)
		{
			if (!strcmp(item, array[i]))
			{
				return i;
			}
		}

		return -1;
	}

	void drawShadedText(ImDrawList* const drawList, const ImVec2 textPos, const float fontSize, const ImU32 fontColor, const char * const text);
}
