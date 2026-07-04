#pragma once

#include <array>
#include <vector>

#include "Quad.h"
#include "../Math.h"
#include "Texture.h"
#include "AnchorType.h"
#include "VertexBuffer.h"

namespace MikuMikuWorld
{
	constexpr size_t maxQuads = 1500;

	class Renderer
	{
		private:
		size_t numVertices;
		size_t numBatchVertices;
		size_t numIndices;
		size_t numQuads;
		size_t numBatchQuads;

		VertexBuffer vBuffer;
		std::vector<Quad> quads;
		std::array<DirectX::XMVECTOR, 4> vPos;
		std::array<DirectX::XMVECTOR, 4> uvCoords;

		unsigned int vao, vbo, ebo;
		int texID;
		bool batchStarted;

		void init();
		void resetRenderStats();

		public:

		Renderer();

		/// @brief Draw a sprite
		/// @brief It's always the first sprite in the texture with the given name
		/// @brief No rotation is applied to the sprite
		/// @brief The anchor is always MiddleLeft
		/// @param position The screen coordinates of the upper left corner of the sprite
		/// @param size The size of the sprite
		/// @param textureName The texture holding the sprites
		/// @param tint The color tint to apply to the sprite, in RGBA format
		/// @param z The Z index of the sprite relative to the other sprites which it may overlap
		void drawSprite(const Vector2 &position,
						const Vector2 &size,
						const std::string_view textureName,
						const Color &tint,
						int z);

		/// @brief Draw a sprite
		/// @param pos The screen coordinates of the upper left corner of the sprite
		/// @param rot The rotation of the sprite in sexagesimal degrees
		/// @param sz The size of the sprite
		/// @param anchor The anchor type
		/// @param tex The texture holding the sprites
		/// @param spriteIndex The index of the desired sprite
		/// @param tint The color tint to apply to the sprite, in RGBA format
		/// @param z The Z index of the sprite relative to the other sprites which it may overlap
		void drawSprite(const Vector2 &pos,
						float rot,
						const Vector2 &sz,
						AnchorType anchor,
						const Texture &tex,
						int spriteIndex,
						const Color &tint,
						int z = 0);

		void drawSprite(const Vector2 &pos,
						float rot,
						const Vector2 &sz,
						AnchorType anchor,
						const Texture &tex,
						float x1,
						float x2,
						float y1,
						float y2,
						const Color &tint = {1.0f, 1.0f, 1.0f, 1.0f},
						int z = 0);

		void drawQuad(const Vector2 &p1,
					  const Vector2 &p2,
					  const Vector2 &p3,
					  const Vector2 &p4,
					  const Texture &tex,
					  float x1,
					  float x2,
					  float y1,
					  float y2,
					  const Color &tint = {1.0f, 1.0f, 1.0f, 1.0f},
					  int z = 0);

		void drawRectangle(Vector2 position,
						   Vector2 size,
						   const Texture &tex,
						   float x1,
						   float x2,
						   float y1,
						   float y2,
						   Color tint,
						   int z);

		void setUVCoords(const Texture &tex, float x1, float x2, float y1, float y2);
		void setAnchor(AnchorType type);
		DirectX::XMMATRIX getModelMatrix(const Vector2 &pos, const float rot, const Vector2 &sz);

		void pushQuad(const std::array<DirectX::XMVECTOR, 4> &pos,
					  const std::array<DirectX::XMVECTOR, 4> &uv,
					  const DirectX::XMMATRIX &m,
					  const DirectX::XMVECTOR &col,
					  int tex,
					  int z);

		void bindTexture(int tex);
		void beginBatch();
		void endBatch();
	};
}
