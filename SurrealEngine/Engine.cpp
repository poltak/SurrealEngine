
#include "Precomp.h"
#include "Engine.h"
#include "Utils/Random.h"
#include "Utils/CommandLine.h"
#include "Harness.h"
#include "DevLoader.h"
#include "Input/GamepadInput.h"
#include "Utils/File.h"
#include "Utils/StrTools.h"
#include "Utils/SHA1Sum.h"
#include "Render/RenderSubsystem.h"
#include "Package/PackageManager.h"
#include "Package/ObjectStream.h"
#include "Packages/Core/UClass.h"
#include "Packages/Core/UFunction.h"
#include "Packages/Core/USubsystem.h"
#include "Packages/Core/Properties/UObjectProperty.h"
#include "Packages/Core/Properties/UClassProperty.h"
#include "Packages/Core/Properties/UStringProperty.h"
#include "Packages/Core/Properties/UFloatProperty.h"
#include "Packages/Core/Properties/UIntProperty.h"
#include "Packages/Engine/UClient.h"
#include "Packages/Engine/UConsole.h"
#include "Packages/Engine/UViewport.h"
#include "Packages/Engine/UCanvas.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Actors/Info/UGameInfo.h"
#include "Packages/Engine/Actors/Info/UZoneInfo.h"
#include "Packages/Engine/Actors/Info/UPlayerReplicationInfo.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Packages/Engine/Resources/Level/UPolys.h"
#include "Packages/Engine/Resources/UFont.h"
#include "Packages/Engine/Resources/Mesh/USkeletalMesh.h"
#include "Packages/Engine/Resources/Textures/UTexture.h"
#include "Packages/Engine/Resources/UMusic.h"
#include "Packages/Engine/Resources/USound.h"
#include "Packages/Engine/USurrealClient.h"
#include "Packages/Engine/Subsystems/UGameEngine.h"
#include "Packages/Engine/Subsystems/USurrealRenderDevice.h"
#include "Packages/Engine/Subsystems/USurrealAudioDevice.h"
#include "Packages/Engine/Subsystems/USurrealNetworkDevice.h"
#include "Packages/Extension/UPlayerPawnExt.h"
#include "Packages/Extension/Flags/UFlag.h"
#include "Packages/Extension/Flags/UFlagBase.h"
#include "Packages/Extension/Windows/UGC.h"
#include "Packages/Extension/Windows/TabGroup/URootWindow.h"
#include "Packages/ConSys/UConItem.h"
#include "Packages/ConSys/UConversation.h"
#include "Packages/ConSys/UConversationList.h"
#include "Packages/ConSys/UConversationMissionList.h"
#include "Packages/ConSys/Events/UConEvent.h"
#include "Packages/ConSys/Events/UConEventTransferObject.h"
#include "Packages/ConSys/Events/UConEventCheckObject.h"
#include "Packages/DeusEx/UDeusExLevelInfo.h"
#include "Packages/DeusEx/DeusExTravel.h"
#include "Packages/DeusEx/UDeusExSaveInfo.h"
#include "ObjectTravelInfo.h"
#include "Math/quaternion.h"
#include "Math/FrustumPlanes.h"
#include "GameWindow.h"
#include "RenderDevice/RenderDevice.h"
#include "VM/Frame.h"
#include "VM/ScriptCall.h"
#include "Video/VideoPlayer.h"
#include "Utils/Convert.h"
#include <chrono>
#include <set>

Engine* engine = nullptr;

Engine::Engine(GameLaunchInfo launchinfo) : LaunchInfo(launchinfo)
{
	engine = this;

	packages = std::make_unique<PackageManager>(LaunchInfo);

	unsigned int randomSeed = (unsigned int)std::time(nullptr);
	if (Harness::Get().Seed >= 0)
		randomSeed = (unsigned int)Harness::Get().Seed;
	std::srand(randomSeed);
	SeedRandom(randomSeed);

	auto transientpkg = packages->GetTransientPackage();
	auto enginepkg = packages->GetPackage("Engine");
	gameengine = UObject::Cast<UGameEngine>(transientpkg->NewObject("gameengine", enginepkg->GetClass("GameEngine"), ObjectFlags::Transient));
	audiodev = UObject::Cast<USurrealAudioDevice>(transientpkg->NewObject("audiodev", enginepkg->GetClass("SurrealAudioDevice"), ObjectFlags::Transient));
	renderdev = UObject::Cast<USurrealRenderDevice>(transientpkg->NewObject("renderdev", enginepkg->GetClass("SurrealRenderDevice"), ObjectFlags::Transient));
	netdev = UObject::Cast<USurrealNetworkDevice>(transientpkg->NewObject("netdev", enginepkg->GetClass("SurrealNetworkDevice"), ObjectFlags::Transient));
	client = UObject::Cast<USurrealClient>(transientpkg->NewObject("client", enginepkg->GetClass("SurrealClient"), ObjectFlags::Transient));
	viewport = UObject::Cast<UViewport>(transientpkg->NewObject("viewport", enginepkg->GetClass("Viewport"), ObjectFlags::Transient));
	canvas = UObject::Cast<UCanvas>(transientpkg->NewObject("canvas", enginepkg->GetClass("Canvas"), ObjectFlags::Transient));
	DefaultTexture = UObject::Cast<UTexture>(packages->GetPackage("Engine")->GetUObject("Texture", "DefaultTexture"));

	floatprop = GC::Alloc<UFloatProperty>(NameString(), nullptr, ObjectFlags::NoFlags);
	stringprop = GC::Alloc<UStringProperty>(NameString(), nullptr, ObjectFlags::NoFlags);

	if (LaunchInfo.IsDeusEx())
	{
		auto extpkg = packages->GetPackage("Extension");
		deusExPackage = packages->GetPackage("DeusEx");
		dxgc = UObject::Cast<UGC>(transientpkg->NewObject("gc", extpkg->GetClass("GC"), ObjectFlags::Transient));
		dxgc->Canvas() = canvas;
		dxSaveInfo = UObject::Cast<UDXSaveInfo>(transientpkg->NewObject("DeusExSaveInfo", deusExPackage->GetClass("DeusExSaveInfo"), ObjectFlags::Transient));
		dxConMissionList = UObject::Cast<UConversationMissionList>(packages->GetPackage("DeusExConText")->GetUObject("ConversationMissionList", "ConMissionList"));
	}

	std::string consolestr = packages->GetIniValue("system", "Engine.Engine", "Console");
	std::string consolepkg = consolestr.substr(0, consolestr.find('.'));
	std::string consolecls = consolestr.substr(consolestr.find('.') + 1);
	console = UObject::Cast<UConsole>(transientpkg->NewObject("console", packages->GetPackage(consolepkg)->GetClass(consolecls), ObjectFlags::Transient));

	console->Viewport() = viewport;
	canvas->Viewport() = viewport;
	viewport->Console() = console;
}

Engine::~Engine()
{
	if (audiodev)
		audiodev->ShutdownDevice();

	Logger::Get()->SaveLogAsPlaintext((Directory::localAppData() / "SurrealEngine/SE-Log-LastRun.txt").string());

	engine = nullptr;
}


static bool HarnessNoGrab()
{
	return Harness::Get().NoGrab;
}

void Engine::Run()
{
	LogMessage("Game: " + LaunchInfo.gameName + " (Version: " + LaunchInfo.gameVersionString + ")");
	LoadEngineSettings();
	LogMessage("Loaded Engine settings");
	LoadKeybindings();
	LogMessage("Loaded key bindings");
	LogGamePackageSHA1Sums();

	OpenWindow();
	Harness::Get().SettleWindowSize(this);

	if (packages->MissingSESystemIni())
	{
		// First start: add the missing Subsystem entries to the ini of the engine, with the values of the game ini.
		// Do it now and not at the end. A script can change a value for a short time, for example the intro of
		// Deus Ex with SetInstantSoundVolume, and such a value must not go to the ini.
		client->SaveConfig();
		audiodev->SaveConfig();
		renderdev->SaveConfig();
	}

	audiodev->InitDevice();
	render = std::make_unique<RenderSubsystem>(window->GetRenderDevice());

	if (engine->LaunchInfo.ue1Version > 219 && !client->StartupFullscreen)
		viewport->bWindowsMouseAvailable() = true;

	if (!HarnessNoGrab())
		window->LockCursor();

	if (packages->IsKlingonHonorGuard())
	{
		PlayAVI({ "playavi", "INTRO.AVI", "N" });
	}

	if (!LaunchInfo.noEntryMap)
		LoadEntryMap();

	DevLoader::Get().BeforeFirstMap(this);

	if (LaunchInfo.url.empty())
		LoadMap(GetDefaultURL(packages->GetIniValue("system", "URL", "LocalMap")));
	else
		LoadMap(UnrealURL(GetDefaultURL(packages->GetIniValue("system", "URL", "LocalMap")), LaunchInfo.url));

	LoginPlayer();

	auto objprop = GC::Alloc<UObjectProperty>(NameString(), nullptr, ObjectFlags::NoFlags);
	auto vecprop = GC::Alloc<UStructProperty>(NameString(), nullptr, ObjectFlags::NoFlags);
	auto rotprop = GC::Alloc<UStructProperty>(NameString(), nullptr, ObjectFlags::NoFlags);

	bool firstCall = true;

	float currentZoneTimeDilation = 1.0f; // Unreal 227 allows zones to specify their own time dilations

	while (!quit)
	{
		// Main game loop should consist of these 4 steps:
		// Tick everything
		// Render the scene
		// Check if there is a request to save the game: save the game if that's the case
		// Check if there is a new map to load (next level, saved game etc.): load it if that's the case

		// Tick everything
		if (LaunchInfo.IsUnreal1_227())
			currentZoneTimeDilation = viewport->Actor()->PlayerReplicationInfo()->PlayerZone()->ZoneTimeDilation();

		float realTimeElapsed = CalcTimeElapsed();
		float entryLevelElapsed = EntryLevel ? realTimeElapsed * clamp(EntryLevelInfo->TimeDilation() * currentZoneTimeDilation, 0.0025f, 25.0f) : 0.0f;
		float levelElapsed = realTimeElapsed * clamp(LevelInfo->TimeDilation() * currentZoneTimeDilation, 0.0025f, 25.0f);

		TotalTime += realTimeElapsed;

		if (EntryLevel)
			EntryLevelInfo->TimeSeconds() += entryLevelElapsed;
		LevelInfo->TimeSeconds() += levelElapsed;
		Logger::Get()->SetTimeSeconds(LevelInfo->TimeSeconds());

		// Update the time fields
		std::time_t now = std::time(nullptr);
		std::tm* timedesc = std::localtime(&now);

		LevelInfo->Year() = timedesc->tm_year;
		LevelInfo->Month() = timedesc->tm_mon;
		LevelInfo->Day() = timedesc->tm_mday;
		LevelInfo->DayOfWeek() = timedesc->tm_wday;
		LevelInfo->Hour() = timedesc->tm_hour;
		LevelInfo->Minute() = timedesc->tm_min;
		LevelInfo->Second() = timedesc->tm_sec;
		LevelInfo->Millisecond() = 0; // No timedesc equivalent for LevelInfo->Millisecond()

		Harness::Get().Tick(this);
		DevLoader::Get().Tick(this);

		UpdateInput(realTimeElapsed);

		SetPause(!LevelInfo->Pauser().empty());

		// Do NOT pause this Tick event otherwise some messages will stay on screen forever.
		CallEvent(console, EventName::Tick, { ExpressionValue::FloatValue(levelElapsed) });

		// To do: set these to true if the frame rate is too low
		if (LaunchInfo.ue1Version >= 436)
		{
			LevelInfo->bDropDetail() = false;
			LevelInfo->bAggressiveLOD() = false;
		}

		if (EntryLevel)
			EntryLevel->Tick(entryLevelElapsed, m_GamePaused);

		// Deus Ex: as ULevel::Tick in Engine.dll, the actors get 0.4 seconds at most for one tick, so a frame that
		// took long does not give one large step. The level time above goes on by the full time. The original also
		// gives 0.005 seconds at least, which makes the game too fast above 200 frames per second. That part is left out.
		Level->Tick(LaunchInfo.IsDeusEx() ? std::min(levelElapsed, 0.4f) : levelElapsed, m_GamePaused);

		if (dxRootWindow)
		{
			UWindow::WindowsTickOffset += levelElapsed;
			dxRootWindow->Tick(levelElapsed); // Should this maybe be realTimeElapsed?
		}

		// To do: improve CallEvent so parameter passing isn't this painful
		UFunction* funcPlayerCalcView = viewport->Actor() ? FindEventFunction(viewport->Actor(), "PlayerCalcView") : nullptr;
		if (funcPlayerCalcView)
		{
			vecprop->Struct = UObject::Cast<UStructProperty>(funcPlayerCalcView->Properties[1])->Struct;
			rotprop->Struct = UObject::Cast<UStructProperty>(funcPlayerCalcView->Properties[2])->Struct;
			CameraActor = viewport->Actor();
			CameraLocation = viewport->Actor()->Location();
			CameraRotation = viewport->Actor()->Rotation();
			CameraFovAngle = viewport->Actor()->FovAngle();
			CallEvent(viewport->Actor(), EventName::PlayerCalcView, {
				ExpressionValue::Variable(&CameraActor, objprop),
				ExpressionValue::Variable(&CameraLocation, vecprop),
				ExpressionValue::Variable(&CameraRotation, rotprop)
				});
		}

		UpdateAudio(realTimeElapsed);

		viewport->SetViewportRect(0, 0, engine->window->GetPixelWidth(), engine->window->GetPixelHeight());
		render->DrawGame(levelElapsed);

		// Save the game if there is a request for it
		if (SaveGameInfo.SaveGameSlot != DONT_SAVE_GAME)
		{
			SaveGameToSlot(SaveGameInfo.SaveGameSlot, SaveGameInfo.SaveGameDescription);

			SaveGameInfo.SaveGameSlot = DONT_SAVE_GAME;
			SaveGameInfo.SaveGameDescription.clear();
		}

		// Check if there is a new map to load
		if (!LevelInfo->NextURL().empty())
		{
			LevelInfo->NextSwitchCountdown() -= levelElapsed;
			if (LevelInfo->NextSwitchCountdown() <= 0.0f)
			{
				// LoginPlayer only transfers travel actors when ClientTravelInfo.TravelType is
				// TRAVEL_Relative, and TravelType is otherwise assigned only in ClientTravel. These
				// NextURL routes never go through ClientTravel, so without setting it here they
				// inherit whatever the last ClientTravel left behind (or TRAVEL_Absolute, the
				// default) - which silently discarded the inventory the bNextItems branch exists
				// specifically to carry. State the intent explicitly on each branch instead of
				// depending on leftover state.
				if (UnrealURL(LevelInfo->NextURL()).HasOption("restart"))
				{
					// Passes the level's own TravelInfo back in, so it means to preserve it.
					ClientTravelInfo.TravelType = ETravelType::TRAVEL_Relative;
					LoadMap(LevelInfo->URL, Level->TravelInfo);
					LoginPlayer();
				}
				else if (LevelInfo->bNextItems())
				{
					ClientTravelInfo.TravelType = ETravelType::TRAVEL_Relative;
					LoadMap(UnrealURL(LevelInfo->URL, LevelInfo->NextURL()), CreateTravelInfo(true));
					LoginPlayer();
				}
				else
				{
					// Deliberately carries nothing - it passes no travel info at all.
					ClientTravelInfo.TravelType = ETravelType::TRAVEL_Absolute;
					LoadMap(UnrealURL(LevelInfo->URL, LevelInfo->NextURL()), {});
					LoginPlayer();
				}
			}
		}

		// Deus Ex has its own rules for a travel: save games, and map states that stay in a mission
		if (LaunchInfo.IsDeusEx() && !ClientTravelInfo.URL.Empty())
			DXBrowse();

		if (ClientTravelInfo.URL.HasOption("restart"))
		{
			LoadMap(LevelInfo->URL, Level->TravelInfo);
			LoginPlayer();
		}

		if (ClientTravelInfo.URL.HasOption("load"))
		{
			UnrealURL url(ClientTravelInfo.URL);
			LoadFromSaveFile(url);
			PossessSavedPlayer();
		}

		if (!ClientTravelInfo.URL.Map.empty())
		{
			// To do: need to do something about that travel type and transfering of items

			UnrealURL url(ClientTravelInfo.URL);
			LogMessage("Client travel to " + url.ToString());
			LoadMap(url, CreateTravelInfo(ClientTravelInfo.TransferItems));
			LoginPlayer();
		}
	}

	LogMessage("Shutting down...");
	window->UnlockCursor();

	// Keep the full screen state for the next start. The player can change it with the green button of the window,
	// the View menu and Control-Command-F, and not only with the setting of the game.
	int harnessWidth = 0, harnessHeight = 0;
	if (LaunchInfo.ue1Version > 219 && !Harness::Get().GetWindowSize(harnessWidth, harnessHeight))
		client->SetPropertyFromString("StartupFullscreen", window->IsFullscreen() ? "True" : "False");

	LogMessage("Saving configurations...");
	packages->SetIniValue("System", "Engine.SurrealWindowSystem", "WindowSystem", windowingSystemName);
	packages->SaveAllIniFiles();

	LogMessage("Closing window...");
	CloseWindow();
}

