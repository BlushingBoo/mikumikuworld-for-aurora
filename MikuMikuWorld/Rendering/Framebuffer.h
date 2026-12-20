#pragma once

namespace MikuMikuWorld
{
	class Framebuffer
	{
	  private:
		unsigned int fbo{ 0 };
		unsigned int rbo{ 0 };
		unsigned int buffer{ 0 };
		unsigned int width{ 0 };
		unsigned int height{ 0 };

		void setup();
		void createTexture(const unsigned int tex) const;

	  public:
		Framebuffer(const unsigned int w, const unsigned int h);
		Framebuffer() = default;
		~Framebuffer();
		Framebuffer(const Framebuffer&) = delete;
		Framebuffer& operator=(const Framebuffer&) = delete;

		void clear();
		void bind() const;
		void dispose() const;
		void resize(const unsigned int w, const unsigned int h);

		unsigned int getWidth() const;
		unsigned int getHeight() const;
		unsigned int getTexture() const;
	};
}
