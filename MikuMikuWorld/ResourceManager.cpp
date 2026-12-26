#include "ResourceManager.h"
#include <filesystem>
#include <algorithm>

namespace MikuMikuWorld
{
	std::vector<Texture> ResourceManager::app_textures;
	std::vector<Texture> ResourceManager::preview_textures;
	std::vector<Texture> ResourceManager::stageskin_textures;
	std::vector<Shader *> ResourceManager::app_shaders;

	std::vector<std::string> ResourceManager::noteskinNames = { "Aurora" };
	std::vector<const char *> ResourceManager::noteskinNamesPtrs = { "Aurora" };
	size_t ResourceManager::noteskinCount = 1;

	std::vector<std::string> ResourceManager::stageskinNames = { "Default" };
	std::vector<const char *> ResourceManager::stageskinNamesPtrs = { "Default" };
	size_t ResourceManager::stageskinCount = 1;

	void ResourceManager::discoverNoteskins(const std::string &appDir)
	{
		noteskinNames.clear();
		noteskinNamesPtrs.clear();

		std::string noteskinBaseDir = appDir + R"(res\textures\timeline)";
		if (std::filesystem::exists(noteskinBaseDir))
		{
			for (const auto &entry : std::filesystem::directory_iterator(noteskinBaseDir))
			{
				if (entry.is_directory())
				{
					std::string folderName = entry.path().filename().string();
					noteskinNames.push_back(folderName);
				}
			}
		}

		std::sort(noteskinNames.begin(), noteskinNames.end());

		if (noteskinNames.empty())
		{
			noteskinNames.push_back("Aurora");
		}

		noteskinCount = noteskinNames.size();
		for (const auto &name : noteskinNames)
		{
			noteskinNamesPtrs.push_back(name.c_str());
		}
	}

	void ResourceManager::replaceTexture(const std::string &filename,
										 TextureFilterMode minFilter,
										 TextureFilterMode magFilter)
	{
		if (!IO::File::exists(filename))
		{
			printf("ERROR: ResourceManager::replaceTexture() Could not find texture file %s\n",
				   filename.c_str());
			return;
		}

		std::string texName = IO::File::getFilenameWithoutExtension(filename);
		int idx = getTexture(texName);
		if (idx != -1)
		{
			app_textures[idx].dispose();
			app_textures[idx] = Texture(filename, minFilter, magFilter);
		}
		else
		{
			Texture tex(filename, minFilter, magFilter);
			app_textures.push_back(tex);
		}
	}

	void ResourceManager::loadNoteskin(const std::string &appDir, const std::string &noteskinName)
	{
		static const std::vector<std::string> noteskinTextures = {
			"timeline_tap.png",
			"timeline_hold_start.png",
			"timeline_hold_step_normal.png",
			"timeline_hold_step_skipped.png",
			"timeline_hold_step_hidden.png",
			"timeline_flick_left.png",
			"timeline_flick_right.png",
			"timeline_flick_up.png",
			"timeline_flick_down.png",
			"speed_change_positive.png",
			"speed_change_positive_ease_start.png",
			"speed_change_positive_ease_mid.png",
			"speed_change_positive_ease_end.png",
			"speed_change_negative.png",
			"speed_change_negative_ease_start.png",
			"speed_change_negative_ease_mid.png",
			"speed_change_negative_ease_end.png",
			"skip_pos_1x.png",
			"skip_pos_curr.png",
			"skip_neg_1x.png",
			"skip_neg_curr.png",
			"hider_note.png",
			"hider_note_start.png",
			"hider_note_mid.png",
			"hider_note_end.png",
			"hider_note_neg.png",
			"hider_note_start_neg.png",
			"hider_note_mid_neg.png",
			"hider_note_end_neg.png",
			"hider_connector.png",
			"hider_connector_start.png",
			"hider_connector_mid.png",
			"hider_connector_end.png",
			"hider_connector_neg.png",
			"hider_connector_start_neg.png",
			"hider_connector_mid_neg.png",
			"hider_connector_end_neg.png",
			"toolbar_note_hider.png"
		};

		std::string selectedDir = appDir + R"(res\textures\timeline\)" + noteskinName + "\\";
		std::string fallbackDir = appDir + R"(res\textures\timeline\Aurora\)";
		std::string defaultDir  = appDir + R"(res\textures\timeline\)";

		for (const auto &texFile : noteskinTextures)
		{
			std::string path = selectedDir + texFile;
			if (!IO::File::exists(path))
				path = fallbackDir + texFile;
			if (!IO::File::exists(path))
				path = defaultDir + texFile;

			replaceTexture(path);
		}
	}

