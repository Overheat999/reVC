#ifndef __GTA_CJKFONT_H__
#define __GTA_CJKFONT_H__

#include "common.h"
#include "Sprite2d.h"

#ifdef _WIN32
#ifndef _INC_WINDOWS
#include <windows.h>
#endif
#endif

class CCjkFont
{
public:
	enum {
		ATLAS_SIZE = 2048,
		CELL_SIZE = 40,
		CELL_PAD = 1,
		FONT_PX = 32,
		GRID_COUNT = ATLAS_SIZE / CELL_SIZE,
		MAX_GLYPHS = GRID_COUNT * GRID_COUNT,
		HASH_SIZE = 4096
	};

	struct Glyph {
		wchar ch;
		float u0, v0, u1, v1;
		float advanceBase;
		bool valid;
	};

	static bool IsCjkChar(wchar c)
	{
		return (c >= 0x2000 && c <= 0x206F) ||
		       (c >= 0x2E80 && c <= 0x9FFF) ||
		       (c >= 0xF900 && c <= 0xFAFF) ||
		       (c >= 0xFE30 && c <= 0xFE6F) ||
		       (c >= 0xFF00 && c <= 0xFFEF);
	}

#ifdef _WIN32
	static CSprite2d Sprite;
	static HDC Hdc;
	static HFONT HFont;
	static HFONT OldFont;
	static TEXTMETRICW TextMetric;
	static Glyph Cache[HASH_SIZE];
	static int NumUsed;
	static bool Initialised;
	static RwUInt32 *ShadowAtlas;
	static bool AtlasDirty;

	static void Initialise()
	{
		if (Initialised)
			return;
		memset(Cache, 0, sizeof(Cache));
		NumUsed = 0;
		AtlasDirty = false;
		if (!ShadowAtlas)
			ShadowAtlas = (RwUInt32 *)calloc((size_t)ATLAS_SIZE * ATLAS_SIZE, sizeof(RwUInt32));
		else
			memset(ShadowAtlas, 0, (size_t)ATLAS_SIZE * ATLAS_SIZE * sizeof(RwUInt32));

		Hdc = CreateCompatibleDC(NULL);
		if (Hdc) {
			HFont = CreateFontW(
				-FONT_PX, 0, 0, 0,
				FW_SEMIBOLD, FALSE, FALSE, FALSE,
				DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
				ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
				L"Microsoft YaHei"
			);
			if (HFont) {
				OldFont = (HFONT)SelectObject(Hdc, HFont);
				GetTextMetricsW(Hdc, &TextMetric);
			}
		}
		Initialised = true;
	}

	static void Shutdown()
	{
		Sprite.Delete();
		if (Hdc) {
			if (OldFont) {
				SelectObject(Hdc, OldFont);
				OldFont = NULL;
			}
			if (HFont) {
				DeleteObject(HFont);
				HFont = NULL;
			}
			DeleteDC(Hdc);
			Hdc = NULL;
		}
		if (ShadowAtlas) {
			free(ShadowAtlas);
			ShadowAtlas = nil;
		}
		AtlasDirty = false;
		memset(Cache, 0, sizeof(Cache));
		NumUsed = 0;
		Initialised = false;
	}

	static bool EnsureAtlasTexture()
	{
		if (!Initialised)
			Initialise();
		if (Sprite.m_pTexture)
			return true;

		RwRaster *raster = RwRasterCreate(ATLAS_SIZE, ATLAS_SIZE, 0, rwRASTERTYPETEXTURE | rwRASTERFORMAT8888);
		if (!raster)
			return false;

		RwUInt8 *pixels = RwRasterLock(raster, 0, rwRASTERLOCKWRITE | rwRASTERLOCKNOFETCH);
		if (pixels) {
			memset(pixels, 0, (size_t)raster->stride * ATLAS_SIZE);
			RwRasterUnlock(raster);
		}
		Sprite.m_pTexture = RwTextureCreate(raster);
		if (!Sprite.m_pTexture) {
			RwRasterDestroy(raster);
			return false;
		}
		RwTextureSetFilterMode(Sprite.m_pTexture, rwFILTERLINEAR);
		return true;
	}

