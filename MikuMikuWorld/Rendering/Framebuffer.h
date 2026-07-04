#pragma once

namespace MikuMikuWorld
{
	class Framebuffer
	{
	  private:
		unsigned int fbo;
		unsigned int rbo;
		unsigned int buffer;
		unsigned int width;
		unsigned int height;

		void setup();
		void createTexture(const unsigned int tex) const;

	  public:
		Framebuffer(const unsigned int w, const unsigned int h);
		Framebuffer() = default;

		void clear();
		void bind() const;
		void dispose() const;
		void resize(const unsigned int w, const unsigned int h);

		unsigned int getWidth() const;
		unsigned int getHeight() const;
		unsigned int getTexture() const;
	};
}