void Engine::PlayAVI(const Array<std::string>& args)
{
	if (args.size() < 3)
		return;

	// What did KHG request?
	std::string buildup, breakdown, video;
	if (args.size() > 4 && args[2] == "C")
	{
		buildup = args[1];
		video = args[3];
		breakdown = "breakdn.avi";
	}
	else if (args.size() > 3 && args[2] == "Y")
	{
		buildup = "buildup.avi";
		video = args[1];
		breakdown = "breakdn.avi";
	}
	else
	{
		video = args[1];
	}

	playingAvi = true;
	skipAvi = false;

	try
	{
		// Load the videos

		std::unique_ptr<VideoPlayer> buildupPlayer, videoPlayer, breakdownPlayer;
		if (!buildup.empty())
			buildupPlayer = VideoPlayer::Create(packages->GetVideoFilename(buildup));
		if (!video.empty())
			videoPlayer = VideoPlayer::Create(packages->GetVideoFilename(video));
		if (!breakdown.empty())
			breakdownPlayer = VideoPlayer::Create(packages->GetVideoFilename(breakdown));

		CalcTimeElapsed(); // Reset so load time doesn't affect playback

		UnrealMipmap* background = nullptr;
		if (buildupPlayer)
		{
			background = PlayVideo(buildupPlayer.get(), nullptr);
			if (!background)
			{
				CalcTimeElapsed();
				return;
			}

			// Cut a hole in the background image
			uint32_t* pixels = (uint32_t*)background->Data.data();
			int w = background->Width;
			int h = background->Height;

			ivec2 v0 = { 232, 125 };
			ivec2 v1 = { 161, 246 };
			ivec2 v2 = { 406, 125 };
			ivec2 v3 = { 475, 246 };
			ivec2 v4 = { 258, 125 };
			ivec2 v5 = { 270, 144 };
			ivec2 v6 = { 380, 125 };
			ivec2 v7 = { 368, 144 };
			ivec2 v8 = { 210, 327 };
			ivec2 v9 = { 427, 327 };

			for (int y = 126; y < 144; y++)
			{
				int x0 = (int)(v0.x + 0.5f + (y - v0.y + 0.5f) * (v1.x - v0.x) / (v1.y - v0.y));
				int x1 = (int)(v4.x + 0.5f + (y - v4.y + 0.5f) * (v5.x - v4.x) / (v5.y - v4.y));
				int x2 = (int)(v6.x + 0.5f + (y - v6.y + 0.5f) * (v7.x - v6.x) / (v7.y - v6.y));
				int x3 = (int)(v2.x + 0.5f + (y - v2.y + 0.5f) * (v3.x - v2.x) / (v3.y - v2.y));

				pixels[x0 + y * w] = 0x80000000;
				pixels[x1 - 1 + y * w] = 0x80000000;
				for (int x = x0 + 1; x < x1 - 1; x++)
					pixels[x + y * w] = 0;

				pixels[x2 + y * w] = 0x80000000;
				pixels[x3 - 1 + y * w] = 0x80000000;
				for (int x = x2 + 1; x < x3 - 1; x++)
					pixels[x + y * w] = 0;
			}

			for (int y = 144; y < 246; y++)
			{
				int x0 = (int)(v0.x + 0.5f + (y - v0.y + 0.5f) * (v1.x - v0.x) / (v1.y - v0.y));
				int x1 = (int)(v2.x + 0.5f + (y - v2.y + 0.5f) * (v3.x - v2.x) / (v3.y - v2.y));
				pixels[x0 + y * w] = 0x80000000;
				pixels[x1 - 1 + y * w] = 0x80000000;
				for (int x = x0 + 1; x < x1 - 1; x++)
					pixels[x + y * w] = 0;
			}

			for (int y = 246; y < 325; y++)
			{
				int x0 = (int)(v1.x + 0.5f + (y - v1.y + 0.5f) * (v8.x - v1.x) / (v8.y - v1.y));
				int x1 = (int)(v3.x + 0.5f + (y - v3.y + 0.5f) * (v9.x - v3.x) / (v9.y - v3.y));
				pixels[x0 + y * w] = 0x80000000;
				pixels[x1 - 1 + y * w] = 0x80000000;
				for (int x = x0 + 1; x < x1 - 1; x++)
					pixels[x + y * w] = 0;
			}
		}

		if (videoPlayer)
		{
			if (!PlayVideo(videoPlayer.get(), background))
			{
				playingAvi = false;
				CalcTimeElapsed();
				return;
			}
		}

		if (breakdownPlayer)
		{
			PlayVideo(breakdownPlayer.get(), nullptr);
		}
	}
	catch (const std::exception& e)
	{
		LogMessage("Error playing " + video + ": " + e.what());
	}

	playingAvi = false;
	CalcTimeElapsed(); // Reset so game isn't affected
}

UnrealMipmap* Engine::PlayVideo(VideoPlayer* video, UnrealMipmap* background)
{
	UnrealMipmap* frame = nullptr;

	TextureInfo texinfo[2];
	texinfo[0].CacheID = 0xffffffff'ffffffffULL;
	texinfo[0].Format = TextureFormat::BGRA8;
	texinfo[0].NumMips = 1;

	if (background)
	{
		texinfo[1].CacheID = 0xffffffff'fffffffeULL;
		texinfo[1].Format = TextureFormat::BGRA8;
		texinfo[1].NumMips = 1;
		texinfo[1].Mips = background;
		texinfo[1].USize = background->Width;
		texinfo[1].VSize = background->Height;
		texinfo[1].bRealtimeChanged = true;
	}

	audiodev->SetViewport(nullptr);
	audiodev->GetDevice()->PlayMusic(video->GetAudio());

	float timestamp = 0.0f;
	int curframe = -1;
	while (!quit && !skipAvi)
	{
		timestamp += CalcTimeElapsed();

		bool done = false;
		while (curframe < video->GetFrameIndexForTime(timestamp))
		{
			while (true)
			{
				UnrealMipmap* nextframe = video->NextVideoFrame();
				if (nextframe)
				{
					frame = nextframe;
					curframe++;
					texinfo[0].bRealtimeChanged = true;
					break;
				}
				if (!video->Decode())
				{
					done = true;
					break;
				}
			}
			if (done)
				break;
		}
		if (done)
			break;

		audiodev->GetDevice()->Update();
		GameWindow::ProcessEvents();

		if (frame)
		{
			texinfo[0].Mips = frame;
			texinfo[0].USize = frame->Width;
			texinfo[0].VSize = frame->Height;

			viewport->SetViewportRect(0, 0, engine->window->GetPixelWidth(), engine->window->GetPixelHeight());
			render->DrawVideoFrame(&texinfo[0], background ? &texinfo[1] : nullptr);
		}
	}

	audiodev->GetDevice()->PlayMusic(nullptr);

	if (quit || skipAvi)
		return nullptr;

	return frame;
}

UConversationList* Engine::GetDeusExMission()
{
	if (!dxConMissionList || !DeusExLevelInfo)
		return nullptr;

	int missionNumber = DeusExLevelInfo->MissionNumber();
	for (UConItem* item = dxConMissionList->missions(); item; item = item->Next())
	{
		auto mission = UObject::Cast<UConversationList>(item->ConObject());
		if (mission->missionNumber() == missionNumber)
		{
			return mission;
		}
	}
	return nullptr;
}

