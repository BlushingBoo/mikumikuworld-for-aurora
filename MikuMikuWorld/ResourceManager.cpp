#include "ResourceManager.h"

namespace MikuMikuWorld
{
	std::vector<Texture> ResourceManager::app_textures;
	std::vector<Shader *> ResourceManager::app_shaders;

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