#define WITHD3D
#include "common.h"

#if defined(ACE_GRASS) && defined(LIBRW) && defined(RW_D3D9)
#include "Timer.h"
#include "custompipes.h"

// Grass tuft pass. Failure handling follows the sky and ocean shaders: resources are created
// lazily, a failure is logged once and retried at most every two seconds.

namespace CustomPipes {

enum {
	GRASS_VSLOC_first = 41	// after librw's standard block and lights (c0-c40)
};

static void *grass_VS = nil;
static void *grass_PS = nil;
static void *grassDecl = nil;
static void *grassIB = nil;
static int32 s_nGrassIBQuads;
static bool s_bGrassRetryPending;
static uint32 s_uGrassFailureTime;
static bool s_bGrassFailureLogged;

static bool
EnsureGrassResources(int32 maxQuads)
{
	using namespace rw::d3d;
	if(s_bGrassRetryPending && CTimer::GetTimeInMillisecondsPauseMode() - s_uGrassFailureTime < 2000U)
		return false;
	s_bGrassRetryPending = false;
	if(!d3ddevice || maxQuads <= 0 || maxQuads * 4 > 65536)
		return false;

	if(grass_VS == nil){
#include "shaders/obj/grass_VS.inc"
		grass_VS = createVertexShader(grass_VS_cso);
	}
	if(grass_PS == nil){
#include "shaders/obj/grass_PS.inc"
		grass_PS = createPixelShader(grass_PS_cso);
	}
	if(grassDecl == nil){
		static rw::d3d9::VertexElement elements[6] = {
			{ 0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
			{ 0, (uint16)offsetof(GrassVertex, prelit), D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 0 },
			{ 0, (uint16)offsetof(GrassVertex, tint), D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 1 },
			{ 0, (uint16)offsetof(GrassVertex, u), D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 },
			{ 0, (uint16)offsetof(GrassVertex, offset), D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 1 },
			D3DDECL_END()
		};
		grassDecl = rw::d3d9::createVertexDeclaration(elements);
	}
	if(grassIB && s_nGrassIBQuads < maxQuads){
		setIndices(nil);
		destroyIndexBuffer(grassIB);
		grassIB = nil;
	}
	if(grassIB == nil){
		// Shared by every cell: quad n uses vertices 4n..4n+3. Not dynamic, so it is managed.
		grassIB = createIndexBuffer(maxQuads * 6 * sizeof(uint16), false);
		if(grassIB){
			uint16 *idx = lockIndices(grassIB, 0, 0, 0);
			if(idx){
				for(int32 q = 0; q < maxQuads; q++, idx += 6){
					const uint16 base = (uint16)(q * 4);
					idx[0] = base; idx[1] = base + 1; idx[2] = base + 2;
					idx[3] = base; idx[4] = base + 2; idx[5] = base + 3;
				}
				unlockIndices(grassIB);
				s_nGrassIBQuads = maxQuads;
			}else{
				destroyIndexBuffer(grassIB);
				grassIB = nil;
			}
		}
	}
	if(grass_VS == nil || grass_PS == nil || grassDecl == nil || grassIB == nil){
		s_uGrassFailureTime = CTimer::GetTimeInMillisecondsPauseMode();
		s_bGrassRetryPending = true;
		if(!s_bGrassFailureLogged){
			debug("Grass: shader, vertex declaration or index buffer creation failed; no grass tufts.\n");
			s_bGrassFailureLogged = true;
		}
		return false;
	}
	return true;
}

void*
CreateGrassCellBuffer(const GrassVertex *verts, int32 numVerts)
{
	using namespace rw::d3d;
	if(!d3ddevice || verts == nil || numVerts <= 0)
		return nil;
	const uint32 bytes = numVerts * sizeof(GrassVertex);
	void *buffer = createVertexBuffer(bytes, 0, false);
	if(buffer == nil)
		return nil;
	uint8 *dst = lockVertices(buffer, 0, 0, D3DLOCK_NOSYSLOCK);
	if(dst == nil){
		destroyVertexBuffer(buffer);
		return nil;
	}
	memcpy(dst, verts, bytes);
	unlockVertices(buffer);
	return buffer;
}

void
DestroyGrassCellBuffer(void *buffer)
{
	if(buffer)
		rw::d3d::destroyVertexBuffer(buffer);
}

bool
BeginGrass(const GrassFrameParams &p, int32 maxQuadsPerCell)
{
	using namespace rw::d3d;
	if(p.tuft == nil || !EnsureGrassResources(maxQuadsPerCell))
		return false;

	const float c[5 * 4] = {
		p.eye[0], p.eye[1], p.eye[2], p.eye[3],
		p.wind[0], p.wind[1], p.wind[2], p.wind[3],
		p.fade[0], p.fade[1], p.fade[2], p.fade[3],
		p.light[0], p.light[1], p.light[2], p.light[3],
		p.pusher[0], p.pusher[1], p.pusher[2], p.pusher[3]
	};
	uploadMatrices();	// vertices are already in world space
	setVertexDeclaration(grassDecl);
	setIndices(grassIB);
	setVertexShader(grass_VS);
	setPixelShader(grass_PS);
	setTexture(0, p.tuft);
	d3ddevice->SetVertexShaderConstantF(GRASS_VSLOC_first, c, 5);
	return true;
}

void
DrawGrassCell(void *buffer, int32 numQuads)
{
	using namespace rw::d3d;
	if(buffer == nil || numQuads <= 0 || numQuads > s_nGrassIBQuads)
		return;
	setStreamSource(0, buffer, 0, sizeof(GrassVertex));
	flushCache();
	d3ddevice->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, numQuads * 4, 0, numQuads * 2);
}

void
EndGrass(void)
{
	rw::d3d::setVertexShader(nil);
	rw::d3d::setPixelShader(nil);
}

void
DestroyGrassResources(void)
{
	using namespace rw::d3d;
	if(d3ddevice && (grass_VS || grass_PS || grassDecl || grassIB)){
		setStreamSource(0, nil, 0, 0);
		setIndices(nil);
		setVertexDeclaration(nil);
		setVertexShader(nil);
		setPixelShader(nil);
	}
	if(grassIB)
		destroyIndexBuffer(grassIB);
	if(grass_VS)
		destroyVertexShader(grass_VS);
	if(grass_PS)
		destroyPixelShader(grass_PS);
	if(grassDecl)
		rw::d3d9::destroyVertexDeclaration(grassDecl);
	grassIB = nil;
	grass_VS = grass_PS = grassDecl = nil;
	s_nGrassIBQuads = 0;
	s_bGrassRetryPending = false;
	s_bGrassFailureLogged = false;
}

}
#endif