void Engine::UpdateAudio(float elapsed)
{
	mat4 translate = mat4::translate(vec3(0.0f) - CameraLocation);
	mat4 listener = Coords::ViewToAudioDev().ToMatrix() * Coords::Rotation(CameraRotation).ToMatrix() * translate;

	audiodev->SetViewport(viewport);
	audiodev->Update(listener, elapsed);
}

void Engine::ClientTravel(const std::string& newURL, ETravelType travelType, bool transferItems)
{
	UnrealURL url(newURL);

	// If the URL doesn't contain the player info, add them here.
	// As they have to persist somehow
	for (std::string optionKey : { "Name", "Class", "team", "skin", "Face", "Voice", "OverrideClass" })
	{
		if (engine->LaunchInfo.ue1Version > 219)
		{
			if (url.HasOption(optionKey))
				engine->packages->SetIniValue("User", "DefaultPlayer", optionKey, url.GetOption(optionKey));
			else
				url.AddOrReplaceOption(optionKey + "=" + packages->GetIniValue("user", "DefaultPlayer", optionKey));
		}
		else
		{
			if (url.HasOption(optionKey))
				engine->packages->SetIniValue("System", "URL", optionKey, url.GetOption(optionKey));
			else
				url.AddOrReplaceOption(optionKey + "=" + packages->GetIniValue("System", "URL", optionKey));
		}
	}

	if (travelType == ETravelType::TRAVEL_Absolute)
		ClientTravelInfo.URL = url;
	else if (travelType == ETravelType::TRAVEL_Partial)
	{
		auto name = ClientTravelInfo.URL.GetOption("name");
		ClientTravelInfo.URL = url;
		ClientTravelInfo.URL.AddOrReplaceOption("name=" + name);
	}
	else if (travelType == ETravelType::TRAVEL_Relative)
	{
		ClientTravelInfo.URL = UnrealURL(ClientTravelInfo.URL, url);
		// Add difficulty if it isn't there
		if (ClientTravelInfo.URL.GetOption("Difficulty").empty())
		{
			ClientTravelInfo.URL.AddOrReplaceOption("Difficulty=" + std::to_string(GameInfo->Difficulty()));
		}
	}

	ClientTravelInfo.TravelType = travelType;
	ClientTravelInfo.TransferItems = transferItems;
}

UnrealURL Engine::GetDefaultURL(const std::string& map)
{
	UnrealURL url;
	std::string teleporterTag = "";
	std::string finalMapName = map;

	size_t tagPos = map.find('#');

	if (tagPos != std::string::npos)
	{
		teleporterTag = map.substr(tagPos + 1);
		finalMapName = map.substr(0, tagPos);
	}
	if (map.find("." + packages->GetMapExtension()) == std::string::npos)
		url.Map = finalMapName + "." + packages->GetMapExtension();
	else
		url.Map = finalMapName;

	if (!teleporterTag.empty())
		url.Portal = teleporterTag;
	for (std::string optionKey : { "Name", "Class", "team", "skin", "Face", "Voice", "OverrideClass" })
	{
		url.Options.push_back(optionKey + "=" + packages->GetIniValue("user", "DefaultPlayer", optionKey));
	}
	return url;
}

void Engine::LoadEntryMap()
{
	// The entry map is the map you see in the game when no other map is playing. For example when disconnected from a server. It is always loaded and running.
	const auto entryMapName = packages->GetIniValue("System", "URL", "EntryMap", "Entry");
	LoadMap(GetDefaultURL(entryMapName));
	EntryLevelInfo = LevelInfo;
	EntryLevel = Level;
	EntryLevelPackage = std::move(LevelPackage);
	LevelInfo = nullptr;
	Level = nullptr;
	viewport->Actor() = nullptr;
}

// The engine has no garbage collector that works, so the objects of a level stay in memory when the game goes to a
// different level or loads a save game. A play session with many loads then uses more and more memory.
// This frees the large native data of the level that the engine leaves: the lightmaps, the collision grid, and the
// geometry of the level and of its brushes. The objects themselves stay, because other objects can still point to them.
// The code that reads this data accepts a model with no nodes.
void Engine::FreeLevelData(Package* package, ULevel* level)
{
	if (level)
	{
		level->Light.FreeMemory();
		level->Collision.FreeMemory();

		// Actors keep a pointer to the level node that has them. The nodes go away, so remove the pointers.
		for (UActor* actor : level->Actors)
		{
			if (actor)
			{
				actor->BspInfo.Node = nullptr;
				actor->BspInfo.Prev = nullptr;
				actor->BspInfo.Next = nullptr;
			}
		}
	}

	for (GCObject* gcobj : GC::GetObjects())
	{
		UObject* obj = dynamic_cast<UObject*>(gcobj);
		if (!obj || obj->package != package)
			continue;

		if (UModel* model = dynamic_cast<UModel*>(obj))
		{
			// An actor that is not in the actor list of the level can still be in the list of a node
			for (BspNode& node : model->Nodes)
			{
				for (UActor* actor = node.ActorList; actor; )
				{
					UActor* next = actor->BspInfo.Next;
					actor->BspInfo.Node = nullptr;
					actor->BspInfo.Prev = nullptr;
					actor->BspInfo.Next = nullptr;
					actor = next;
				}
				node.ActorList = nullptr;
			}
			model->FreeMemory();
		}
		else if (UPolys* polys = dynamic_cast<UPolys*>(obj))
		{
			Array<Poly> empty;
			polys->Polys.swap(empty);
		}
	}
}

void Engine::UnloadMap()
{
	if (!LevelPackage)
		return;

	if (!Harness::Get().KeepLevelData)
		FreeLevelData(LevelPackage, Level);

	LevelInfo = nullptr;
	if (packages->IsDeusEx())
		DeusExLevelInfo = nullptr;
	Level = nullptr;
	viewport->Actor() = nullptr;
	dxRootWindow = nullptr;
	packages->UnloadPackage(std::move(LevelPackage));

	// GC::Collect();
}

void Engine::LoadMap(const UnrealURL& url, const std::map<std::string, std::string>& travelInfo)
{
	ClientTravelInfo.URL.Clear();

	if (Level)
		CallEvent(console, EventName::NotifyLevelChange);

	if (url.HasOption("entry")) // Not sure what the purpose of this kind of travel is - do nothing for now.
		return;

	audiodev->StopSounds();
	UnloadMap();

	// Load map objects

	LevelPackage = packages->LoadMap(url.Map);

	GetLevelInfoObject();

	LevelInfo->ComputerName() = "MyComputer";
	LevelInfo->HubStackLevel() = 0; // To do: handle level hubs
	LevelInfo->EngineVersion() = LaunchInfo.gameVersionString + " SE";
	if (LaunchInfo.ue1Version > 219)
		LevelInfo->MinNetVersion() = LaunchInfo.gameVersionString + " SE";
	LevelInfo->bHighDetailMode() = true;
	LevelInfo->NetMode() = 0; // NM_StandAlone
	LevelInfo->DefaultTexture() = engine->DefaultTexture;

	LevelInfo->URL = url;

	GetLevelObject();

	Level->TravelInfo = travelInfo; // Initially used travel info for level restart

	// Remove the actors meant for the editor (to do: should we do this at the package manager level?)
	for (UActor*& actor : Level->Actors)
	{
		if (actor && AllFlags(actor->Flags, ObjectFlags::NotForServer))
		{
			actor->bDeleteMe() = true;
			actor = nullptr;
		}
	}

	LinkActorsToLevel();

	// Find the game info class
	UClass* gameInfoClass = packages->FindClass(LevelInfo->URL.GetOption("game"));
	if (!gameInfoClass)
		gameInfoClass = LevelInfo->DefaultGameType();
	if (!gameInfoClass)
		gameInfoClass = packages->FindClass(packages->GetIniValue("system", "Engine.Engine", "DefaultGame"));
	if (!gameInfoClass)
		gameInfoClass = packages->FindClass("Botpack.DeathMatchPlus");
	if (!gameInfoClass)
		Exception::Throw("Could not find any gameinfo class!");

	// Spawn GameInfo actor
	GameInfo = UObject::Cast<UGameInfo>(LevelPackage->NewObject("gameinfo", gameInfoClass, ObjectFlags::NoFlags));
	GameInfo->XLevel() = Level;
	GameInfo->Level() = LevelInfo;
	Level->Collision.AddToCollision(GameInfo);
	GameInfo->Tag() = gameInfoClass->Name;
	GameInfo->bTicked() = false;
	GameInfo->InitActorZone();
	GameInfo->Index = (int)Level->Actors.size();
	Level->Actors.push_back(GameInfo);

	LevelInfo->Game() = GameInfo;

	if (!LevelInfo->bBegunPlay())
	{
		LevelInfo->TimeSeconds() = 0.0f;
		LevelInfo->bBegunPlay() = true;

		std::string options = url.GetOptions();

		auto stringProp = GC::Alloc<UStringProperty>("", nullptr, ObjectFlags::NoFlags);
		std::string error;

		// Only call PreBegin/Begin/PostBegin/SetInitialState for loaded objects. Spawned objects are added at the end of the Actors array.
		size_t loadActorCount = Level->Actors.size();

		// Deus Ex: as UGameEngine::LoadMap in the Engine.dll, each loop goes to the end of the actor list at that time.
		// An actor that a script makes during the start gets the events of the loops that follow a second time, and
		// the scripts are written for this. A body that is in a map makes its things in PostBeginPlay and gives them
		// the first state Idle2. The things go to that state in the SetInitialState loop and stay hidden.
		bool allActors = LaunchInfo.IsDeusEx();
		auto actorCount = [&]() { return allActors ? Level->Actors.size() : loadActorCount; };

		LevelInfo->bStartup() = true;
		CallEvent(GameInfo, EventName::InitGame, { ExpressionValue::StringValue(options), ExpressionValue::Variable(&error, stringProp) });
		if (!error.empty())
			Exception::Throw("InitGame failed: " + error);

		// Note: the events may spawn actors. We can't use iterators here.
		for (size_t i = 0; i < actorCount(); i++) { if (Level->Actors[i]) CallEvent(Level->Actors[i], EventName::PreBeginPlay); }
		for (size_t i = 0; i < actorCount(); i++) { if (Level->Actors[i]) CallEvent(Level->Actors[i], EventName::BeginPlay); }

		if (LaunchInfo.IsDeusEx())
		{
			// A map file has the render times of the editor session that saved it. The original sets all of them to
			// 10 seconds before the level time 0, so no actor counts as drawn a short time ago.
			for (size_t i = 0; i < actorCount(); i++) { if (Level->Actors[i]) Level->Actors[i]->LastRenderTime() = -10.0f; }
		}

		for (size_t i = 0; i < actorCount(); i++) { if (Level->Actors[i]) CallEvent(Level->Actors[i], EventName::PostBeginPlay); }
		for (size_t i = 0; i < actorCount(); i++) { if (Level->Actors[i]) CallEvent(Level->Actors[i], EventName::SetInitialState); }

		if (LaunchInfo.IsDeusEx())
		{
			for (size_t i = 0; i < actorCount(); i++) { if (Level->Actors[i]) Level->Actors[i]->InitBase(true); }
			LevelInfo->bStartup() = false;
			for (size_t i = 0; i < actorCount(); i++) { if (Level->Actors[i]) CallEvent(Level->Actors[i], "PostPostBeginPlay"); }
		}
		else
		{
			for (size_t i = 0; i < loadActorCount; i++) { if (Level->Actors[i]) Level->Actors[i]->InitBase(); }
			LevelInfo->bStartup() = false;
		}
	}

	if (LevelInfo->Game())
		CallEvent(LevelInfo->Game(), "DetailChange", {});
}

