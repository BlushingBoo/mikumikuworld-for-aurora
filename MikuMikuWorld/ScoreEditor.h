#include <optional>

#include "Live/LiveWindow.h"
#include "ScoreEditorWindows.h"
#include "ScorePreviewWindow.h"
#include "SonolusImporter.h"
#include "TimingEditorWindow.h"

namespace MikuMikuWorld
{
	class ScoreEditor
	{
		ScoreContext context{};
		EditArgs edit{};
		std::unique_ptr<Renderer> renderer;
		PresetManager presetManager;
		ScoreEditorTimeline timeline{context, renderer};
		ScorePropertiesWindow propertiesWindow{};
		ScoreNotePropertiesWindow notePropertiesWindow{};
		PresetsWindow presetsWindow{};
		OptionsWindow optionsWindow{};
		DebugWindow debugWindow{};
		LayersWindow layersWindow{};
		WaypointsWindow waypointsWindow{};
		SettingsWindow settingsWindow{};
		RecentFileNotFoundDialog recentFileNotFoundDialog{};
		AboutDialog aboutDialog{};
		FirstLaunchDialog firstLaunchDialog{};
		CopyHistoryManager copyHistoryManager;
		CopyHistoryWindow copyHistoryWindow{};
		ScorePreviewWindow previewWindow{};
		SonolusImporter sonolusImporter{};
		TimingEditorWindow timingEditorWindow{};
		Live::Editor live{context};
		Live::Window liveWindow{};
		Stopwatch autoSaveTimer;
		std::string autoSavePath;
		bool showImGuiDemoWindow;
		/// @brief The person has agreed to leave a shared chart in order to open another one
		bool isLeaveAgreed{ false };
		bool isLeaveAsked{ false };
		std::optional<SonolusImportedFiles> pendingSonolusFiles;

		bool save(const std::string filename);
		void updateRecentFilesList(const std::string& entry);
		bool saveAs();
		void autoSave();
		int deleteOldAutoSave(const int count) const;
		void updateLive();
		void clear();
		void openMusic(const std::string& filename);
		void offerOldChart(const Live::Editor::OldChart& old, const std::string& text);
		bool saveOldChart(const Live::Editor::OldChart& old);
		bool writeOldChart(const Live::Editor::OldChart& old, const std::string& filename);
		void openSonolusFiles(const SonolusImportedFiles& files);
		void drawMenubar();
		void drawToolbar();
		void help();

	  public:
		ScoreEditor();

		void update();
		void create();
		void open();
		void loadScore(const std::string filename);
		void loadMusic(const std::string filename);
		/// @brief Open a song that the person has chosen. In the shared chart of somebody else, this asks whether to leave.
		void changeMusic(const std::string& filename);
		/// @brief Whether another chart may take the place of the open one. In the shared chart of somebody else, this
		/// asks whether to leave, and ends the attempt if the answer is no. Has to be called until it is done.
		bool mayReplaceChart();
		bool isSharing() const { return live.getStatus() != Live::Editor::Status::Off; }
		bool trySave(const std::string);
		void loadPresets(const std::string path);
		void savePresets(const std::string path);
		void writeSettings();
		void uninitialize();
		std::string_view getWorkingFilename() const;
		bool isUpToDate() const;
	};
}
