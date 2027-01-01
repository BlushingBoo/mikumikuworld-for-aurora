#pragma once

#include <vector>

#include "ImGui/imgui.h"

#include "IO.h"
#include "Localization.h"
#include "NoteTypes.h"

using namespace std::literals::string_literals;

static const auto APP_NAME = "MikuMikuWorld for Aurora"s;

#define IMGUI_TITLE(icon, title) IO::formatString("%s %s###%s", icon, getString(title), title).c_str()
#define MODAL_TITLE(title)       IO::formatString("%s - %s###%s", APP_NAME.c_str(), getString(title), title).c_str()

namespace MikuMikuWorld
{
	static constexpr const auto windowUntitled = "Untitled";

	static constexpr auto primaryLineThickness = .25f;
	static constexpr auto secondaryLineThickness = .15f;
	static constexpr auto tertiaryLineThickness = .1f;
	static constexpr auto toolTipDelay = .5f;

	static constexpr ImGuiWindowFlags ImGuiWindowFlags_Static = ImGuiWindowFlags_NoCollapse;
	static constexpr ImGuiWindowFlags ImGuiWindowFlags_Toolbar = ImGuiWindowFlags_NoCollapse |
																 ImGuiWindowFlags_NoDocking |
																 ImGuiWindowFlags_NoMove |
																 ImGuiWindowFlags_NoResize | 
																 ImGuiWindowFlags_NoScrollbar |
																 ImGuiWindowFlags_NoScrollWithMouse | 
																 ImGuiWindowFlags_NoTitleBar;

	enum class ColorDisplay : uint8_t
	{
		RGB,
		HSV,
		HEX
	};

	enum class BaseTheme : uint8_t
	{
		DARK,
		LIGHT,
		BASE_THEME_MAX
	};

	static constexpr const char* colorDisplayStr[]{ "RGB", "HSV", "Hex" };

	static constexpr const char* baseThemes[]{ "theme_dark", "theme_light" };

	/// @brief Application-specific graphical controls
	class UI
	{
	  private:
		static char idStr[256];
		static const ImVec2 _btnNormal;
		static const ImVec2 _btnSmall;
		static const ImVec2 _toolbarBtnSize;
		static const ImVec2 _toolbarBtnImgSize;

	  public:
		static ImVec2 btnNormal;
		static ImVec2 btnSmall;
		static ImVec2 toolbarBtnSize;
		static ImVec2 toolbarBtnImgSize;
		static std::vector<ImVec4> accentColors;

		static bool transparentButton(const char* txt,
									  ImVec2 size = btnNormal,
									  bool repeat = false,
		                              bool enabled = true);
		static bool transparentButton2(const char* txt, 
									   ImVec2 pos, 
									   ImVec2 size);
		static bool coloredButton(const char* txt, 
								  ImVec2 pos, 
								  ImVec2 size, 
								  ImU32 col,
		                          bool enabled = true);
		static bool isAnyPopupOpen();

		/// @brief Put the current window right above the panels, the toolbar and the menu bar
		static void keepAbovePanels();

		/// @brief Defines a table with 2 columns
		/// @param label To be specified when multiple "property columns" are present at the same ImGUI stack level.
		///				 Otherwise a visual error message is displayed that the same ID is used by multiple controls
		///				 (because when no ID is specified all controls are assigned the ID of the parent control).
		/// @note TODO: Migrate to the new table API
		static void beginPropertyColumns(const char * const label = nullptr);

		/// @brief Defines a table with 1 column
		/// @note TODO: Migrate to the new table API
		static void endPropertyColumns();

