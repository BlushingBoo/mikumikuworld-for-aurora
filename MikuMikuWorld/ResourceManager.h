#pragma once

#include <vector>

#include "Rendering/Texture.h"
#include "Rendering/Shader.h"

namespace MikuMikuWorld
{
	class ResourceManager
	{
		public:
		static std::vector<Texture> app_textures;
		static std::vector<Texture> preview_textures;
		static std::vector<Shader *> app_shaders;

		static std::vector<std::string> noteskinNames;
		static std::vector<const char *> noteskinNamesPtrs;
		static size_t noteskinCount;

		static void discoverNoteskins(const std::string &appDir);
		static void loadNoteskin(const std::string &appDir, const std::string &noteskinName);
		static void loadPreviewNoteskin(const std::string &appDir, const std::string &noteskinName);
		static int getPreviewTexture(const std::string &name);

		static void loadTexture(const std::string &filename,
								TextureFilterMode minFilter = TextureFilterMode::Linear,
								TextureFilterMode magFilter = TextureFilterMode::Linear);
		static void replaceTexture(const std::string &filename,
								   TextureFilterMode minFilter = TextureFilterMode::Linear,
								   TextureFilterMode magFilter = TextureFilterMode::Linear);
		static int getTexture(const std::string &name);

		static void loadShader(const std::string &filename);
		static int getShader(const std::string &name);

		static void disposeTexture(int texID);
	};
}
