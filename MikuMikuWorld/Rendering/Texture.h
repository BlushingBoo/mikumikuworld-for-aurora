#pragma once

#include <string>
#include <vector>

#include <glad/glad.h>

#include "Sprite.h"
#include "../File.h"

namespace MikuMikuWorld
{
	enum class WrapMode
	{
		Clamp,
		Repeat
	};

	enum class TextureFilterMode
	{
		Linear = GL_LINEAR,
		Nearest = GL_NEAREST,
		LinearMipMapLinear = GL_LINEAR_MIPMAP_LINEAR,
		LinearMipMapNearest = GL_LINEAR_MIPMAP_NEAREST,
		NearestMipMapLinear = GL_NEAREST_MIPMAP_LINEAR,
		NearestMipMapNearest = GL_NEAREST_MIPMAP_NEAREST
	};

	class Texture
	{
	  private:
		std::string name;
		std::string filename;
		int width;
		int height;
		unsigned int glID;

		Sprite parseSprite(const IO::File& f, const std::string& line) const;

	  public:
		std::vector<Sprite> sprites;

		Texture() = default;
		Texture(const Texture&) = default;
		Texture& operator=(const Texture&) = default;
		Texture(Texture&&) noexcept = default;
		Texture& operator=(Texture&&) noexcept = default;

		Texture(const std::string& filename, TextureFilterMode min, TextureFilterMode mag);
		Texture(const std::string& filename, TextureFilterMode filter);
		Texture(const std::string& filename);
		Texture(const std::string& name, int r, int g, int b, int a);
		Texture(const std::string& name, const uint8_t* rgbaPixels, int width, int height);

		inline int getWidth() const { return width; }
		inline int getHeight() const { return height; }
		inline unsigned int getID() const { return glID; }
		inline const std::string& getName() const { return name; }
		inline const std::string& getFilename() const { return filename; }

		void bind() const;
		void dispose() const;
		void read(const std::string& filename,
		          TextureFilterMode minFilter = TextureFilterMode::Linear,
		          TextureFilterMode magFilter = TextureFilterMode::Linear);
		void readSprites(const std::string& filename);
	};
}