void Engine::LoadFromSaveFile(const UnrealURL& url)
{
	ClientTravelInfo.URL.Clear();

	if (Level)
		CallEvent(console, EventName::NotifyLevelChange);

	if (url.HasOption("entry")) // Not sure what the purpose of this kind of travel is - do nothing for now.
		return;

	Package* savefilePackage = nullptr;
	uint32_t slotNum = 0;

	if (url.HasOption("load"))
	{
		slotNum = Convert::to_uint32(url.GetOption("load"));
		savefilePackage = packages->LoadSaveSlot(slotNum);
	}

	if (!savefilePackage)
		return;

	audiodev->StopSounds();
	UnloadMap();

	LevelPackage = savefilePackage;

	GetLevelInfoObject();

	// Same as LoadMap: these are session/engine identity, not save data, and must be
	// re-established on every load regardless of what the package/save file contains.
	LevelInfo->ComputerName() = "MyComputer";
	LevelInfo->HubStackLevel() = 0; // To do: handle level hubs
	LevelInfo->EngineVersion() = LaunchInfo.gameVersionString + " SE";
	if (LaunchInfo.ue1Version > 219)
		LevelInfo->MinNetVersion() = LaunchInfo.gameVersionString + " SE";
	LevelInfo->bHighDetailMode() = true;
	LevelInfo->NetMode() = 0; // NM_StandAlone
	LevelInfo->DefaultTexture() = engine->DefaultTexture;

	// LevelInfo->URL is not serialized, so it is
	// never restored by loading the save package and must be rebuilt
	std::string realMapName = packages->GetIniValue("user", "SaveGame", "MapName" + std::to_string(slotNum));
	if (realMapName.empty())
		realMapName = LevelPackage->GetPackageName().ToString();
	LevelInfo->URL = UnrealURL(realMapName);

	GetLevelObject();

	LinkActorsToLevel();

	// engine->GameInfo is otherwise only assigned in LoadMap, so without this it keeps
	// pointing at the previous, now-unloaded level's GameInfo. LevelInfo->Game() is a normal
	// script property, so it round-trips through the save correctly; just re-point at it.
	GameInfo = UObject::Cast<UGameInfo>(LevelInfo->Game());
	if (!GameInfo)
		Exception::Throw("Save file has no GameInfo actor for " + LevelPackage->GetPackageName().ToString() + "!");
}

void Engine::PossessSavedPlayer()
{
	// Loading a save must not reuse LoginPlayer, because that always calls GameInfo.Login,
	// which always spawns a brand new pawn. The save package already contains the actual saved
	// pawn - deserialized with its real position, health and inventory - sitting in
	// Level->Actors. Find and possess that one directly instead.
	UPlayerPawn* pawn = nullptr;
	for (UActor* actor : Level->Actors)
	{
		UPlayerPawn* p = UObject::TryCast<UPlayerPawn>(actor);
		if (p && p->bIsPlayer())
		{
			pawn = p;
			break;
		}
	}

	if (!pawn)
		Exception::Throw("Save file has no player pawn for " + LevelPackage->GetPackageName().ToString() + "!");

	if (auto pawnExt = UObject::TryCast<UPlayerPawnExt>(pawn))
	{
		// FlagBase is Transient (not saved), so it needs the same reconstruction LoginPlayer
		// does for a fresh spawn.
		if (!pawnExt->FlagBase())
		{
			auto flagBaseCls = packages->FindClass("Extension.FlagBase");
			pawnExt->FlagBase() = UObject::Cast<UFlagBase>(pawn->package->NewObject("FlagBase", flagBaseCls, ObjectFlags::NoFlags));
			pawnExt->FlagBase()->Outer() = pawn;
		}
	}

	viewport->Actor() = pawn;
	viewport->Actor()->Player() = viewport;
	CallEvent(viewport->Actor(), EventName::Possess);

	render->OnMapLoaded();
}

void Engine::SaveGameToSlot(int32_t slotNum, const std::string& saveDescription) const
{
	if (slotNum < -1 || (!packages->IsDeusEx() && slotNum < 0))
		Exception::Throw("Invalid save slot: " + std::to_string(slotNum));

	// First and foremost ensure the Save folder exists
	const auto saveFolderPath = packages->GetSaveFolderPath();
	if (!fs::exists(saveFolderPath))
		fs::create_directory(saveFolderPath);

	if (packages->IsDeusEx())
	{
		const_cast<Engine*>(this)->DXSaveGame(slotNum, saveDescription);
	}
	else if (false)
	{
		// Saving a game on Deus Ex does the following:
		// - Create a folder using the slotNum (e.g. 1 -> "Save0001")
		// - Save the level package using the name [MapName].dxs
		// - Save the associated DeusExSaveInfo class as SaveInfo.dxs within that same folder,
		// in which saveDescription parameter will be used in DeusExSaveInfo.Description
		auto slotNumStr = std::to_string(slotNum);
		slotNumStr.insert(0, 4 - slotNumStr.length(), '0'); // Pad it with 0s
		auto saveFolder = "Save" + slotNumStr;

		auto saveSlotFolder = saveFolderPath / saveFolder;
		if (!fs::exists(saveSlotFolder) || !fs::is_directory(saveSlotFolder))
			fs::create_directory(saveSlotFolder);

		auto levelName = Level->package->GetPackageName().ToString() + "." + packages->GetSaveExtension();
		auto saveInfoName = "SaveInfo." + packages->GetSaveExtension();
		auto saveFileFullPath = (saveSlotFolder / levelName).string();
		auto saveInfoFullPath = (saveSlotFolder / saveInfoName).string();
		LevelPackage->Save(Level, saveFileFullPath);

		dxSaveInfo->DirectoryIndex() = slotNum;
		dxSaveInfo->Description() = saveDescription;
		dxSaveInfo->MissionLocation() = DeusExLevelInfo ? DeusExLevelInfo->MissionLocation() : "";
		dxSaveInfo->MapName() = Level->package->GetPackageName().ToString();
		dxSaveInfo->UpdateTimeStamp();
		deusExPackage->Save(dxSaveInfo, saveInfoFullPath);
	}
	else
	{
		const std::string saveFileName = "Save" + std::to_string(slotNum) + "." + packages->GetSaveExtension();
		const std::string saveFileFullPath = (saveFolderPath / saveFileName).string();
		LevelPackage->Save(Level, saveFileFullPath);

		// The save package is later reloaded by its slot filename ("SaveN"), not by the original
		// map name, so record the real map name here for LoadFromSaveFile() to recover.
		packages->SetIniValue("user", "SaveGame", "MapName" + std::to_string(slotNum), Level->package->GetPackageName().ToString());
	}
}

std::map<std::string, std::string> Engine::CreateTravelInfo(bool transferItems)
{
	if (LaunchInfo.IsDeusEx())
	{
		// Deus Ex makes travel info only for a travel with items. The info has the player of the viewport only.
		std::map<std::string, std::string> dxTravelInfo;
		UPlayerPawn* pawn = transferItems ? UObject::TryCast<UPlayerPawn>(viewport->Actor()) : nullptr;
		if (pawn)
		{
			std::string playerName = pawn->PlayerReplicationInfo() ? pawn->PlayerReplicationInfo()->PlayerName() : std::string("Player");
			dxTravelInfo[playerName] = DeusExTravel::Create(pawn);
		}
		return dxTravelInfo;
	}

	auto travelInfo = Level->TravelInfo;
	for (UActor* actor : Level->Actors)
	{
		UPlayerPawn* pawn = UObject::TryCast<UPlayerPawn>(actor);
		if (pawn && pawn->Player())
		{
			std::string playerName = engine->LaunchInfo.ue1Version > 219 ? pawn->PlayerReplicationInfo()->PlayerName() : std::string("Player"); // To do: how to get the travel player name?
			travelInfo[playerName] = ActorTravelInfo::Create(pawn, transferItems);
		}
	}
	return travelInfo;
}

void Engine::LoginPlayer()
{
	UnrealURL url = LevelInfo->URL;
	std::map<std::string, std::string> travelInfo = Level->TravelInfo;

	auto stringProp = GC::Alloc<UStringProperty>("", nullptr, ObjectFlags::NoFlags);
	std::string error, failcode;

	std::string portal = url.GetPortal();
	std::string options = url.GetOptions();

	std::string playerPawnClass = url.GetOption("Class");
	if (playerPawnClass.empty())
		playerPawnClass = packages->GetIniValue("system", "URL", "Class");
	UClass* pawnClass = packages->FindClass(playerPawnClass);

	// Perform PreLogin check (used for early rejection in network games)
	CallEvent(LevelInfo->Game(), EventName::PreLogin, {
		ExpressionValue::StringValue(options),
		ExpressionValue::Variable(&error, stringProp),
		ExpressionValue::Variable(&failcode, stringProp),
		});
	if (!error.empty() || !failcode.empty())
		Exception::Throw("GameInfo prelogin failed: " + error + " (" + failcode + ")");

	// Create viewport pawn
	size_t numActors = Level->Actors.size();
	UPlayerPawn* pawn = UObject::Cast<UPlayerPawn>(CallEvent(LevelInfo->Game(), EventName::Login, {
		ExpressionValue::StringValue(portal),
		ExpressionValue::StringValue(options),
		ExpressionValue::Variable(&error, stringProp),
		ExpressionValue::ObjectValue(pawnClass)
		}).ToObject());
	if (!pawn || !error.empty())
		Exception::Throw("GameInfo login failed: " + error);
	bool actorActuallySpawned = Level->Actors.size() != numActors;

	pawn->LoadProperties();

	if (auto pawnExt = UObject::TryCast<UPlayerPawnExt>(pawn))
	{
		// The constructor of APlayerPawnExt makes the flag base with the pawn as its outer object.
		// The flag base is part of the level package, so that a save of the level includes the flags.
		if (!pawnExt->FlagBase())
		{
			auto flagBaseCls = packages->FindClass("Extension.FlagBase");
			pawnExt->FlagBase() = UObject::Cast<UFlagBase>(pawn->package->NewObject("FlagBase", flagBaseCls, ObjectFlags::NoFlags));
			pawnExt->FlagBase()->Outer() = pawn;
		}
	}

	// Assign the pawn to the viewport
	viewport->Actor() = pawn;
	viewport->Actor()->Player() = viewport;
	CallEvent(viewport->Actor(), EventName::Possess);

	// Transfer travel actors to the new map

	CallEvent(pawn, EventName::TravelPreAccept);

	if (LaunchInfo.IsDeusEx())
	{
		// ULevel::SpawnPlayActor of the Deus Ex Engine.dll: the pawn accepts the travel info also when it was
		// in the map already (a map state from Save/Current). Only the option "loadonly" stops it.
		Array<UObject*> dxObjects;
		if (!url.HasOption("loadonly"))
		{
			std::string playerName = url.GetOption("Name");
			auto it = travelInfo.find(playerName);
			if (it == travelInfo.end())
				it = travelInfo.begin(); // A game for one player uses the first entry
			if (it != travelInfo.end())
				dxObjects = DeusExTravel::Accept(pawn, it->second);
		}

		// The events go to the objects in reverse order. The inventory then keeps its order.
		for (size_t i = dxObjects.size(); i > 0; i--)
			CallEvent(dxObjects[i - 1], EventName::TravelPreAccept);

		CallEvent(LevelInfo->Game(), EventName::AcceptInventory, { ExpressionValue::ObjectValue(pawn) });

		for (size_t i = dxObjects.size(); i > 0; i--)
			CallEvent(dxObjects[i - 1], EventName::TravelPostAccept);

		CallEvent(pawn, EventName::TravelPostAccept);
		CallEvent(LevelInfo->Game(), EventName::PostLogin, { ExpressionValue::ObjectValue(pawn) });

		render->OnMapLoaded();
		return;
	}

	Array<UObject*> acceptedObjects;
	if (actorActuallySpawned && ClientTravelInfo.TravelType == ETravelType::TRAVEL_Relative)
	{
		std::string playerName = url.GetOption("Name");
		if (playerName.empty())
			playerName = packages->GetIniValue("system", "URL", "Name");

		auto it = travelInfo.find(playerName);
		if (!playerName.empty() && it != travelInfo.end())
		{
			acceptedObjects = ActorTravelInfo::Accept(pawn, it->second);
		}
		else
		{
			if (travelInfo.empty())
				LogMessage("Skipping travel transfer. No travel data");
			else if (playerName.empty())
				LogMessage("Skipping travel transfer. Player name is empty");
			else
				LogMessage("Skipping travel transfer. Player '" + playerName + "' not found in travel info");
		}
	}

	for (UObject* object : acceptedObjects)
		CallEvent(object, EventName::TravelPreAccept);

	CallEvent(LevelInfo->Game(), EventName::AcceptInventory, { ExpressionValue::ObjectValue(pawn) });

	for (UObject* object : acceptedObjects)
		CallEvent(object, EventName::TravelPostAccept);

	CallEvent(pawn, EventName::TravelPostAccept);
	CallEvent(LevelInfo->Game(), EventName::PostLogin, { ExpressionValue::ObjectValue(pawn) });

	render->OnMapLoaded();
}

