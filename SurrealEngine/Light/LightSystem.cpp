
#include "Precomp.h"
#include "LightSystem.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Math/floating.h"
#include "Math/coords.h"
#include "Utils/Random.h"
#include "Engine.h"
#include "Collision/BottomLevel/TraceRayModel.h"
#include <bit>

LightSystem::LightSystem()
{
}

LightSystem::~LightSystem()
{
}

void LightSystem::Tick(float levelTimeElapsed)
{
	AmbientGlowTime = std::fmod(AmbientGlowTime + 0.8f * levelTimeElapsed, 1.0f);
	AmbientGlowAmount = 0.30f + 0.20f * std::sin(radians(AmbientGlowTime * 360.0f));
}

void LightSystem::OnMapLoaded()
{
	engine->Level->Light.FogBalls.clear();
	engine->Level->Light.lmtextures.clear();
	engine->Level->Light.fogtextures.clear();

	std::set<UActor*> lightset;
	for (UActor* light : engine->Level->Model->Lights)
	{
		if (light)
			lightset.insert(light);
	}

	for (UActor* light : lightset)
	{
		if (light->VolumeRadius() != 0)
			engine->Level->Light.FogBalls.push_back(light);
	}
}

size_t LightSystem::GetMemoryUsage() const
{
	size_t total = 0;
	for (const auto& it : lmtextures)
	{
		if (it.second)
			total += it.second->Mip.Data.size() + it.second->StaticLightColors.size() * sizeof(vec3) + sizeof(LightmapTexture);
	}
	for (const auto& it : fogtextures)
	{
		if (it.second.second)
			total += it.second.second->Mip.Data.size() + sizeof(LightmapTexture);
	}
	return total;
}

void LightSystem::FreeMemory()
{
	lmtextures.clear();
	fogtextures.clear();
	FogBalls.clear();
	LightTree.Lights.clear();
	TempDynLightList.clear();
}

void LightSystem::BeginFrame()
{
	FrameCounter++;

	// UE1 gave the animated lights a new look in each frame, at a frame rate of about 30. Each new look builds the
	// lightmaps of all surfaces near the light again. Do not do that more than 30 times per second at a high frame rate.
	constexpr float lightAnimationRate = 30.0f;
	float levelTime = engine->LevelInfo ? engine->LevelInfo->TimeSeconds() : 0.0f;
	bool animateLights = levelTime < LastLightAnimationTime || levelTime - LastLightAnimationTime >= (1.0f / lightAnimationRate) - 0.001f;
	if (animateLights)
		LastLightAnimationTime = levelTime;

	LightTree.Lights.clear();
	for (UActor* actor : engine->Level->Actors)
	{
		if (!actor)
			continue;

		uint8_t lightType = actor->LightType();
		if (lightType == LT_None || actor->LightBrightness() == 0)
			continue;

		// Flicker lights flickered randomly every frame in UE1 but this looks terrible at higher refresh rates.
		// Use an upper cap on how often it will flicker that roughly matches what was probably intended.
		if (lightType == LT_Flicker && actor->Light.NextFlickerTime < actor->Level()->TimeSeconds())
		{
			constexpr float flickerFrameRate = 25.0f;
			actor->Light.NextFlickerTime = actor->Level()->TimeSeconds() + 1.0f / flickerFrameRate;
			actor->Light.FlickerRandom = (RandInt(1) != 0);
		}

		// Lights that pulse and blink, and light effects that animate, get a new look
		bool needsUpdate = animateLights && LightmapBuilder::IsAnimatedLight(actor);

		if (needsUpdate)
			actor->Light.LastUpdate = FrameCounter;

		LightTree.Lights.push_back(actor);
	}
	LightTree.CreateTLAS();
}

// As the function in Render.dll of Deus Ex that collects the lights of an actor
void LightSystem::UpdateLightList(UActor* actor)
{
	auto& touching = actor->TouchingLights;
	if (touching.KeepList)
		return;

	if (actor->bUnlit())
	{
		touching.List.clear();
		touching.NeedsUpdate = true;
		return;
	}

	vec3 location = actor->Location();
	vec3 extents = actor->BspInfo.BoundingBox.extents();

	// Find the lights in range each time. A light can appear, move, change or go away near an actor that stands still:
	// a conversation adds two lights in front of the speakers.
	TempActorLights.clear();
	uint64_t lightSet = 0;
	LightTree.CollectLights(location, std::max(extents.x, std::max(extents.y, extents.z)));
	for (UActor* light : LightTree.CollectedLights)
	{
		if (light->bCorona() || light->bSpecialLit() != actor->bSpecialLit())
			continue;

		float radius = light->WorldLightRadius();
		vec3 lightLocation = light->Location();
		vec3 L = lightLocation - location;
		float distsqr = dot(L, L);
		if (distsqr >= radius * radius)
			continue;

		float brightness = light->LightBrightness() * (1.0f - std::sqrt(distsqr) / radius);
		TempActorLights.push_back({ light, brightness });

		// The order of the lights in the tree can change, so the checksum does not depend on it
		uint64_t hash = (uint64_t)(uintptr_t)light;
		for (float v : { lightLocation.x, lightLocation.y, lightLocation.z, brightness })
			hash = (hash ^ std::bit_cast<uint32_t>(v)) * 0x9E3779B97F4A7C15ULL;
		lightSet += hash ^ (hash >> 32);
	}

	// The line checks are slow. Do them only after a change.
	if (!touching.NeedsUpdate && touching.Location == location && touching.LightSet == lightSet)
		return;

	touching.NeedsUpdate = false;
	touching.Location = location;
	touching.LightSet = lightSet;
	touching.List.clear();

	// A mesh uses only the first lights of the list, so the strongest lights come first
	std::stable_sort(TempActorLights.begin(), TempActorLights.end(), [](const auto& a, const auto& b) { return a.second > b.second; });

	for (const auto& [light, brightness] : TempActorLights)
	{
		// The original does no line check for a movable light. For the other lights, only the level geometry blocks the
		// light. A mover (a door) does not.
		bool alwaysVisible = !light->bStatic() && light->bMovable();
		if (alwaysVisible || !IsBlockedByLevel(light->Location(), location))
			touching.List.push_back(light);
	}
}

bool LightSystem::IsBlockedByLevel(const vec3& from, const vec3& to)
{
	dvec3 origin = to_dvec3(from);
	dvec3 direction = to_dvec3(to) - origin;
	double distance = length(direction);
	if (distance < 0.01)
		return false;

	TraceRayModel trace;
	return trace.TraceAnyHit(engine->Level->Model, origin, 0.01, direction * (1.0 / distance), distance + 1.0, true);
}

void LightSystem::SetLevel(ULevel* level)
{
	Level = level;
}
