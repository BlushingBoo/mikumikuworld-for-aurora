#include "Sprite.h"

namespace MikuMikuWorld
{
	Sprite::Sprite(const std::string& tex, 
				   const float _x,
				   const float _y,
				   const float _w,
				   const float _h)
	    : texture{ tex }
		, x{ _x }
		, y{ _y }
		, width{ _w }
		, height{ _h }
	{
	}

	float Sprite::getX() const
	{
		return x;
	}

	float Sprite::getY() const
	{
		return y; 
	}

	float Sprite::getWidth() const 
	{
		return width;
	}

	float Sprite::getHeight() const
	{
		return height;
	}
}