UZoneInfo* Engine::GetZoneActor(int zoneIndex)
{
	if (auto zone = UObject::TryCast<UZoneInfo>(Level->Model->Zones[zoneIndex].ZoneActor))
		return zone;
	else
		return LevelInfo;
}

UObject* Engine::FindObject(NameString name, NameString className)
{
	for (auto actor : Level->Actors)
	{
		if (actor && actor->Name == name && UObject::GetUClassFullName(actor) == className)
			return actor;
	}

	return nullptr;
}

float Engine::CalcTimeElapsed()
{
	using namespace std::chrono;

	uint64_t currentTime = duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
	if (lastTime == 0)
		lastTime = currentTime;

	uint64_t deltaTime = currentTime - lastTime;
	lastTime = currentTime;
	if (Harness::Get().FixedDelta > 0.0)
		return (float)Harness::Get().FixedDelta;
	return clamp(deltaTime / 1'000'000.0f, 0.0f, 1.0f);
}

std::string Engine::ParseClassName(std::string className)
{
	// Workaround for broken unrealscript code referencing windrv.windowsclient directly
	if (className == "windrv.windowsclient")
	{
		className = "ini:Engine.ViewportManager";
	}

	if (className.size() < 4 || className.substr(0, 4) != "ini:")
		return className;

	size_t pos = className.find_last_of('.');
	if (pos == std::string::npos)
		Exception::Throw("Parse error");

	NameString sectionName = className.substr(4, pos - 4);
	NameString keyName = className.substr(pos + 1);

	// Override the ini file for things that are internal in Surreal Engine
	if (sectionName == "Engine.Engine")
	{
		if (keyName == "GameRenderDevice" || keyName == "WindowedRenderDevice")
		{
			return renderdev->Class;
		}
		else if (keyName == "AudioDevice")
		{
			return audiodev->Class;
		}
		else if (keyName == "NetworkDevice")
		{
			return netdev->Class;
		}
		else if (keyName == "ViewportManager")
		{
			return client->Class;
		}
	}

	return packages->GetIniValue("system", sectionName, keyName);
}

// The text of a console command after its first "tokens" words
static std::string RestOfCommand(const std::string& commandline, int tokens)
{
	size_t pos = 0;
	for (int token = 0; token < tokens; token++)
	{
		pos = commandline.find_first_not_of(" \t", pos);
		if (pos == std::string::npos)
			return {};
		pos = commandline.find_first_of(" \t", pos);
		if (pos == std::string::npos)
			return {};
	}
	pos = commandline.find_first_not_of(" \t", pos);
	if (pos == std::string::npos)
		return {};
	std::string value = commandline.substr(pos);
	while (!value.empty() && (value.back() == ' ' || value.back() == '\t'))
		value.pop_back();
	if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
		value = value.substr(1, value.size() - 2);
	return value;
}

// Finds a class by its name alone in the packages that are in memory, as FindObject<UClass>(ANY_PACKAGE, name) does.
// The GET and SET console commands of UE1 use this: "set DeusExPlayer bCheatsEnabled True".
UClass* Engine::FindLoadedClass(const NameString& name)
{
	static std::map<NameString, UClass*> cache;
	auto it = cache.find(name);
	if (it != cache.end())
		return it->second;

	for (GCObject* gcobj : GC::GetObjects())
	{
		UObject* obj = dynamic_cast<UObject*>(gcobj);
		UClass* cls = obj ? obj->AsClass() : nullptr;
		if (cls && cls->Name == name)
		{
			cache[name] = cls;
			return cls;
		}
	}
	return nullptr;
}

std::string Engine::ConsoleCommand(UObject* context, const std::string& commandline, BitfieldBool& found)
{
	found = false;

	Array<std::string> args = GetArgs(commandline);
	if (args.empty())
	{
		return {};
	}

	std::string command = args[0];
	for (char& c : command) c = std::tolower(c);

	found = true;
	if (command == "exit" || command == "quit")
	{
		quit = true;
	}
	else if (command == "timedemo" && args.size() == 2)
	{
		render->ShowTimedemoStats = args[1] == "1";
	}
	else if (command == "stat" && args.size() == 2)
	{
		render->ShowRenderStats = 0;

		if (args[1] == "render")
			render->ShowRenderStats = 1;
	}
	else if (command == "collisiondebug" && args.size() == 2)
	{
		render->ShowCollisionDebug = args[1] == "1";
	}
	else if (command == "dxwindowdebug" && LaunchInfo.IsDeusEx())
	{
		m_DrawDebugDXWindowHierarchy = !m_DrawDebugDXWindowHierarchy;
	}
	else if (command == "showlog")
	{
		//Frame::ShowDebuggerWindow();
	}
	/*else if (command == "playsong")
	{
		auto music = LevelInfo->Song();
		if (music)
			audio->PlayMusic(AudioSource::CreateMod(music->Data, true, 0, LevelInfo->SongSection()));
	}
	else if (command == "stopsong")
	{
		audio->PlayMusic(nullptr);
	}*/
	else if (command == "getres")
	{
		if (LaunchInfo.IsHarryPotter1()) // FEOptionsPage.IsSupportedResolution is so sad :)
			return "1024x768";
		return window->GetAvailableResolutions();
	}
	else if (command == "getcolordepths")
	{
		return "32 16";
	}
	else if (command == "getcurrentres")
	{
		int width = window->GetPixelWidth();
		int height = window->GetPixelHeight();

		return std::to_string(width) + "x" + std::to_string(height);
	}
	else if (command == "getcurrentcolordepth")
	{
		return "32";
	}
	else if (command == "getping")
	{
		return "0";
	}
	else if (command == "getloss")
	{
		return "0";
	}
	else if (command == "keyname" && args.size() == 2)
	{
		uint8_t index = Convert::to_uint8(args[1]);
		return keynames[index];
	}
	else if (command == "keybinding" && args.size() == 2)
	{
		const std::string& name = args[1];
		return keybindings[name];
	}
	else if ((command == "open" || command == "start") && args.size() == 2)
	{
		const std::string& maparg = args[1];

		UnrealURL url(maparg);

		for (auto& map : packages->GetMaps())
		{
			std::string mapname = fs::path(map).stem().string();

			if (StrTools::equals_ignore_case(mapname, url.Map))
			{
				ClientTravel(url.ToString(), ETravelType::TRAVEL_Absolute, false);
				return {};
			}	
		}

		LogMessage("Couldn't find map " + maparg);
	}
	else if (command == "switchlevel" && args.size() == 2)
	{
		// This works like open/start, but keeps the difficulty level
		// As well as the game type
		const std::string& maparg = args[1];

		UnrealURL url(maparg);

		// First check if the provided URL has a difficulty option
		std::string difficulty = url.GetOption("difficulty");

		// If there isn't, try to get it from the current level's options
		if (difficulty.empty())
			difficulty = LevelInfo->URL.GetOption("difficulty");

		// If there still isn't, refer to GameInfo for difficulty
		if (difficulty.empty())
			difficulty = std::to_string(GameInfo->Difficulty());

		if (!difficulty.empty())
			url.AddOrReplaceOption("difficulty=" + difficulty);

		for (auto& map : packages->GetMaps())
		{
			std::string mapname = fs::path(map).stem().string();

			if (StrTools::equals_ignore_case(mapname, url.Map))
			{
				LevelInfo->NextURL() = url.ToString();
				return {};
			}
		}

		LogMessage("Couldn't find map " + maparg);
	}
	else if (command == "deletegame" && args.size() == 2 && LaunchInfo.IsDeusEx())
	{
		// DDeusExGameEngine::DeleteGame: remove the folder of a numbered save game
		int index = std::atoi(args[1].c_str());
		if (index >= 0)
		{
			std::error_code ec;
			fs::remove_all(DXSaveDirectory(index), ec);
			LogMessage("Deus Ex save: deleted the save game " + std::to_string(index));
		}
		return {};
	}
	else if (command == "savegame" && (args.size() == 2 || args.size() == 3))
	{

		int32_t slotNum;
		// slotNum not being parsable shouldn't cause a crash
		try
		{
			slotNum = Convert::to_int32(args[1]);
		}
		catch (...)
		{
			return {};
		}

		SaveGameInfo.SaveGameSlot = slotNum;

		if (args.size() == 3)
			SaveGameInfo.SaveGameDescription = args[2];

		// SaveGameToSlot(slotNum, "");

		//LogMessage("SaveGame command not fully implemented yet!");
		return {};
	}
	else if (command == "get" && args.size() == 3)
	{
		NameString className = ParseClassName(args[1]);
		NameString propertyName = args[2];

		UClass* cls = packages->FindClass(className);
		if (!cls)
			cls = FindLoadedClass(className);
		if (!cls)
		{
			LogMessage("Could not find class '" + className.ToString() + "': " + commandline);
			return {};
		}

		if (className == renderdev->Class)
		{
			return renderdev->GetPropertyAsString(propertyName);
		}
		else if (className == audiodev->Class)
		{
			return audiodev->GetPropertyAsString(propertyName);
		}
		else if (className == netdev->Class)
		{
			return netdev->GetPropertyAsString(propertyName);
		}
		else if (className == client->Class)
		{
			return client->GetPropertyAsString(propertyName);
		}
		else
		{
			try
			{
				return cls->GetPropertyAsString(propertyName);
			}
			catch (const std::exception&)
			{
				LogMessage("Could not get property '" + propertyName.ToString() + "': " + commandline);
				return {};
			}
		}
	}
	else if (command == "set" && args.size() >= 3 && (NameString(args[1]) == "Input" || NameString(args[1]) == "InputExt"))
	{
		// SET Input <key> [command]: bind a key. Deus Ex uses its own input class: SET InputExt <key> [command].
		// The command is all text after the key name, because it can have arguments ("ActivateAugmentation 3").
		// No command removes the binding. The key menu of Deus Ex and the multiplayer key setup use this.
		std::string value = RestOfCommand(commandline, 3);

		// Use the spelling of the key name table, which is the key of the bindings map
		NameString keyName = args[2];
		for (int i = 0; i < 256; i++)
		{
			if (keyName == keynames[i])
			{
				keybindings[keynames[i]] = value;
				packages->SetIniValue("user", InputIniSection(), keynames[i], value);
				return {};
			}
		}
		LogMessage("Unknown key name: " + commandline);
		return {};
	}
	else if (command == "set" && args.size() >= 4)
	{
		// SET <class> <property> <value>. The value is all text after the property name.
		NameString className = ParseClassName(args[1]);
		NameString propertyName = args[2];
		std::string value = RestOfCommand(commandline, 3);

		UClass* cls = packages->FindClass(className);
		if (!cls)
			cls = FindLoadedClass(className);
		if (!cls)
		{
			LogMessage("Could not find class '" + className.ToString() + "': " + commandline);
			return {};
		}

		if (className == renderdev->Class)
		{
			renderdev->SetPropertyFromString(propertyName, value);
		}
		else if (className == audiodev->Class)
		{
			audiodev->SetPropertyFromString(propertyName, value);
		}
		else if (className == netdev->Class)
		{
			netdev->SetPropertyFromString(propertyName, value);
		}
		else if (className == client->Class)
		{
			client->SetPropertyFromString(propertyName, value);
		}
		else
		{
			// UObject::GlobalSetProperty of UE1: the value goes to the defaults of the class and to each object of the class
			try
			{
				cls->SetPropertyFromString(propertyName, value);
			}
			catch (const std::exception&)
			{
				LogMessage("Could not set property '" + propertyName.ToString() + "': " + commandline);
				return {};
			}

			for (GCObject* gcobj : GC::GetObjects())
			{
				UObject* obj = dynamic_cast<UObject*>(gcobj);
				if (!obj || obj == cls || !obj->Class || obj->AsClass() || !obj->IsA(cls->Name))
					continue;
				try
				{
					obj->SetPropertyFromString(propertyName, value);
				}
				catch (const std::exception&)
				{
				}
			}
			return {};
		}
	}
	else if (command == "setres" && args.size() == 2)
	{
		LogMessage("Console command: setres " + args[1]);
		window->SetResolution(args[1]);

		// Keep the size that the player selects for the next start. The ini has the size in points.
		int width = 0, height = 0;
		if (!window->IsFullscreen() && sscanf(args[1].c_str(), "%dx%d", &width, &height) == 2 && width >= 640 && height >= 480)
		{
			double dpiScale = std::max(window->GetDpiScale(), 1.0);
			client->SetPropertyFromString("WindowedViewportX", std::to_string((int)std::round(width / dpiScale)));
			client->SetPropertyFromString("WindowedViewportY", std::to_string((int)std::round(height / dpiScale)));
		}
	}
	else if (command == "togglefullscreen")
	{
		LogMessage("Console command: togglefullscreen");
		bool isFullscreen = window->IsFullscreen();

		// Get the resolution to SWITCH TO
		int width = isFullscreen ? client->WindowedViewportX : client->FullscreenViewportX;
		int height = isFullscreen ? client->WindowedViewportY : client->FullscreenViewportY;

		Size resolution;
		resolution.width = width;
		resolution.height = height;

		window->ToggleWindowFullscreen(resolution);
		viewport->SetViewportRect(0, 0, width, height);

		return {};
	}
	else if (command == "prsq")
	{
		// Klingon Honor Guard: CD check
		// "mpgameplay"
		// "mpinstall"
		return "mpgameplay";
	}
	else if (command == "os")
	{
		// 227 Seems to have this command
#ifdef WIN32
		return "Windows";
#elif __APPLE__
		return "macOS";
#else
		return "Linux"; // With apologies to BSD, Haiku and others...
#endif
	}
	else if (command == "getsplash")
	{
		return khgSplashScreen ? "true" : "false";
	}
	else if (command == "setsplash")
	{
		khgSplashScreen = true;
		return {};
	}
	else if (command == "playavi")
	{
		PlayAVI(args);
		return {};
	}
	else if (command == "flush")
	{
		engine->render->Device->Flush(1);
		return {};
	}
	else
	{
		if (!ExecCommand(args))
		{
			LogMessage("Unknown command: " + commandline);
			found = false;
		}
	}
	return {};
}

