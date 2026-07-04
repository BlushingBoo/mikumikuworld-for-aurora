#include "Math.h"

namespace MikuMikuWorld
{
	bool isWithinRange(const float x, const float left, const float right)
	{
		return x >= left && x <= right;
	}
}