	static void ResetAtlas()
	{
		memset(Cache, 0, sizeof(Cache));
		NumUsed = 0;
		if (ShadowAtlas)
			memset(ShadowAtlas, 0, (size_t)ATLAS_SIZE * ATLAS_SIZE * sizeof(RwUInt32));
		AtlasDirty = true;
	}

	static void FlushAtlas()
	{
		if (!AtlasDirty || !ShadowAtlas || !EnsureAtlasTexture() || !Sprite.m_pTexture || !Sprite.m_pTexture->raster)
			return;
		RwRaster *raster = Sprite.m_pTexture->raster;
		RwUInt8 *dstBase = RwRasterLock(raster, 0, rwRASTERLOCKWRITE | rwRASTERLOCKNOFETCH);
		if (dstBase) {
			const size_t rowBytes = (size_t)ATLAS_SIZE * sizeof(RwUInt32);
			for (int row = 0; row < ATLAS_SIZE; row++)
				memcpy(dstBase + (size_t)row * raster->stride, ShadowAtlas + (size_t)row * ATLAS_SIZE, rowBytes);
			RwRasterUnlock(raster);
		}
		AtlasDirty = false;
	}

	static const Glyph *GetGlyph(wchar ch, bool flushIfMissing = false, bool *wasReset = nil)
	{
		if (wasReset)
			*wasReset = false;
		if (!EnsureAtlasTexture() || !Hdc || !HFont || !ShadowAtlas)
			return nil;

		uint32 idx = (uint32)ch & (HASH_SIZE - 1);
		for (int probe = 0; probe < HASH_SIZE; probe++) {
			Glyph &entry = Cache[idx];
			if (!entry.valid)
				break;
			if (entry.ch == ch)
				return &entry;
			idx = (idx + 1) & (HASH_SIZE - 1);
		}

		if (NumUsed >= MAX_GLYPHS) {
			if (flushIfMissing)
				CSprite2d::RenderVertexBuffer();
			ResetAtlas();
			if (wasReset)
				*wasReset = true;
			idx = (uint32)ch & (HASH_SIZE - 1);
		}

		int slot = NumUsed++;
		int cellX = (slot % GRID_COUNT) * CELL_SIZE;
		int cellY = (slot / GRID_COUNT) * CELL_SIZE;
		int innerMax = CELL_SIZE - CELL_PAD * 2;

		MAT2 mat = { {0, 1}, {0, 0}, {0, 0}, {0, 1} };
		GLYPHMETRICS gm;
		memset(&gm, 0, sizeof(gm));
		DWORD bufSize = GetGlyphOutlineW(Hdc, (UINT)ch, GGO_GRAY8_BITMAP, &gm, 0, NULL, &mat);

		int cellInc = (int)gm.gmCellIncX;
		if (cellInc <= 0)
			cellInc = FONT_PX;
		if (cellInc > innerMax)
			cellInc = innerMax;

		int boxH = (int)TextMetric.tmAscent + (int)TextMetric.tmDescent + 2;
		if (boxH < FONT_PX + 2)
			boxH = FONT_PX + 2;
		if (boxH > innerMax)
			boxH = innerMax;

		for (int row = 0; row < CELL_SIZE; row++) {
			RwUInt32 *dstRow = ShadowAtlas + (size_t)(cellY + row) * ATLAS_SIZE + cellX;
			for (int col = 0; col < CELL_SIZE; col++)
				dstRow[col] = 0x00FFFFFFu;
		}

		if (bufSize != GDI_ERROR && bufSize > 0) {
			static BYTE grayBuf[4096];
			BYTE *buf = grayBuf;
			bool heapBuf = false;
			if (bufSize > sizeof(grayBuf)) {
				buf = (BYTE *)malloc(bufSize);
				heapBuf = true;
			}
			if (buf) {
				if (GetGlyphOutlineW(Hdc, (UINT)ch, GGO_GRAY8_BITMAP, &gm, bufSize, buf, &mat) != GDI_ERROR) {
					int srcPitch = (int)((gm.gmBlackBoxX + 3) & ~3);
					int gx0 = CELL_PAD + gm.gmptGlyphOrigin.x;
					int gy0 = CELL_PAD + (int)TextMetric.tmAscent - gm.gmptGlyphOrigin.y;

					for (UINT by = 0; by < gm.gmBlackBoxY; by++) {
						int dy = gy0 + (int)by;
						if (dy < CELL_PAD || dy >= CELL_SIZE - CELL_PAD)
							continue;
						RwUInt32 *dstRow = ShadowAtlas + (size_t)(cellY + dy) * ATLAS_SIZE + cellX;
						const BYTE *srcRow = buf + by * srcPitch;
						for (UINT bx = 0; bx < gm.gmBlackBoxX; bx++) {
							int dx = gx0 + (int)bx;
							if (dx < CELL_PAD || dx >= CELL_SIZE - CELL_PAD)
								continue;
							BYTE v = srcRow[bx];
							if (v > 0) {
								RwUInt32 a = (v >= 64) ? 255u : ((RwUInt32)v << 2);
								dstRow[dx] = (a << 24) | 0x00FFFFFFu;
							}
						}
					}
				}
				if (heapBuf)
					free(buf);
			}
		}
		AtlasDirty = true;

		Glyph &g = Cache[idx];
		g.ch = ch;
		g.u0 = (float)(cellX + CELL_PAD) / (float)ATLAS_SIZE;
		g.v0 = (float)(cellY + CELL_PAD) / (float)ATLAS_SIZE;
		g.u1 = (float)(cellX + CELL_PAD + cellInc) / (float)ATLAS_SIZE;
		g.v1 = (float)(cellY + CELL_PAD + boxH) / (float)ATLAS_SIZE;
		g.advanceBase = (float)cellInc;
		g.valid = true;
		return &g;
	}