Array<std::string> Engine::GetArgs(const std::string& commandline)
{
	Array<std::string> args;
	size_t i = 0;
	while (i < commandline.size())
	{
		size_t j = commandline.find_first_not_of(" \t", i);
		if (j == std::string::npos)
			break;
		i = j;
		j = commandline.find_first_of(" \t", i);
		if (j == std::string::npos)
			j = commandline.size();
		if (j > i)
			args.push_back(commandline.substr(i, j - i));
		i = j;
	}
	return args;
}

Array<std::string> Engine::GetSubcommands(const std::string& command)
{
	Array<std::string> subcommands;
	size_t pos = 0;
	while (pos < command.size())
	{
		size_t endpos = command.find('|', pos);
		if (endpos == std::string::npos)
			endpos = command.size();

		std::string subcommand = command.substr(pos, endpos - pos);
		if (!subcommand.empty())
			subcommands.push_back(subcommand);
		pos = endpos + 1;
	}
	return subcommands;
}

void Engine::LoadEngineSettings()
{
	if (packages->MissingSESystemIni())
	{
		client->LoadProperties("WinDrv.WindowsClient");
		audiodev->LoadProperties("Galaxy.GalaxyAudioSubsystem");
		renderdev->LoadProperties("D3DDrv.Direct3DRenderDevice");
	}
	else
	{
		client->LoadProperties();
		audiodev->LoadProperties();
		renderdev->LoadProperties();
	}

#ifdef WIN32
	windowingSystemName = packages->GetIniValue("System", "Engine.SurrealWindowSystem", "WindowSystem", "Win32");
#else
	windowingSystemName = packages->GetIniValue("System", "Engine.SurrealWindowSystem", "WindowSystem", "SDL2");
#endif
}

// The section of the user ini that gets the key bindings.
// Deus Ex has its own input class, Extension.InputExt, and the original game saves its bindings in the section of that class.
std::string Engine::InputIniSection() const
{
	return LaunchInfo.IsDeusEx() ? "Extension.InputExt" : "Engine.Input";
}

// Reads a value of the input class from the user ini.
// A new copy of Deus Ex has only the section of the base class, Engine.Input. The section of Extension.InputExt
// comes when the game saves its bindings. A line in it replaces the value of the base class, also when the line has
// no value: that is a key from which the player took the binding away.
std::string Engine::GetInputIniValue(const std::string& key)
{
	std::string section = InputIniSection();
	if (section != "Engine.Input" && packages->HasIniKey("user", section, key))
		return packages->GetIniValue("user", section, key);
	return packages->GetIniValue("user", "Engine.Input", key);
}

// PlayerPawn.ResetKeyboard: the original calls UObject::ResetConfig for the input class. That copies the section of the
// class from DefUser.ini to the user ini and then loads the bindings again. DefUser.ini of Deus Ex has no section for
// Extension.InputExt, so the bindings of the player stay.
void Engine::ResetKeyboard()
{
	static const std::string missing = "\x01missing";
	std::string section = InputIniSection();
	for (int i = 0; i < 256; i++)
	{
		std::string value = packages->GetDefUserIniValue(section, keynames[i], missing);
		if (value != missing)
			packages->SetIniValue("user", section, keynames[i], value);
	}
	for (int i = 0; i < 40; i++)
	{
		std::string key = "Aliases[" + std::to_string(i) + "]";
		std::string value = packages->GetDefUserIniValue(section, key, missing);
		if (value != missing)
			packages->SetIniValue("user", section, key, value);
	}
	LoadKeybindings();
}

void Engine::LoadKeybindings()
{
	GamepadInput::AddDefaultBindings(this);

	for (int i = 0; i < 256; i++)
	{
		std::string keyname = keynames[i];
		keybindings[keyname] = GetInputIniValue(keyname);

		// The second layer of a controller, for a button that the player presses while LB is down
		if (GamepadInput::IsLayerKey((EInputKey)i))
			keybindings["Layer" + keyname] = GetInputIniValue("Layer" + keyname);
	}

	for (int i = 0; i < 40; i++)
	{
		std::string alias = GetInputIniValue("Aliases[" + std::to_string(i) + "]");

		// Total trash parsing, but it will do for the aliases I have! Feel free to improve it!
		std::string commandStart = "(Command=\"";
		std::string commandSplit = "\",Alias=";
		std::string commandEnd = ")";
		if (alias.size() > commandStart.size() + commandSplit.size() + commandEnd.size())
		{
			size_t pos = alias.find(commandSplit, commandStart.size());
			if (pos != std::string::npos)
			{
				size_t pos2 = alias.find(commandEnd, pos);
				if (pos2 != std::string::npos)
				{
					std::string aliasCommand = alias.substr(commandStart.size(), pos - commandStart.size());
					std::string aliasName = alias.substr(pos + commandSplit.size(), pos2 - pos - commandSplit.size());
					if (!aliasName.empty() && aliasName != "None")
						inputAliases[aliasName] = aliasCommand;
				}
			}
		}
	}
}

void Engine::UpdateInput(float timeElapsed)
{
	if (timeElapsed <= 0.0f)
		return;

	TickWindow(timeElapsed);
	if (tickDebugger)
		tickDebugger();

	if (!viewport->Actor())
		return;

	for (auto& it : activeInputButtons)
		viewport->Actor()->SetBool(it.first, true);

	// The names of properties have no case, so "aStrafe" and "astrafe" are the same axis
	std::map<std::string, std::pair<std::string, float>> axisValues;
	for (auto& it : activeInputAxes)
	{
		const std::string& name = it.first.first;
		float value = it.second;
		if (StrTools::equals_ignore_case(name, "aMouseX") || StrTools::equals_ignore_case(name, "aMouseY"))
			value /= timeElapsed * 150.0f;

		std::string key = name;
		for (char& c : key)
			c = (char)std::tolower((unsigned char)c);
		auto& axis = axisValues[key];
		axis.first = name;
		axis.second += value;
	}
	for (auto& it : axisValues)
		viewport->Actor()->SetFloat(it.second.first, it.second.second);
}

void Engine::OpenWindow()
{
	if (!window)
		window = GameWindow::Create(this);

#ifdef __APPLE__
	if (LaunchInfo.IsDeusEx() && packages->MissingSESystemIni())
	{
		// First start of Deus Ex with this engine on a Mac. The ini of the Windows game asks for an exclusive
		// 640x480 screen mode, and a Mac has no such mode. Start in a window that is the largest whole multiple
		// of 640x480 pixels that fits on the screen, because the game scales its screens by whole numbers.
		// These values go to the ini of the engine when the game ends. The player can change them there.
		double dpiScale = std::max(window->GetDpiScale(), 1.0);
		int multiple = window->GetLargestWindowMultiple();
		client->StartupFullscreen = false;
		client->WindowedViewportX = (int)std::round(640.0 * multiple / dpiScale);
		client->WindowedViewportY = (int)std::round(480.0 * multiple / dpiScale);
		LogMessage("First start: window of " + std::to_string(client->WindowedViewportX) + "x" + std::to_string(client->WindowedViewportY) + " points");
	}
#endif

	int width = client->StartupFullscreen ? client->FullscreenViewportX : client->WindowedViewportX;
	int height = client->StartupFullscreen ? client->FullscreenViewportY : client->WindowedViewportY;
	bool fullscreen = client->StartupFullscreen;

	// A test run with a fixed window size opens the window with that size, so the size does not change later
	int harnessWidth = 0, harnessHeight = 0;
	if (Harness::Get().GetWindowSize(harnessWidth, harnessHeight))
	{
		double dpiScale = std::max(window->GetDpiScale(), 1.0);
		width = (int)std::round(harnessWidth / dpiScale);
		height = (int)std::round(harnessHeight / dpiScale);
		fullscreen = false;
	}

	std::string versionString = !LaunchInfo.gameVersionString.empty() ? " (v" + LaunchInfo.gameVersionString + ")" : "";

	Rect frame = Rect::xywh(0.0, 0.0, width, height);
#ifdef __APPLE__
	if (!fullscreen)
	{
		// Put the window in the center of the screen, with its title bar below the menu bar
		Size screen = Widget::GetScreenSize();
		frame.x = std::max((screen.width - width) * 0.5, 0.0);
		frame.y = std::max((screen.height - height) * 0.5, 66.0);
	}
#endif

	window->SetWindowTitle(LaunchInfo.gameName + versionString + " - Surreal Engine");
	window->SetFrameGeometry(frame);
	viewport->SetViewportRect(0, 0, width, height);

	if (fullscreen)
		window->ShowFullscreen();
	else
		window->ShowNormal();
}

void Engine::CloseWindow()
{
	window.reset();
}

void Engine::TickWindow(float timeElapsed)
{
	if (window && engine->LaunchInfo.ue1Version > 219)
	{
		// Deus Ex on macOS: while a screen of the game is open, the mouse of the computer is free and the cursor of the
		// game follows it. So the person can reach the title bar, the green button and the menu bar, also in full screen.
		// The game draws its own cursor, so the arrow of macOS shows only outside the picture of the game.
		bool freeMouse = false;
#ifdef __APPLE__
		freeMouse = dxRootWindow && dxRootWindow->IsModalOpen() && !HarnessNoGrab();
#endif
		if ((viewport->bShowWindowsMouse() && viewport->bWindowsMouseAvailable()) || freeMouse)
			window->UnlockCursor();
		else if (!HarnessNoGrab())
			window->LockCursor();

		if (freeMouse != menuMouseFree)
		{
			menuMouseFree = freeMouse;
			window->SetOwnCursor(freeMouse);

			// Put the mouse of the computer on the cursor of the game, so that the cursor does not jump
			if (freeMouse)
			{
				Point pos = dxRootWindow->GetCursorWindowPoint();
				window->SetCursorPosition(pos.x, pos.y);
			}
		}
	}

	InputEvent(IK_MouseX, IST_Axis, 0);
	InputEvent(IK_MouseY, IST_Axis, 0);

	GameWindow::ProcessEvents();

	if (MouseMoveX != 0 || MouseMoveY != 0)
	{
		int dx = MouseMoveX;
		int dy = MouseMoveY;
		MouseMoveX = 0;
		MouseMoveY = 0;

		// Send to input subsystem.
		if (dx)
			InputEvent(IK_MouseX, IST_Axis, (float)dx);
		if (dy)
			InputEvent(IK_MouseY, IST_Axis, (float)-dy);
	}

	// As UWindowsViewport::UpdateInput in WinDrv.dll: the joystick comes after the messages of the window
	if (!gamepad)
		gamepad = std::make_unique<GamepadInput>();
	gamepad->Tick(this, timeElapsed);
}

