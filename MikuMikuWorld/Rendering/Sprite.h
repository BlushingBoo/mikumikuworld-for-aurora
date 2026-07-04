#pragma once

#include <string>

namespace MikuMikuWorld
{
	class Sprite
	{
	  private:
		float x, y, width, height;
		std::string texture;

	  public:
		Sprite(const std::string& tex, const float _x, const float _y, const float _w, const float _h);

		float getX() const;
		float getY() const;
		float getWidth() const;
		float getHeight() const;
	};
}
