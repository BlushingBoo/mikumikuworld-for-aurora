#pragma once

#include <memory>
#include <string>

#include "Rendering/Framebuffer.h"

namespace MikuMikuWorld
{
	class Renderer;
	class Texture;
	struct Vector2;

	class Background
	{
		std::string filename;
		std::unique_ptr<Texture> texture;
		std::unique_ptr<Framebuffer> framebuffer;

		float blur;
		float brightness;

		float width;
		float height;

		bool dirty;

		void resizeByRatio(float& w, float& h, const Vector2& tgt, const bool vertical);

	  public:
		Background();

		void load(const std::string& filename);
		void resize(const Vector2 &target);
		void process(Renderer * const renderer);
		void dispose();

		std::string getFilename() const;

		int getWidth() const;
		int getHeight() const;
		int getTextureID() const;

		float getBlur() const;
		void setBlur(const float b);

		float getBrightness() const;
		void setBrightness(const float b);

		bool isDirty() const;
	};
}