void Engine::OnWindowPaint()
{
}

void Engine::OnWindowMouseMove(const Point& pos)
{
	if (Harness::Get().DropRealInput("mouse move"))
		return;

	if (playingAvi)
		return;

	if (engine->dxRootWindow)
	{
		if (menuMouseFree)
			engine->dxRootWindow->SetCursorFromWindow(pos);
		if (engine->dxRootWindow->OnWindowMouseMove(pos))
			return;
	}

	if (engine->LaunchInfo.ue1Version > 219)
	{
		viewport->WindowsMouseX() = (float)(pos.x * window->GetDpiScale());
		viewport->WindowsMouseY() = (float)(pos.y * window->GetDpiScale());
	}
}

void Engine::OnWindowMouseDown(const Point& pos, EInputKey key)
{
	if (Harness::Get().DropRealInput("mouse down"))
		return;

	if (playingAvi)
		return;

	if (engine->dxRootWindow && engine->dxRootWindow->OnWindowMouseDown(pos, key))
	{
		ReleaseGameInput();
		return;
	}

	InputEvent(key, IST_Press);
}

void Engine::OnWindowMouseDoubleclick(const Point& pos, EInputKey key)
{
	if (Harness::Get().DropRealInput("mouse double click"))
		return;

	if (engine->dxRootWindow && engine->dxRootWindow->OnWindowMouseDoubleclick(pos, key))
	{
		ReleaseGameInput();
		return;
	}

	// Double click event sequence is: mouse down, up, doubleclick, up
	// Since we don't have double click events in the UE1 event system, the second click
	// should be treated as a normal mouse down event.
	InputEvent(key, IST_Press);
}

void Engine::OnWindowMouseUp(const Point& pos, EInputKey key)
{
	if (Harness::Get().DropRealInput("mouse up"))
		return;

	if (playingAvi)
		return;

	if (engine->dxRootWindow && engine->dxRootWindow->OnWindowMouseUp(pos, key))
	{
		ReleaseGameInput();
		return;
	}

	InputEvent(key, IST_Release);
}

void Engine::OnWindowMouseWheel(const Point& pos, EInputKey key)
{
	if (Harness::Get().DropRealInput("mouse wheel"))
		return;

	if (playingAvi)
		return;

	if (engine->dxRootWindow && engine->dxRootWindow->OnWindowMouseWheel(pos, key))
	{
		ReleaseGameInput();
		return;
	}

	InputEvent(key, IST_Press);
	InputEvent(key, IST_Release);
}

void Engine::OnWindowRawMouseMove(int dx, int dy)
{
	if (Harness::Get().DropRealInput("raw mouse move"))
		return;

	if (playingAvi)
		return;

	if (engine->dxRootWindow && engine->dxRootWindow->OnWindowRawMouseMove(dx, dy))
		return;

	MouseMoveX += dx;
	MouseMoveY += dy;
}

void Engine::OnWindowKeyChar(std::string chars)
{
	if (Harness::Get().DropRealInput("key char"))
		return;

	if (playingAvi)
		return;

	if (engine->dxRootWindow && engine->dxRootWindow->OnWindowKeyChar(chars))
		return;

	Key(chars);
}

void Engine::OnWindowKeyDown(EInputKey key)
{
	if (Harness::Get().DropRealInput("key down"))
		return;

	if (playingAvi)
	{
		if (key == EInputKey::IK_Escape)
			skipAvi = true;
		return;
	}

	if (engine->dxRootWindow && engine->dxRootWindow->OnWindowKeyDown(key))
	{
		ReleaseGameInput();
		return;
	}

	InputEvent(key, IST_Press);
}

void Engine::OnWindowKeyUp(EInputKey key)
{
	if (Harness::Get().DropRealInput("key up"))
		return;

	if (playingAvi)
		return;

	if (engine->dxRootWindow && engine->dxRootWindow->OnWindowKeyUp(key))
	{
		ReleaseGameInput();
		return;
	}

	InputEvent(key, IST_Release);
}

void Engine::OnWindowGeometryChanged()
{
	if (window)
		LogMessage("Window geometry changed: " + std::to_string(window->GetPixelWidth()) + "x" + std::to_string(window->GetPixelHeight()) + " pixels");
}

void Engine::OnWindowClose()
{
	quit = true;
}

void Engine::OnWindowActivated()
{
	//SetPause(false);
}

void Engine::OnWindowDeactivated()
{
	//SetPause(true);
}

void Engine::OnWindowDpiScaleChanged()
{
}

void Engine::LockCursor()
{
	if (window && !HarnessNoGrab())
		window->LockCursor();
}

void Engine::UnlockCursor()
{
	if (window)
		window->UnlockCursor();
}

void Engine::Key(std::string key)
{
	if (Frame::RunState != FrameRunState::Running || playingAvi)
		return;

	if (LaunchInfo.IsDeusEx() && key == "~" && window->GetKeyState(IK_Shift))
	{
		// Did they REALLY hack UE1 to do something as lame as this??
		console->GotoState("Typing", {});
	}

	for (char c : key)
	{
		CallEvent(console, EventName::KeyType, { ExpressionValue::ByteValue(c) });
	}
}

void Engine::InputEvent(EInputKey key, EInputType type, float delta, const std::string* binding)
{
	if (Frame::RunState != FrameRunState::Running || playingAvi)
		return;

	bool handled = CallEvent(console, EventName::KeyEvent, { ExpressionValue::ByteValue(key), ExpressionValue::ByteValue(type), ExpressionValue::FloatValue(delta) }).ToBool();

	// As XInputExt::Process in Extension.dll: a key that is down does not start its command again when the system
	// repeats the key, and a key that is not down gives no release
	if (!handled && engine->dxRootWindow && key >= 0 && key < 256)
	{
		if (type == EInputType::IST_Press)
		{
			if (gameKeyDown[key])
				return;
			gameKeyDown[key] = true;
		}
		else if (type == EInputType::IST_Release)
		{
			if (!gameKeyDown[key])
				return;
			gameKeyDown[key] = false;
		}
	}

	if (!handled)
	{
		if ((type == EInputType::IST_Press || type == EInputType::IST_Axis) && key >= 0 && key < 256)
		{
			// The original adds Delta * Speed to an axis for a held key and scales all axes by 20 / DeltaSeconds
			// (UInput::Exec and UInput::ReadInput in Engine.dll), so a held key gives 20 * Speed.
			// A stick at its full way gives the same, with the part of the way between the two ends.
			if (type == EInputType::IST_Press)
				delta = 20.0f;
			else if (key == IK_JoyX || key == IK_JoyY || key == IK_JoyZ || key == IK_JoyR || key == IK_JoyU || key == IK_JoyV)
				delta *= 20.0f;
			else
				delta *= 16.0f;

			for (const std::string& command : GetSubcommands(binding ? *binding : keybindings[keynames[key]]))
			{
				auto it = inputAliases.find(command);
				if (it != inputAliases.end())
				{
					InputCommand(it->second, key, delta, type);
				}
				else
				{
					InputCommand(command, key, delta, type);
				}
			}
		}
		else if (type == EInputType::IST_Release)
		{
			for (auto it = activeInputButtons.begin(); it != activeInputButtons.end();)
			{
				if (it->second == key)
				{
					viewport->Actor()->SetBool(it->first, false);
					it = activeInputButtons.erase(it);
				}
				else
				{
					++it;
				}
			}

			for (auto it = activeInputAxes.begin(); it != activeInputAxes.end();)
			{
				if (it->first.second == key)
				{
					viewport->Actor()->SetFloat(it->first.first, 0.0f);
					it = activeInputAxes.erase(it);
				}
				else
				{
					++it;
				}
			}
		}
	}
}

// As XInputExt::Process in Extension.dll: when the window system of Deus Ex takes a key or a mouse button, the game
// input lets go of each key that it holds. If it did not, a movement key that the player releases while a screen is
// open stays active after the screen closes, and the player walks with no key down.
void Engine::ReleaseGameInput()
{
	for (bool& down : gameKeyDown)
		down = false;

	if (viewport && viewport->Actor())
	{
		for (auto& it : activeInputButtons)
			viewport->Actor()->SetBool(it.first, false);
		for (auto& it : activeInputAxes)
			viewport->Actor()->SetFloat(it.first.first, 0.0f);
	}
	activeInputButtons.clear();
	activeInputAxes.clear();
}

bool Engine::ExecCommand(const Array<std::string>& args)
{
	for (UObject* target : { static_cast<UObject*>(viewport->Actor()), static_cast<UObject*>(console) })
	{
		if (!target)
			continue;

		UFunction* func = FindEventFunction(target, args[0]);
		if (func && AllFlags(func->FuncFlags, FunctionFlags::Exec))
		{
			Array<ExpressionValue> vmArgs;
			int argindex = 0;
			for (UField* field = func->Children; field != nullptr; field = field->Next)
			{
				UProperty* prop = UObject::TryCast<UProperty>(field);
				if (!prop)
					continue;

				if (AllFlags(prop->PropFlags, PropertyFlags::ReturnParm))
					continue;

				if (!AllFlags(prop->PropFlags, PropertyFlags::Parm))
					continue;

				if (argindex + 1 < args.size())
				{
					const std::string& arg = args[1 + argindex];
					switch (prop->ValueType)
					{
					case ExpressionValueType::Nothing: vmArgs.push_back(ExpressionValue::NothingValue()); break;
					case ExpressionValueType::ValueByte: vmArgs.push_back(ExpressionValue::ByteValue(std::atoi(arg.c_str()))); break;
					case ExpressionValueType::ValueInt: vmArgs.push_back(ExpressionValue::IntValue(std::atoi(arg.c_str()))); break;
					case ExpressionValueType::ValueBool:
					{
						// The words of a bool are not case sensitive: "GoalSetPrimary Name True"
						NameString word(arg);
						vmArgs.push_back(ExpressionValue::BoolValue(word == "1" || word == "true" || word == "yes" || word == "on"));
						break;
					}
					case ExpressionValueType::ValueFloat: vmArgs.push_back(ExpressionValue::FloatValue((float)std::atof(arg.c_str()))); break;
					case ExpressionValueType::ValueString:
					{
						// As UStrProperty::ImportText: text in quotes is one string, and text with no quotes goes on to
						// the end of the command, as in "Say hello to all"
						std::string text = arg;
						size_t used = 1;
						if (!text.empty() && text.front() == '"')
						{
							text.erase(0, 1);
							while (true)
							{
								size_t quote = text.find('"');
								if (quote != std::string::npos)
								{
									text.resize(quote);
									break;
								}
								if (1 + argindex + used >= args.size())
									break;
								text += " " + args[1 + argindex + used];
								used++;
							}
						}
						else
						{
							while (1 + argindex + used < args.size())
							{
								text += " " + args[1 + argindex + used];
								used++;
							}
						}
						vmArgs.push_back(ExpressionValue::StringValue(text));
						argindex += (int)used - 1;
						break;
					}
					case ExpressionValueType::ValueName: vmArgs.push_back(ExpressionValue::NameValue(arg)); break;
					case ExpressionValueType::ValueObject:
					{
						// A class argument, for example "AugAdd AugVision". The name can have a package in front of it.
						// Other object arguments get no object.
						UClass* cls = nullptr;
						if (UObject::TryCast<UClassProperty>(prop))
						{
							size_t dot = arg.find_last_of('.');
							cls = FindLoadedClass(dot != std::string::npos ? arg.substr(dot + 1) : arg);
						}
						vmArgs.push_back(ExpressionValue::ObjectValue(cls));
						break;
					}
					default: LogMessage("Unsupported value type found in Engine.ExecCommand"); return false;
					}
				}
				else if (AllFlags(prop->PropFlags, PropertyFlags::OptionalParm))
				{
					vmArgs.push_back(ExpressionValue::NothingValue());
				}
				else
				{
					switch (prop->ValueType)
					{
					case ExpressionValueType::Nothing: vmArgs.push_back(ExpressionValue::NothingValue()); break;
					case ExpressionValueType::ValueByte: vmArgs.push_back(ExpressionValue::ByteValue(0)); break;
					case ExpressionValueType::ValueInt: vmArgs.push_back(ExpressionValue::IntValue(0)); break;
					case ExpressionValueType::ValueBool: vmArgs.push_back(ExpressionValue::BoolValue(false)); break;
					case ExpressionValueType::ValueFloat: vmArgs.push_back(ExpressionValue::FloatValue(0.0f)); break;
					case ExpressionValueType::ValueString: vmArgs.push_back(ExpressionValue::StringValue({})); break;
					case ExpressionValueType::ValueName: vmArgs.push_back(ExpressionValue::NameValue({})); break;
					case ExpressionValueType::ValueObject: vmArgs.push_back(ExpressionValue::ObjectValue(nullptr)); break;
					default: LogMessage("Unsupported value type found in Engine.ExecCommand"); return false;
					}
				}
				argindex++;
			}

			CallEvent(target, func->Name, vmArgs);
			return true;
		}
	}

	return false;
}