	void ResourceManager::loadPreviewNoteskin(const std::string &appDir, const std::string &noteskinName)
	{
		static const std::vector<std::string> previewNoteskinTextures = {
			"timeline_tap.png",
			"timeline_hold_start.png",
			"timeline_hold_step_normal.png",
			"timeline_hold_step_skipped.png",
			"timeline_hold_step_hidden.png",
			"timeline_flick_left.png",
			"timeline_flick_right.png",
			"timeline_flick_up.png",
			"timeline_flick_down.png"
		};

		for (auto &tex : preview_textures)
			tex.dispose();
		preview_textures.clear();

		std::string selectedDir = appDir + R"(res\textures\timeline\)" + noteskinName + "\\";
		std::string fallbackDir = appDir + R"(res\textures\timeline\Aurora\)";
		std::string defaultDir  = appDir + R"(res\textures\timeline\)";

		for (const auto &texFile : previewNoteskinTextures)
		{
			std::string path = selectedDir + texFile;
			if (!IO::File::exists(path))
				path = fallbackDir + texFile;
			if (!IO::File::exists(path))
				path = defaultDir + texFile;

			if (IO::File::exists(path))
			{
				preview_textures.emplace_back(path, TextureFilterMode::Linear, TextureFilterMode::Linear);
			}
		}
	}

	int ResourceManager::getPreviewTexture(const std::string &name)
	{
		for (int i = 0; i < static_cast<int>(preview_textures.size()); ++i)
		{
			if (preview_textures[i].getName() == name)
				return i;
		}
		return -1;
	}

	void ResourceManager::discoverStageskins(const std::string &appDir)
	{
		stageskinNames.clear();
		stageskinNamesPtrs.clear();

		std::vector<std::string> customSkins;
		std::string stageskinBaseDir = appDir + R"(res\textures\stageskins)";
		if (std::filesystem::exists(stageskinBaseDir))
		{
			for (const auto &entry : std::filesystem::directory_iterator(stageskinBaseDir))
			{
				if (entry.is_directory())
				{
					std::string folderName = entry.path().filename().string();
					if (folderName != "Default")
						customSkins.push_back(folderName);
				}
			}
		}

		std::sort(customSkins.begin(), customSkins.end());

		stageskinNames.push_back("Default");
		for (const auto &name : customSkins)
			stageskinNames.push_back(name);

		stageskinCount = stageskinNames.size();
		for (const auto &name : stageskinNames)
			stageskinNamesPtrs.push_back(name.c_str());
	}

	void ResourceManager::loadStageskin(const std::string &appDir, const std::string &stageskinName)
	{
		static const std::vector<std::string> stageskinFiles = {
			"stage.png",
			"stage_cover.png",
			"arc.png",
			"judgment_line.png",
			"judgeline.png",
			"portal.png",
			"spawn.png",
			"note_spawn.png",
			"receptor.png",
			"lane_ball.png",
			"judgment.png"
		};

		for (auto &tex : stageskin_textures)
			tex.dispose();
		stageskin_textures.clear();

		std::string selectedDir = appDir + R"(res\textures\stageskins\)" + stageskinName + "\\";
		if (!std::filesystem::exists(selectedDir))
			return;

		for (const auto &texFile : stageskinFiles)
		{
			std::string path = selectedDir + texFile;
			if (IO::File::exists(path))
			{
				stageskin_textures.emplace_back(path, TextureFilterMode::Linear, TextureFilterMode::Linear);
				// Clamp to edge so thin glow sprites (e.g. 1x32 arc.png, portal.png, receptor.png) never wrap-bleed
				stageskin_textures.back().bind();
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
				glBindTexture(GL_TEXTURE_2D, 0);
			}
		}
	}

	int ResourceManager::getStageskinTexture(const std::string &name)
	{
		for (int i = 0; i < static_cast<int>(stageskin_textures.size()); ++i)
		{
			if (stageskin_textures[i].getName() == name)
				return i;
		}
		return -1;
	}

	void ResourceManager::loadTexture(const std::string &filename,
									  TextureFilterMode minFilter,
									  TextureFilterMode magFilter)
	{
		if (!IO::File::exists(filename))
		{
			printf("ERROR: ResourceManager::loadTexture() Could not find texture file %s\n",
				   filename.c_str());
			return;
		}

		for (int i = 0; i < app_textures.size(); ++i)
		{
			if (app_textures[i].getFilename() == filename)
				return;
		}

		Texture tex(filename, minFilter, magFilter);
		app_textures.push_back(tex);
	}

	int ResourceManager::getTexture(const std::string &name)
	{
		for (int i = 0; i < app_textures.size(); ++i)
			if (app_textures[i].getName() == name)
				return i;

		return -1;
	}

	void ResourceManager::loadShader(const std::string &filename)
	{
		Shader *s = new Shader(IO::File::getFilenameWithoutExtension(filename), filename);
		app_shaders.push_back(s);
	}

	int ResourceManager::getShader(const std::string &name)
	{
		for (int i = 0; i < app_shaders.size(); ++i)
			if (app_shaders[i]->getName() == name)
				return i;

		return -1;
	}

	void ResourceManager::disposeTexture(int texID)
	{
		for (int i = 0; i < app_textures.size(); ++i)
		{
			if (app_textures[i].getID() == texID)
			{
				app_textures[i].dispose();
				app_textures.erase(app_textures.begin() + i);
				return;
			}
		}
	}
}