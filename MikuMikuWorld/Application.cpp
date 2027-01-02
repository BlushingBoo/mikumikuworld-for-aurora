#include <json.hpp>

#include "Application.h"
#include "ApplicationConfiguration.h"
#include "Constants.h"
#include "IO.h"
#include "Localization.h"
#include "ResourceManager.h"
#include "Utilities.h"

namespace MikuMikuWorld
{
	std::string Application::mmwAppVersion;
	std::string Application::appDir;
	std::string Application::pendingLoadScoreFile;
	WindowState Application::windowState;

	Application::Application()
		: initialized{false}
	{
	}

	Result Application::initialize(const std::string &root)
	{
		if (initialized)
		{
			return Result(ResultStatus::Success, "The application is already initialized");
		}

		appDir = root;
		mmwAppVersion = getVersion();
		language = "";

		config.read(appDir + APP_CONFIG_FILENAME);
		readSettings();

		Result result = initOpenGL();
		if (!result.isOk())
		{
			return result;
		}

		imgui = std::make_unique<ImGuiManager>();
		result = imgui->initialize(window);
		if (!result.isOk())
		{
			return result;
		}

		imgui->setBaseTheme(config.baseTheme);
		imgui->applyAccentColor(config.accentColor);

		loadResources();

		editor = std::make_unique<ScoreEditor>();
		editor->loadPresets(appDir + "library");

		initialized = true;
		return Result::Ok();
	}

	const std::string &Application::getAppDir()
	{
		return appDir;
	}

	std::string Application::getVersion()
	{
#ifdef MMW_VERSION
		return MMW_VERSION;
#else
		wchar_t filename[1024];
		lstrcpyW(filename, IO::mbToWideStr(std::string(appDir + "MikuMikuWorld.exe")).c_str());

		DWORD verHandle = 0;
		UINT size = 0;
		LPBYTE lpBuffer = NULL;
		DWORD verSize = GetFileVersionInfoSizeW(filename, &verHandle);

		int major = 0, minor = 0, build = 0, rev = 0;
		if (verSize != NULL)
		{
			LPSTR verData = new char[verSize];

			if (GetFileVersionInfoW(filename, verHandle, verSize, verData))
			{
				if (VerQueryValue(verData, "\\", (VOID FAR * FAR *) & lpBuffer, &size))
				{
					if (size)
					{
						VS_FIXEDFILEINFO *verInfo = (VS_FIXEDFILEINFO *)lpBuffer;
						if (verInfo->dwSignature == 0xfeef04bd)
						{
							major = (verInfo->dwFileVersionMS >> 16) & 0xffff;
							minor = (verInfo->dwFileVersionMS >> 0) & 0xffff;
							rev = (verInfo->dwFileVersionLS >> 16) & 0xffff;
							build = (verInfo->dwFileVersionLS >> 0) & 0xffff;
						}
					}
				}
			}
			delete[] verData;
		}

		return IO::formatString("%d.%d.%d.%d", major, minor, rev, build);
#endif
	}

	const std::string &Application::getAppVersion()
	{
		return mmwAppVersion;
	}

	void Application::dispose()
	{
		if (initialized)
		{
			editor->uninitialize();
			imgui->shutdown();
			glfwDestroyWindow(window);
			glfwTerminate();
		}
		initialized = false;
	}

	GLFWwindow *Application::getGlfwWindow() const
	{
		return window;
	}

	void Application::readSettings()
	{
		windowState.position = config.windowPos;
		windowState.size = config.windowSize;
		windowState.maximized = config.maximized;
		windowState.vsync = config.vsync;
		UI::accentColors[0] = config.userColor.toImVec4();
	}

	void Application::writeSettings() const
	{
		config.maximized = windowState.maximized;
		config.vsync = windowState.vsync;
		config.windowPos = windowState.position;
		config.windowSize = windowState.size;
		config.userColor = Color::fromImVec4(UI::accentColors[0]);

		editor->writeSettings();
		config.write(appDir + APP_CONFIG_FILENAME);
	}

	void Application::appendOpenFile(const std::string &filename)
	{
		pendingOpenFiles.push_back(filename);
		windowState.dragDropHandled = false;
	}

	void Application::handlePendingOpenFiles()
	{
		std::string scoreFile{};
		std::string musicFile{};

		for (auto it = pendingOpenFiles.rbegin(); it != pendingOpenFiles.rend(); ++it)
		{
			std::string extension = IO::File::getFileExtension(*it);
			std::transform(extension.begin(), extension.end(), extension.begin(), tolower);

			if (extension == AURORA_EXTENSION)
			{
				scoreFile = *it;
			}
			else if (Audio::isSupportedFileFormat(extension))
			{
				musicFile = *it;
			}

			if (!scoreFile.empty() && !musicFile.empty())
			{
				break;
			}
		}

		if (!scoreFile.empty())
		{
			windowState.resetting = true;
			pendingLoadScoreFile = scoreFile;
		}

		// In a shared chart, the song would reach the others before the chart does
		if (!musicFile.empty() && (scoreFile.empty() || !editor->isSharing()))
		{
			editor->changeMusic(musicFile);
		}

		pendingOpenFiles.clear();
		windowState.dragDropHandled = true;
	}