void Engine::InputCommand(const std::string& commands, EInputKey key, float delta, EInputType type)
{
	for (const std::string& commandline : GetSubcommands(commands))
	{
		Array<std::string> args = GetArgs(commandline);
		if (!args.empty())
		{
			std::string command = args[0];
			for (char& c : command) c = std::tolower(c);

			// As UInput::ExecInputCommands and UInput::Exec in Engine.dll: an axis event moves the axes of the binding and
			// runs no other command. A stick out of the middle gives an axis event in each frame.
			if (type == EInputType::IST_Axis && command != "axis")
				continue;

			if (command == "button" && args.size() == 2)
			{
				activeInputButtons[args[1]] = key;
			}
			else if (command == "axis" && args.size() >= 2)
			{
				// As UInput::Exec: the speed is 1 when the command has no "Speed=". The joystick bindings of the
				// Deus Ex ini write it in lower case ("Axis aBaseY speed=2").
				float speed = 1.0f;
				for (size_t i = 2; i < args.size(); i++)
				{
					if (args[i].size() > 6 && StrTools::equals_ignore_case(args[i].substr(0, 6), "Speed="))
						speed = (float)std::atof(args[i].substr(6).c_str());
				}
				activeInputAxes[{ args[1], key }] = speed * delta;
			}
			else
			{
				ExecCommand(args);
			}
		}
	}
}

void Engine::SetPause(bool value)
{
	m_GamePaused = value;
}

void Engine::LogGamePackageSHA1Sums() const
{
	auto systemPath = packages->GetSystemFolderPath();

	LogMessage("SHA1Sums of some system files:");
	LogMessage("Core.u: " + SHA1Sum::of_file(systemPath / "Core.u"));
	LogMessage("Engine.u: " + SHA1Sum::of_file(systemPath / "Engine.u"));

	if (packages->IsUnrealTournament())
	{
		LogMessage("Botpack.u: " + SHA1Sum::of_file(systemPath / "Botpack.u"));
		LogMessage("UnrealI.u: " + SHA1Sum::of_file(systemPath / "UnrealI.u"));
		LogMessage("UnrealShare.u: " + SHA1Sum::of_file(systemPath / "UnrealShare.u"));
	}
	else if (packages->IsUnreal1())
	{
		LogMessage("UnrealI.u: " + SHA1Sum::of_file(systemPath / "UnrealI.u"));
		LogMessage("UnrealShare.u: " + SHA1Sum::of_file(systemPath / "UnrealShare.u"));
	}
	else if (packages->IsKlingonHonorGuard())
	{
		LogMessage("Klingons.u: " + SHA1Sum::of_file(systemPath / "Klingons.u"));
	}
}

void Engine::GetLevelInfoObject()
{
	LevelInfo = UObject::Cast<ULevelInfo>(LevelPackage->GetUObject("LevelInfo", "LevelInfo0"));
	if (LaunchInfo.ue1Version < 300) // Unknown when this changed
	{
		for (int grr = 1; !LevelInfo && grr < 20; grr++)
			LevelInfo = UObject::Cast<ULevelInfo>(LevelPackage->GetUObject("LevelInfo", "LevelInfo" + std::to_string(grr)));
	}
	if (!LevelInfo)
		Exception::Throw("Could not find the LevelInfo object for " + LevelPackage->GetPackageName().ToString() + "!");
}

void Engine::GetLevelObject()
{
	Level = UObject::Cast<ULevel>(LevelPackage->GetUObject("Level", "MyLevel"));
	if (!Level)
		Exception::Throw("Could not find the Level object for" + LevelPackage->GetPackageName().ToString() + "!");

	if (LaunchInfo.IsDeusEx())
	{
		// Also try to find DeusExLevelInfo
		DeusExLevelInfo = UObject::Cast<UDeusExLevelInfo>(LevelPackage->GetUObject("DeusExLevelInfo", "DeusExLevelInfo0"));

		// Didn't find it. Keep searching.
		for (int grr = 1; !DeusExLevelInfo && grr < 20; grr++)
			DeusExLevelInfo = UObject::Cast<UDeusExLevelInfo>(LevelPackage->GetUObject("DeusExLevelInfo", "DeusExLevelInfo" + std::to_string(grr)));

		// Entry.dx does not have a DeusExLevelInfo
		/*
		if (!DeusExLevelInfo)
			Exception::Throw("Could not find the DeusExLevelInfo object for " + url.Map + "!");
		*/

		// Note: UConversation::BindEvents loads the object classes of the transfer and check events, as the original does
		if (UConversationList* conList = GetDeusExMission())
		{
			for (UConItem* item = conList->conversations(); item; item = item->Next())
			{
				auto conversation = UObject::Cast<UConversation>(item->ConObject());

				// Conversations persist across maps. Each map binds its own actors in PostPostBeginPlay.
				conversation->ownerRefCount() = 0;

				// Remove comments from event lists:
				while (conversation->eventList() && (EEventType)conversation->eventList()->eventType() == EEventType::Comment)
					conversation->eventList() = conversation->eventList()->nextEvent();
				UConEvent* cur = conversation->eventList();
				while (cur != nullptr)
				{
					auto next = cur->nextEvent();
					if (next && (EEventType)next->eventType() == EEventType::Comment)
					{
						cur->nextEvent() = next->nextEvent();
					}
					else
					{
						cur = next;
					}
				}
			}
		}
	}
}

void Engine::LinkActorsToLevel()
{
	// Link actors to the level
	for (UActor* actor : Level->Actors)
	{
		if (actor)
		{
			actor->XLevel() = Level;
			Level->Collision.AddToCollision(actor);
		}
	}

	// BasedActors (who is standing on me, so I carry them when I move) is native, runtime-only
	// state - never serialized - while ActorBase() (what am I standing on) is a normal property
	// that does round-trip through a package/save. Without this, an actor that starts a level (or
	// a load) already resting on a mover has its own ActorBase() pointer intact, but the mover's
	// own BasedActors list is empty, so the mover has no way to carry it along once it moves.
	for (UActor* actor : Level->Actors)
	{
		if (actor)
			actor->RelinkBasedActor();
	}

	// ChildActors (which actors do I own) has the same problem: only Owner() is a property.
	for (UActor* actor : Level->Actors)
	{
		if (actor && actor->Owner() && std::find(actor->Owner()->ChildActors.begin(), actor->Owner()->ChildActors.end(), actor) == actor->Owner()->ChildActors.end())
			actor->Owner()->AddChildActor(actor);
	}
}

const char* Engine::keynames[256] =
{
	/*00*/ "None", "LeftMouse", "RightMouse", "Cancel",
	/*04*/ "MiddleMouse", "Unknown05", "Unknown06", "Unknown07",
	/*08*/ "Backspace", "Tab", "Unknown0A", "Unknown0B",
	/*0C*/ "Unknown0C", "Enter", "Unknown0E", "Unknown0F",
	/*10*/ "Shift", "Ctrl", "Alt", "Pause",
	/*14*/ "CapsLock", "Unknown15", "Unknown16", "Unknown17",
	/*18*/ "Unknown18", "Unknown19", "Unknown1A", "Escape",
	/*1C*/ "Unknown1C", "Unknown1D", "Unknown1E", "Unknown1F",
	/*20*/ "Space", "PageUp", "PageDown", "End",
	/*24*/ "Home", "Left", "Up", "Right",
	/*28*/ "Down", "Select", "Print", "Execute",
	/*2C*/ "PrintScrn", "Insert", "Delete", "Help",
	/*30*/ "0", "1", "2", "3",
	/*34*/ "4", "5", "6", "7",
	/*38*/ "8", "9", "Unknown3A", "Unknown3B",
	/*3C*/ "Unknown3C", "Unknown3D", "Unknown3E", "Unknown3F",
	/*40*/ "Unknown40", "A", "B", "C",
	/*44*/ "D", "E", "F", "G",
	/*48*/ "H", "I", "J", "K",
	/*4C*/ "L", "M", "N", "O",
	/*50*/ "P", "Q", "R", "S",
	/*54*/ "T", "U", "V", "W",
	/*58*/ "X", "Y", "Z", "Unknown5B",
	/*5C*/ "Unknown5C", "Unknown5D", "Unknown5E", "Unknown5F",
	/*60*/ "NumPad0", "NumPad1", "NumPad2", "NumPad3",
	/*64*/ "NumPad4", "NumPad5", "NumPad6", "NumPad7",
	/*68*/ "NumPad8", "NumPad9", "GreyStar", "GreyPlus",
	/*6C*/ "Separator", "GreyMinus", "NumPadPeriod", "GreySlash",
	/*70*/ "F1", "F2", "F3", "F4",
	/*74*/ "F5", "F6", "F7", "F8",
	/*78*/ "F9", "F10", "F11", "F12",
	/*7C*/ "F13", "F14", "F15", "F16",
	/*80*/ "F17", "F18", "F19", "F20",
	/*84*/ "F21", "F22", "F23", "F24",
	/*88*/ "Unknown88", "Unknown89", "Unknown8A", "Unknown8B",
	/*8C*/ "Unknown8C", "Unknown8D", "Unknown8E", "Unknown8F",
	/*90*/ "NumLock", "ScrollLock", "Unknown92", "Unknown93",
	/*94*/ "Unknown94", "Unknown95", "Unknown96", "Unknown97",
	/*98*/ "Unknown98", "Unknown99", "Unknown9A", "Unknown9B",
	/*9C*/ "Unknown9C", "Unknown9D", "Unknown9E", "Unknown9F",
	/*A0*/ "LShift", "RShift", "LControl", "RControl",
	/*A4*/ "UnknownA4", "UnknownA5", "UnknownA6", "UnknownA7",
	/*A8*/ "UnknownA8", "UnknownA9", "UnknownAA", "UnknownAB",
	/*AC*/ "UnknownAC", "UnknownAD", "UnknownAE", "UnknownAF",
	/*B0*/ "UnknownB0", "UnknownB1", "UnknownB2", "UnknownB3",
	/*B4*/ "UnknownB4", "UnknownB5", "UnknownB6", "UnknownB7",
	/*B8*/ "UnknownB8", "UnknownB9", "Semicolon", "Equals",
	/*BC*/ "Comma", "Minus", "Period", "Slash",
	/*C0*/ "Tilde", "UnknownC1", "UnknownC2", "UnknownC3",
	/*C4*/ "UnknownC4", "UnknownC5", "UnknownC6", "UnknownC7",
	/*C8*/ "Joy1", "Joy2", "Joy3", "Joy4",
	/*CC*/ "Joy5", "Joy6", "Joy7", "Joy8",
	/*D0*/ "Joy9", "Joy10", "Joy11", "Joy12",
	/*D4*/ "Joy13", "Joy14", "Joy15", "Joy16",
	/*D8*/ "UnknownD8", "UnknownD9", "UnknownDA", "LeftBracket",
	/*DC*/ "Backslash", "RightBracket", "SingleQuote", "UnknownDF",
	/*E0*/ "JoyX", "JoyY", "JoyZ", "JoyR",
	/*E4*/ "MouseX", "MouseY", "MouseZ", "MouseW",
	/*E8*/ "JoyU", "JoyV", "UnknownEA", "UnknownEB",
	/*EC*/ "MouseWheelUp", "MouseWheelDown", "Unknown10E", "Unknown10F",
	/*F0*/ "JoyPovUp", "JoyPovDown", "JoyPovLeft", "JoyPovRight",
	/*F4*/ "UnknownF4", "UnknownF5", "Attn", "CrSel",
	/*F8*/ "ExSel", "ErEof", "Play", "Zoom",
	/*FC*/ "NoName", "PA1", "OEMClear", ""
};