	static float GetAdvanceForGlyph(const Glyph *g, int16 style)
	{
		float base = g ? g->advanceBase : (float)FONT_PX;
		if (style == 2) // FONT_HEADING
			return base * (26.0f / (float)FONT_PX);
		return base * (32.0f / (float)FONT_PX);
	}

	static float GetAdvance(wchar ch, int16 style)
	{
		return GetAdvanceForGlyph(GetGlyph(ch), style);
	}

	static void PrintChar(float x, float y, const Glyph *g, float scaleX, float scaleY, int16 style, CRGBA color)
	{
		if (!g || x < -64.0f || x > SCREEN_WIDTH || y < -64.0f || y > SCREEN_HEIGHT)
			return;
		if (AtlasDirty)
			FlushAtlas();

		float w = (style == 2)
			? g->advanceBase * (26.0f / (float)FONT_PX) * scaleX
			: g->advanceBase * (32.0f / (float)FONT_PX) * scaleX;
		float h = (style == 2)
			? 32.0f * scaleY * 0.5f
			: 40.0f * scaleY * 0.5f;

		CSprite2d::AddToBuffer(
			CRect(x, y, x + w, y + h),
			color,
			g->u0, g->v0,
			g->u1, g->v0,
			g->u0, g->v1,
			g->u1, g->v1
		);
	}
#else
	struct Glyph;
	static void Initialise() {}
	static void Shutdown() {}
	static float GetAdvanceForGlyph(const Glyph *, int16) { return 28.0f; }
	static float GetAdvance(wchar, int16) { return 28.0f; }
#endif
};

#endif // __GTA_CJKFONT_H__