	void Application::update()
	{
		if (config.language != language)
		{
			std::string locale = config.language == "auto" ? Utilities::getSystemLocale() : config.language;

			// Try to set the selected language and fallback to default (en) on failure
			if (!Localization::setLanguage(locale))
			{
				Localization::setLanguage("en");
			}

			language = config.language;
		}

		auto dpiX = 1.0f, dpiY = 1.0f;
		GLFWmonitor *const mainMonitor = glfwGetPrimaryMonitor();
		if (mainMonitor)
		{
			glfwGetMonitorContentScale(mainMonitor, &dpiX, &dpiY);
		}

		const auto dpiScale = (dpiX + dpiY) * 0.5f;
		if (dpiScale != windowState.lastDpiScale)
		{
			imgui->buildFonts(dpiScale);
			windowState.lastDpiScale = dpiScale;
		}

		imgui->begin();

		// Inform ImGui of DPI changes
		ImGui::GetMainViewport()->DpiScale = dpiX;
		UI::updateBtnSizesDpiScaling(dpiScale);

		if (!windowState.dragDropHandled)
		{
			handlePendingOpenFiles();
		}

		imgui->initializeLayout();

		if (config.accentColor != imgui->getAccentColor())
		{
			imgui->applyAccentColor(config.accentColor);
		}

		if (config.userColor != Color::fromImVec4(UI::accentColors[0]) && config.accentColor == 0)
		{
			imgui->applyAccentColor(config.accentColor);
		}

		if (config.baseTheme != imgui->getBaseTheme())
		{
			imgui->setBaseTheme(config.baseTheme);
		}

		const bool mayReset = windowState.resetting && editor->mayReplaceChart();
		if ((windowState.closing || mayReset) &&
			!editor->isUpToDate() &&
			!unsavedChangesDialog.open)
		{
			unsavedChangesDialog.open = true;
			ImGui::OpenPopup(MODAL_TITLE("unsaved_changes"));
		}

		auto unsavedChangesResult = unsavedChangesDialog.update();

		if (windowState.closing)
		{
			if (!editor->isUpToDate())
			{
				switch (unsavedChangesResult)
				{
					case DialogResult::Yes:
						editor->trySave(editor->getWorkingFilename().data());
						glfwSetWindowShouldClose(window, 1);
						break;

					case DialogResult::No:
						glfwSetWindowShouldClose(window, 1);
						break;

					case DialogResult::Cancel:
						windowState.closing = false;
						break;

					default:
						break;
				}
			}
			else
			{
				glfwSetWindowShouldClose(window, 1);
			}
		}

		if (mayReset)
		{
			if (!editor->isUpToDate())
			{
				switch (unsavedChangesResult)
				{
					case DialogResult::Yes:
						editor->trySave(editor->getWorkingFilename().data());
						break;

					case DialogResult::Cancel:
						windowState.resetting = shouldPickScore = false;
						pendingLoadScoreFile.clear();
						break;

					default:
						break;
				}
			}

			// Already saved or clicked save changes or discard changes
			if (editor->isUpToDate() ||
				(unsavedChangesResult != DialogResult::Cancel &&
				 unsavedChangesResult != DialogResult::None))
			{
				if (windowState.shouldPickScore)
				{
					editor->open();
					windowState.shouldPickScore = false;
				}
				else if (pendingLoadScoreFile.size())
				{
					editor->loadScore(pendingLoadScoreFile);
					pendingLoadScoreFile.clear();
				}
				else
				{
					editor->create();
				}

				windowState.resetting = false;
			}
		}

		editor->update();

		glClearColor(.1f, .1f, .1f, 1.f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

		imgui->draw(window);
		glfwSwapBuffers(window);
	}

	void Application::loadResources()
	{
		ResourceManager::loadShader(appDir + R"(res\shaders\basic2d)");

		ResourceManager::discoverNoteskins(appDir);
		ResourceManager::discoverStageskins(appDir);

		const auto toolbarTexturesDir = appDir + R"(res\textures\toolbar\)";
		const auto timelineTexturesDir = appDir + R"(res\textures\timeline\)";

		ResourceManager::loadTexture(timelineTexturesDir + "SFX_Alt2.png");
		ResourceManager::loadTexture(timelineTexturesDir + "SFX_Alt3.png");
		ResourceManager::loadTexture(timelineTexturesDir + "SFX_Alt4.png");
		ResourceManager::loadTexture(timelineTexturesDir + "SFX_Mute.png");

		ResourceManager::loadTexture(timelineTexturesDir + "timeline_info_comment.png");
		ResourceManager::loadTexture(timelineTexturesDir + "timeline_mistake_comment.png");
		ResourceManager::loadTexture(timelineTexturesDir + "timeline_question_comment.png");

		ResourceManager::loadTexture(toolbarTexturesDir + "toolbar_select.png");
		ResourceManager::loadTexture(toolbarTexturesDir + "toolbar_tap.png");
		ResourceManager::loadTexture(toolbarTexturesDir + "toolbar_hold_start.png");
		ResourceManager::loadTexture(toolbarTexturesDir + "toolbar_hold_step_normal.png");
		ResourceManager::loadTexture(toolbarTexturesDir + "toolbar_flick_left.png");
		ResourceManager::loadTexture(toolbarTexturesDir + "toolbar_flick_right.png");
		ResourceManager::loadTexture(toolbarTexturesDir + "toolbar_flick_up.png");
		ResourceManager::loadTexture(toolbarTexturesDir + "toolbar_flick_down.png");
		ResourceManager::loadTexture(toolbarTexturesDir + "toolbar_bpm.png");
		ResourceManager::loadTexture(toolbarTexturesDir + "toolbar_time_skip.png");
		ResourceManager::loadTexture(toolbarTexturesDir + "toolbar_hider.png");
		if (IO::File::exists(toolbarTexturesDir + "toolbar_note_hider.png"))
		{
			ResourceManager::loadTexture(toolbarTexturesDir + "toolbar_note_hider.png");
		}
		ResourceManager::loadTexture(toolbarTexturesDir + "toolbar_time_signature.png");
		ResourceManager::loadTexture(toolbarTexturesDir + "toolbar_speed_change.png");

		ResourceManager::loadTexture(timelineTexturesDir + "timeline_hold_connector.png");
		ResourceManager::loadTexture(timelineTexturesDir + "timeline_hold_connector_alt2.png");
		ResourceManager::loadTexture(timelineTexturesDir + "timeline_hold_connector_alt3.png");
		ResourceManager::loadTexture(timelineTexturesDir + "timeline_hold_connector_alt4.png");
		ResourceManager::loadTexture(timelineTexturesDir + "timeline_hold_connector_mute.png");
		ResourceManager::loadTexture(timelineTexturesDir + "early_perfect.png");
		ResourceManager::loadTexture(timelineTexturesDir + "early_great.png");
		ResourceManager::loadTexture(timelineTexturesDir + "early_good.png");
		ResourceManager::loadTexture(timelineTexturesDir + "hitbox_early_perfect.png");
		ResourceManager::loadTexture(timelineTexturesDir + "hitbox_early_great.png");
		ResourceManager::loadTexture(timelineTexturesDir + "hitbox_early_good.png");
		ResourceManager::loadTexture(timelineTexturesDir + "hitbox_early_bad.png");
		ResourceManager::loadTexture(timelineTexturesDir + "note_overlap_warn.png");
		ResourceManager::loadTexture(timelineTexturesDir + "note_grouped_marker.png");
		ResourceManager::loadTexture(timelineTexturesDir + "simline_enabled.png");
		ResourceManager::loadTexture(timelineTexturesDir + "simline_disabled.png");
		ResourceManager::loadTexture(timelineTexturesDir + "timeline_modifier_drag_indicator.png");
		ResourceManager::loadTexture(timelineTexturesDir + "timeline_note_drag_indicator.png");
		ResourceManager::loadTexture(timelineTexturesDir + "timeline_opacity_multiplication.png");
		ResourceManager::loadTexture(timelineTexturesDir + "timeline_speed_addition.png");
		ResourceManager::loadTexture(timelineTexturesDir + "timeline_timeskip_late.png");
		ResourceManager::app_textures.push_back(Texture("white", 255, 255, 255, 255));

		config.noteskinIndex = std::clamp(config.noteskinIndex, 0, (int)ResourceManager::noteskinCount - 1);
		ResourceManager::loadNoteskin(appDir, ResourceManager::noteskinNames[config.noteskinIndex]);

		config.previewNoteskinIndex = std::clamp(config.previewNoteskinIndex, 0, (int)ResourceManager::noteskinCount - 1);
		ResourceManager::loadPreviewNoteskin(appDir, ResourceManager::noteskinNames[config.previewNoteskinIndex]);
		config.loadPreviewParticles(appDir, ResourceManager::noteskinNames[config.previewNoteskinIndex]);

		config.previewStageskinIndex = std::clamp(config.previewStageskinIndex, 0, (int)ResourceManager::stageskinCount - 1);
		ResourceManager::loadStageskin(appDir, ResourceManager::stageskinNames[config.previewStageskinIndex]);

		std::string previewTexturesDir = appDir + R"(res\textures\preview\)";
		ResourceManager::loadTexture(previewTexturesDir + "particle_star.png");
		ResourceManager::loadTexture(previewTexturesDir + "particle_slice.png");
		ResourceManager::loadTexture(previewTexturesDir + "particle_ring_thin.png");
		ResourceManager::loadTexture(previewTexturesDir + "particle_glow_orb.png");
		ResourceManager::loadTexture(previewTexturesDir + "particle_ring_thick.png");

		Localization::loadLanguages(appDir + R"(res\i18n)");
	}

	void Application::run()
	{
#ifdef _WIN32
		windowState.windowHandle = glfwGetWin32Window(window);
#else
		windowState.windowHandle = window;
#endif

		while (!glfwWindowShouldClose(window))
		{
			glfwPollEvents();
			update();
		}

		editor->savePresets(appDir + "library");
		writeSettings();
	}
}
