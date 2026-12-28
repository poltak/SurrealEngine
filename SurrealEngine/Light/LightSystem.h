#pragma once

#include "Math/vec.h"
#include "LightActorTree.h"
#include "LightmapBuilder.h"
#include "Packages/Engine/Resources/Textures/UBitmap.h"
#include <unordered_map>
#include <list>

#ifdef USE_SSE2
#include <immintrin.h>
#endif

class ULevel;
class UActor;
class CollisionHitList;
class CollisionHit;
struct TextureInfo;
class UMover;

struct LightmapTexture
{
	TextureFormat Format;
	UnrealMipmap Mip;
	int LastStaticUpdate = -1;
	int LastDynamicUpdate = -1;
	Array<vec3> StaticLightColors;

	// Where the texels are in the world, and a checksum of the dynamic lights that are in the lightmap
	LightmapTexelGrid Grid;
	uint64_t DynamicLightSet = 0;

	// A checksum of the baked lights that are not animated. StaticLightColors has the light of these lights.
	uint64_t SteadyLightSet = 0;
};

class VertexLight
{
public:
	vec3 GetVertexLight(const vec3& location, const vec3& normal, bool unlit, bool twosided)
	{
		vec3 dynamicLight(0.0f);
		if (!unlit)
		{
			for (int i = 0, count = NumLights; i < count; i++)
			{
				vec3 L = Lights[i].Location - location;

				float lensqr = dot(L, L);
				float distsqr = lensqr * Lights[i].InvRadiusSquared;
				if (distsqr < 1.0f)
				{
					// The formula of the function in Render.dll of Deus Ex that lights a vertex
					L *= 1.0f / std::sqrt(lensqr);
					float d = dot(L, normal);
					if (twosided)
						d = std::abs(d);
					float attenuation = std::max((1.0f + d) * (1.0f + d) - 1.5f, 0.0f);

					// A highlight where the surface reflects the light to the camera. It also gives a bright edge to a
					// mesh in front of a light.
					vec3 view = location - CameraLocation;
					float reflection = dot(L - normal * (2.0f * dot(L, normal)), view);
					if (reflection > 0.0f)
						attenuation += 6.0f * reflection * reflection / dot(view, view);

					attenuation *= 1.0f - std::sqrt(distsqr);
					dynamicLight += Lights[i].Color * attenuation;
				}

			}
			dynamicLight *= ScaleGlow;
		}
		else
		{
			dynamicLight = vec3(0.5f);
		}

		// Clamp final result and make it all brighter to match lightmaps
		vec3 color = (AmbientColor + dynamicLight) * 3.0f;
		color.r = std::min(color.r, 1.0f);
		color.g = std::min(color.g, 1.0f);
		color.b = std::min(color.b, 1.0f);
		return color;
	}

	vec4 GetVertexFog(const vec3& location)
	{
		vec4 color(0.0f);
		if (NumFogBalls == 0)
			return color;
#ifndef NOFOG
		vec3 view = CameraLocation;
		vec3 rayDirection = location - view;
#ifndef NOSSE
		float depth = _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(dot(rayDirection, rayDirection))));
#else
		float depth = std::sqrt(dot(rayDirection, rayDirection));
#endif
		rayDirection *= (1.0f / depth);

		for (int i = 0, count = NumFogBalls; i < count; i++)
		{
			float fogamount = SphereDensity(view, rayDirection, FogBalls[i].lightpos, FogBalls[i].radius, depth) * FogBalls[i].brightness;
			float alpha = std::min(fogamount * FogBalls[i].fog, 1.0f);
			float invalpha = 1.0f - alpha;
			color.r = FogBalls[i].fogcolor.r * fogamount + color.r * invalpha;
			color.g = FogBalls[i].fogcolor.g * fogamount + color.g * invalpha;
			color.b = FogBalls[i].fogcolor.b * fogamount + color.b * invalpha;
			color.a = std::min(color.a + alpha, 1.0f);
		}
