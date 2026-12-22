#define WITHD3D
#include "common.h"

#if defined(ACE_SKY_WEATHER) && defined(LIBRW) && defined(RW_D3D9)
#include "main.h"
#include "Timer.h"
#include "SkyFx.h"
#include "custompipes.h"

// Full-screen sky pass. Failure handling follows the ocean shader: resources are created
// lazily, a failure is logged once and retried at most every two seconds, and the caller
// keeps the vanilla background for that frame.

namespace CustomPipes {

enum {
	SKY_AUTO_UNKNOWN,
	SKY_AUTO_LOW,
	SKY_AUTO_HIGH
};

// The vertex shader's own constants start after librw's standard block and lights (c0-c40).
enum {
	SKY_VSLOC_basis = 41,	// right, up, forward
	SKY_PSLOC_first = 1	// c0 is librw's fog colour
};

static void *sky_VS = nil;
static void *sky_PS = nil;
static void *sky_lo_PS = nil;
static void *skyDecl = nil;
static void *skyVB = nil;
static bool s_bSkyRetryPending;
static uint32 s_uSkyCreateFailureTime;
static bool s_bSkyFailureLogged;
static int s_nSkyAutoQuality = SKY_AUTO_UNKNOWN;

static bool
FailSky(const char *operation, HRESULT hr)
{
	if(!s_bSkyFailureLogged){
		debug("SkyShader: %s failed (0x%08lX); keeping the vanilla sky.\n", operation, (unsigned long)hr);
		s_bSkyFailureLogged = true;
	}
	return false;
}

static bool
EnsureSkyResources(void)
{
	using namespace rw::d3d;
	if(s_bSkyRetryPending && CTimer::GetTimeInMillisecondsPauseMode() - s_uSkyCreateFailureTime < 2000U)
		return false;
	s_bSkyRetryPending = false;
	if(!d3ddevice)
		return FailSky("device unavailable", D3DERR_DEVICELOST);
	if(sky_VS && sky_PS && sky_lo_PS && skyDecl && skyVB)
		return true;

	if(sky_VS == nil){
#include "shaders/obj/sky_VS.inc"
		sky_VS = createVertexShader(sky_VS_cso);
	}
	if(sky_PS == nil){
#include "shaders/obj/sky_PS.inc"
		sky_PS = createPixelShader(sky_PS_cso);
	}
	if(sky_lo_PS == nil){
#include "shaders/obj/sky_lo_PS.inc"
		sky_lo_PS = createPixelShader(sky_lo_PS_cso);
	}
	if(skyDecl == nil){
		static rw::d3d9::VertexElement elements[2] = {
			{ 0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
			D3DDECL_END()
		};
		skyDecl = rw::d3d9::createVertexDeclaration(elements);
	}
	if(skyVB == nil){
		// Clip-space triangle strip. Depth is unused: the pass runs with z-test and z-write off.
		static const float quad[4 * 3] = {
			-1.0f,  1.0f, 0.5f,
			 1.0f,  1.0f, 0.5f,
			-1.0f, -1.0f, 0.5f,
			 1.0f, -1.0f, 0.5f
		};
		// Not dynamic, so it lives in the managed pool and survives a device reset.
		skyVB = createVertexBuffer(sizeof(quad), 0, false);
		if(skyVB){
			uint8 *dst = lockVertices(skyVB, 0, 0, D3DLOCK_NOSYSLOCK);
			if(dst){
				memcpy(dst, quad, sizeof(quad));
				unlockVertices(skyVB);
			}else{
				destroyVertexBuffer(skyVB);
				skyVB = nil;
			}
		}
	}
	if(sky_VS == nil || sky_PS == nil || sky_lo_PS == nil || skyDecl == nil || skyVB == nil){
		// Keep whatever was created and rate-limit retries on unsupported devices.
		s_uSkyCreateFailureTime = CTimer::GetTimeInMillisecondsPauseMode();
		s_bSkyRetryPending = true;
		return FailSky("shader, vertex declaration or vertex buffer creation", E_FAIL);
	}
	return true;
}

static bool
SkyAutoQualityIsLow(void)
{
	if(s_nSkyAutoQuality == SKY_AUTO_UNKNOWN){
		// Integrated Intel adapters are fill-rate bound; everything else defaults to high.
		s_nSkyAutoQuality = SKY_AUTO_HIGH;
		IDirect3DDevice9 *device = rw::d3d::d3ddevice;
		IDirect3D9 *d3d = nil;
		if(SUCCEEDED(device->GetDirect3D(&d3d)) && d3d){
			D3DDEVICE_CREATION_PARAMETERS creation;
			D3DADAPTER_IDENTIFIER9 ident;
			if(SUCCEEDED(device->GetCreationParameters(&creation)) &&
			   SUCCEEDED(d3d->GetAdapterIdentifier(creation.AdapterOrdinal, 0, &ident)) &&
			   ident.VendorId == 0x8086)
				s_nSkyAutoQuality = SKY_AUTO_LOW;
			d3d->Release();
		}
	}
	return s_nSkyAutoQuality == SKY_AUTO_LOW;
}

bool
IsSkyLowQuality(int32 quality)
{
	if(quality == CSkyFx::QUALITY_LOW)
		return true;
	if(quality == CSkyFx::QUALITY_HIGH)
		return false;
	return rw::d3d::d3ddevice != nil && SkyAutoQualityIsLow();
}

bool
RenderSkyDome(const SkyDomeParams &p, int32 quality)
{
	if(!EnsureSkyResources())
		return false;

	const bool low = IsSkyLowQuality(quality);

	const float vsC[3 * 4] = {
		// c41: screen right scaled by the horizontal view window
		p.right[0], p.right[1], p.right[2], 0.0f,
		// c42: screen up scaled by the vertical view window
		p.up[0], p.up[1], p.up[2], 0.0f,
		// c43: view direction
		p.forward[0], p.forward[1], p.forward[2], 0.0f
	};
	const float psC[12 * 4] = {
		// c1: skyZenith (w = gradient exponent)
		p.zenith[0], p.zenith[1], p.zenith[2], p.gradientExp,
		// c2: skyHorizon (w = overcast)
		p.horizon[0], p.horizon[1], p.horizon[2], p.overcast,
		// c3: skyFog (w = blend of the whole sky towards the fog colour)
		p.fog[0], p.fog[1], p.fog[2], p.fogBlend,
		// c4: sunDirVis (w = sun visibility)
		p.sunDir[0], p.sunDir[1], p.sunDir[2], p.sunVis,
		// c5: sunHalo (w = strength)
		p.sunHalo[0], p.sunHalo[1], p.sunHalo[2], p.haloStrength,
		// c6: skyMisc (x = star intensity, y = lightning flash)
		p.starIntensity, p.flash, 0.0f, 0.0f,
		// c7: skyFlashDir (w = 1 when a bolt gives the flash a direction)
		p.flashDir[0], p.flashDir[1], p.flashDir[2], p.flashDir[3],
		// c8: cloudPos (w = altitude of the cloud layer)
		p.cloudPos[0], p.cloudPos[1], p.cloudPos[2], p.cloudPos[3],
		// c9: cloudUV (xy = wind offset, z = 1 / tile size, w = 1 / fade distance)
		p.cloudUV[0], p.cloudUV[1], p.cloudUV[2], p.cloudUV[3],
		// c10: cloudCtl (x = threshold, y = softness, z = opacity, w = darkening of thick cloud)
		p.cloudCtl[0], p.cloudCtl[1], p.cloudCtl[2], p.cloudCtl[3],
		// c11: cloudTop
		p.cloudTop[0], p.cloudTop[1], p.cloudTop[2], 0.0f,
		// c12: cloudBottom
		p.cloudBottom[0], p.cloudBottom[1], p.cloudBottom[2], 0.0f
	};

	rw::d3d::setStreamSource(0, skyVB, 0, 3 * sizeof(float));
	rw::d3d::setVertexDeclaration(skyDecl);
	rw::d3d::setVertexShader(sky_VS);
	rw::d3d::setPixelShader(low ? sky_lo_PS : sky_PS);
	// Sampler 0: cloud noise, with the texture's own wrap addressing and trilinear filter.
	rw::d3d::setTexture(0, p.cloudNoise);
	rw::d3d::flushCache();
	IDirect3DDevice9 *device = rw::d3d::d3ddevice;
	HRESULT hr = device->SetVertexShaderConstantF(SKY_VSLOC_basis, vsC, 3);
	if(SUCCEEDED(hr))
		hr = device->SetPixelShaderConstantF(SKY_PSLOC_first, psC, 12);
	if(SUCCEEDED(hr))
		hr = device->DrawPrimitive(D3DPT_TRIANGLESTRIP, 0, 2);

	rw::d3d::setTexture(0, nil);
	rw::d3d::setVertexShader(nil);
	rw::d3d::setPixelShader(nil);
	if(FAILED(hr))
		return FailSky("shader constants or draw", hr);
	s_bSkyFailureLogged = false;
	return true;
}

void
DestroySkyResources(void)
{
	if(rw::d3d::d3ddevice && (skyVB || skyDecl || sky_VS || sky_PS || sky_lo_PS)){
		rw::d3d::setStreamSource(0, nil, 0, 0);
		rw::d3d::setVertexDeclaration(nil);
		rw::d3d::setVertexShader(nil);
		rw::d3d::setPixelShader(nil);
	}
	if(skyVB){
		rw::d3d::destroyVertexBuffer(skyVB);
		skyVB = nil;
	}
	if(sky_VS){
		rw::d3d::destroyVertexShader(sky_VS);
		sky_VS = nil;
	}
	if(sky_PS){
		rw::d3d::destroyPixelShader(sky_PS);
		sky_PS = nil;
	}
	if(sky_lo_PS){
		rw::d3d::destroyPixelShader(sky_lo_PS);
		sky_lo_PS = nil;
	}
	if(skyDecl){
		rw::d3d9::destroyVertexDeclaration(skyDecl);
		skyDecl = nil;
	}
	s_bSkyRetryPending = false;
	s_bSkyFailureLogged = false;
	s_nSkyAutoQuality = SKY_AUTO_UNKNOWN;
}

}
#endif