		static void propertyLabel(const char* label);
		static bool addIntProperty(const char* label, 
								   int& val, 
								   int lowerBound = 0,
		                           int higherBound = 0);
		static bool addIntProperty(const char * const label,
								   int& val, 
								   const char * const format,
								   const int lowerBound = 0,
								   const int higherBound = 0);
		static bool addFloatProperty(const char * const label, 
									 float& val, 
									 const char * const format,
									 const float lowerBound = 0.f,
									 const float higherBound = 0.f,
									 const float step = 1.f,
									 const float step_fast = 10.f);
		static bool addDoubleProperty(const char* label, 
									  double& val,
									  const char* format,
		                              double lowerBound = 0., 
									  double higherBound = 0.);
		static void addStringProperty(const char* label, 
									  std::string& val);
		static void addSliderProperty(const char* label, 
									  int& val, 
									  int min, 
									  int max,
		                              const char* format);
		static void addSliderProperty(const char* label, 
									  float& val, 
									  float min, 
									  float max,
		                              const char* format);
		static void addDragFloatProperty(const char* label, 
										 float& val, 
										 const char* format);
		static void addPercentSliderProperty(const char* label, 
											 float& val);
		static bool addFractionProperty(const char* label, 
										int& numerator, 
										int& denominator);
		static bool addCheckboxProperty(const char* label,
										bool& val);
		static int addFileProperty(const char * const label, 
								   std::string &val);
		static void addMultilineString(const char* label, 
									   std::string& val);
		static void tooltip(const char* label);
		static const char* labelID(const char* label);
		static bool divisionSelect(const char* label, 
								   int& value, 
								   const int* items, 
								   size_t count);
		static bool inlineSelect(const char* label, 
								 int& value, 
								 const char* const* items,
		                         size_t count);
		static bool zoomControl(const char* label, 
								float& value, 
								float min, 
								float max, 
								float width);
		static bool timeSignatureSelect(int& numerator, 
										int& denominator);
		static bool toolbarButton(const char* icon, 
								  const char* label, 
								  const char* shortcut,
		                          bool enabled = true, 
								  bool selected = false);
		static bool toolbarImageButton(const char* img, 
									   const char* label, 
									   const char* shortcut,
		                               bool enabled = true,
									   bool selected = false);
		static void toolbarSeparator();
		static void beginNextItemDisabled();
		static void endNextItemDisabled();

		static void setWindowTitle(std::string title);
		static void updateBtnSizesDpiScaling(float scale);

		template <typename T> 
		static void addReadOnlyProperty(const char* label, T val)
		{
			propertyLabel(label);
			ImGui::Text(std::to_string(val).c_str());
			ImGui::NextColumn();
		}

		static void addReadOnlyProperty(const char* label, const char* val);

		inline static void addReadOnlyProperty(const char* label, const std::string& val)
		{
			addReadOnlyProperty(label, val.c_str());
		}

		/// @brief Drop down selector
		/// @tparam T The drop down elements type
		/// @param label The drop down label
		/// @param value The selected value
		/// @param items The drop down elements
		/// @param count The drop down element count
		/// @return Whether the selection changed or not
		/// @note For use with sequential enums only
		template <typename T>
		static bool addSelectProperty(const char* label,
									  T& value, 
									  const char* const* items,
		                              int count)
		{
			propertyLabel(label);

			bool edited = false;

			std::string curr = getString(items[(int)value]);
			if (!curr.size())
				curr = items[(int)value];
			if (ImGui::BeginCombo(labelID(label), curr.c_str()))
			{
				for (int i = 0; i < count; ++i)
				{
					const bool selected = (int)value == i;
					std::string str = getString(items[i]);
					if (!str.size())
						str = items[i];

					if (ImGui::Selectable(str.c_str(), selected))
					{
						value = (T)i;
						edited = true;
					}
				}

				ImGui::EndCombo();
			}

			ImGui::NextColumn();

			return edited;
		}

		// we don't want FlickType::None to appear in the selection
		template <>
		static bool addSelectProperty<FlickType>(const char* label,
												 FlickType& value,
		                                         const char* const* items, 
												 int count)
		{
			propertyLabel(label);

			bool edited = false;

			std::string curr = getString(items[(int)value]);
			if (!curr.size())
				curr = items[(int)value];
			if (ImGui::BeginCombo(labelID(label), curr.c_str()))
			{
				for (int i = (int)FlickType::Up; i < count; ++i)
				{
					const bool selected = (int)value == i;
					std::string str = getString(items[i]);
					if (!str.size())
						str = items[i];

					if (ImGui::Selectable(str.c_str(), selected))
					{

						value = (FlickType)i;
						edited = true;
					}
				}

				ImGui::EndCombo();
			}

			ImGui::NextColumn();

			return edited;
		}

		static bool addFlickSelectPropertyWithNone(const char* label, 
												   FlickType& value,
		                                           const char* const* items, 
												   int count);
	};
}