#endif
		return color;
	}

	static float SphereDensity(const vec3& rayOrigin, const vec3& rayDirection, const vec3& sphereCenter, float sphereRadius, float dbuffer)
	{
		// normalize the problem to the canonical sphere
		float rcp_radius = 1.0f / sphereRadius;
		float ndbuffer = dbuffer * rcp_radius;
		//vec3 rc = (rayOrigin - sphereCenter) * rcp_radius;
		float rc_x = (rayOrigin.x - sphereCenter.x) * rcp_radius;
		float rc_y = (rayOrigin.y - sphereCenter.y) * rcp_radius;
		float rc_z = (rayOrigin.z - sphereCenter.z) * rcp_radius;

		// find intersection with sphere
		float b = rayDirection.x * rc_x + rayDirection.y * rc_y + rayDirection.z * rc_z; // dot(rayDirection, rc)
		float c = rc_x * rc_x + rc_y * rc_y + rc_z * rc_z - 1.0f; // dot(rc, rc) - 1.0f
		float h = b * b - c;

		// not intersecting
		if (h < 0.0f) return 0.0f;

#ifndef NOSSE
		h = _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(h)));
#else
		h = std::sqrt(h);
#endif

		//return h*h*h;

		float t1 = -b - h;
		float t2 = -b + h;

		// not visible (behind camera or behind ndbuffer)
		if (t2 < 0.0f || t1 > ndbuffer) return 0.0f;

		// clip integration segment from camera to ndbuffer
		t1 = std::max(t1, 0.0f);
		t2 = std::min(t2, ndbuffer);

		// analytical integration of an inverse squared density
		float i1 = -(c * t1 + b * t1 * t1 + t1 * t1 * t1 * (1.0f / 3.0f));
		float i2 = -(c * t2 + b * t2 * t2 + t2 * t2 * t2 * (1.0f / 3.0f));
		return (i2 - i1) * (3.0f / 4.0f);
	}

	// Light:

	vec3 AmbientColor;
	float ScaleGlow;
	enum { MaxLights = 8, MaxFogBalls = 4 };
	struct Light
	{
		vec3 Location;
		float InvRadiusSquared;
		vec3 Color;
	} Lights[MaxLights];
	int NumLights;

	// Fog:

	vec3 CameraLocation;
	struct FogBall
	{
		vec3 fogcolor;
		float brightness;
		float fog;
		float radius;
		vec3 lightpos;
	} FogBalls[MaxFogBalls];
	int NumFogBalls;
};

class LightSystem
{
public:
	LightSystem();
	~LightSystem();

	void Tick(float levelTimeElapsed);

	void OnMapLoaded();

	// The memory of the lightmaps and fog maps in this cache, in bytes
	size_t GetMemoryUsage() const;

	// Frees the lightmaps and fog maps. The engine calls this for a level that it leaves.
	void FreeMemory();

	void BeginFrame();
	void UpdateLightList(UActor* actor);

	void SetLevel(ULevel* level);

	TextureInfo GetMoverLightmap(UMover* mover, const Poly& poly, UZoneInfo* zoneActor, UModel* model);
	TextureInfo GetLevelLightmap(BspSurface& surface, UZoneInfo* zoneActor, UModel* model);

	TextureInfo GetMoverFogmap(UMover* mover, const Poly& poly, UZoneInfo* zoneActor, UModel* model);
	TextureInfo GetLevelFogmap(BspSurface& surface, UZoneInfo* zoneActor, UModel* model);

	void InitVertexLight(VertexLight& vertexlight, UActor* actor, UZoneInfo* zoneActor);

private:
	TextureInfo GetLightmap(UModel* model, int lightmapIndex, const Coords& coords, UZoneInfo* zoneActor, const vec3& worldLocation, float radius, UMover* mover, bool specialLit);
	TextureInfo GetFogmap(UModel* model, int lightmapIndex, const Coords& coords, UZoneInfo* zoneActor);
	void CheckLight(UActor* light);
	bool IsBlockedByLevel(const vec3& from, const vec3& to);
	void UpdateFogmapTexture(uint32_t* texels, UModel* model, const Coords& mapCoords, int lightMap, UZoneInfo* zoneActor);

	ULevel* Level = nullptr;

	LightmapBuilder Builder;
	std::map<uint64_t, std::unique_ptr<LightmapTexture>> lmtextures;
	std::map<uint64_t, std::pair<int, std::unique_ptr<LightmapTexture>>> fogtextures;
	Array<UActor*> FogBalls;
	int FrameCounter = 0;
	int LightmapCheckCounter = 0;
	int NextMoverID = 1;

	float AmbientGlowTime = 0.0f;
	float AmbientGlowAmount = 0.0f;

	// The level time of the last step of the animated lights
	float LastLightAnimationTime = -1.0f;

	Array<UActor*> TempDynLightList;
	Array<std::pair<UActor*, float>> TempActorLights; // The lights in range of an actor, with the brightness at its place
	LightActorTree LightTree;
};
