#include "Quad.h"

namespace MikuMikuWorld
{
	Quad::Quad(const std::array<Vertex, 4> &v, const DirectX::XMMATRIX &m, int tex, int z)
	{
		sprite = 0;
		for (int i = 0; i < 4; ++i)
		{
			vertices[i].position = v[i].position;
			vertices[i].color = v[i].color;
			vertices[i].uv = v[i].uv;
		}

		matrix = m;
		texture = tex;
		zIndex = z;
	}
}
