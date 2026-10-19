
#include "Precomp.h"
#include "USurrealAudioDevice.h"
#include "Engine.h"
#include "Package/PackageManager.h"
#include "Package/IniProperty.h"
#include "Packages/Engine/UViewport.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/Actors/Pawn/UPawn.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Resources/UMusic.h"
#include "Packages/Engine/Resources/USound.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Audio/AudioSource.h"
#include "Utils/File.h"
#include "Utils/Logger.h"

static float square(float x) { return x * x; }

static uint8_t FractionToVolume(double fraction)
{
	return (uint8_t)std::round(std::clamp(fraction, 0.0, 1.0) * 255.0);
}

// HP2's scripts use the volumes of its ALAudio, which are floats from 0 to 1, while ours are bytes like Galaxy's.
// Its options page shows int(volume * 100) on the sliders, so it gets the slider step plus half a step: the int() can't drop that to the step
// below, and opening the page again doesn't creep the volume down.
static std::string VolumeToString(uint8_t volume)
{
	if (!engine->LaunchInfo.IsHarryPotter2())
		return IniPropertyConverter<uint8_t>::ToString(volume);
	int percent = (int)std::round(volume * 100.0f / 255.0f);
	return IniPropertyConverter<float>::ToString((percent + 0.5f) / 100.0f);
}

static uint8_t VolumeFromString(const std::string& value)
{
	if (!engine->LaunchInfo.IsHarryPotter2())
		return IniPropertyConverter<uint8_t>::FromString(value);
	return FractionToVolume(std::atof(value.c_str()));
}

// The ini always has bytes, but older builds stored HP2's 0 to 1 volumes there as they came, which read as nearly silent
static uint8_t VolumeFromIni(const IniFile& iniFile, const NameString& section, const NameString& keyName, uint8_t defaultValue)
{
	std::string value = iniFile.GetValue(section, keyName, IniPropertyConverter<uint8_t>::ToString(defaultValue));
	if (value.find('.') != std::string::npos)
		return FractionToVolume(std::atof(value.c_str()));
	return IniPropertyConverter<uint8_t>::FromString(value);
}

std::string USurrealAudioDevice::GetPropertyAsString(const NameString& propertyName) const
{
	if (propertyName == "Class")
		return "class'" + Class + "'";
	else if (propertyName == "UseFilter")
		return IniPropertyConverter<bool>::ToString(UseFilter);
	else if (propertyName == "UseSurround")
		return IniPropertyConverter<bool>::ToString(UseSurround);
	else if (propertyName == "UseStereo")
		return IniPropertyConverter<bool>::ToString(UseStereo);
	else if (propertyName == "UseCDMusic")
		return IniPropertyConverter<bool>::ToString(UseCDMusic);
	else if (propertyName == "UseDigitalMusic")
		return IniPropertyConverter<bool>::ToString(UseDigitalMusic);
	else if (propertyName == "UseSpatial")
		return IniPropertyConverter<bool>::ToString(UseSpatial);
	else if (propertyName == "UseReverb")
		return IniPropertyConverter<bool>::ToString(UseReverb);
	else if (propertyName == "Use3dHardware")
		return IniPropertyConverter<bool>::ToString(Use3dHardware);
	else if (propertyName == "LowSoundQuality")
		return IniPropertyConverter<bool>::ToString(LowSoundQuality);
	else if (propertyName == "ReverseStereo")
		return IniPropertyConverter<bool>::ToString(ReverseStereo);
	else if (propertyName == "Latency")
		return IniPropertyConverter<int>::ToString(Latency);
	else if (propertyName == "OutputRate")
		return IniPropertyConverter<AudioFrequency>::ToString(OutputRate);
	else if (propertyName == "Channels")
		return IniPropertyConverter<int>::ToString(Channels);
	else if (propertyName == "MusicVolume")
		return VolumeToString(MusicVolume);
	else if (propertyName == "SoundVolume")
		return VolumeToString(SoundVolume);
	else if (propertyName == "AmbientFactor")
		return IniPropertyConverter<float>::ToString(AmbientFactor);

	LogMessage("Queried unknown property for SurrealAudioDevice: " + propertyName.ToString());
	return {};
}

void USurrealAudioDevice::SetPropertyFromString(const NameString& propertyName, const std::string& value)
{
	if (propertyName == "UseFilter")
		UseFilter = IniPropertyConverter<bool>::FromString(value);
	else if (propertyName == "UseSurround")
		UseSurround = IniPropertyConverter<bool>::FromString(value);
	else if (propertyName == "UseStereo")
		UseStereo = IniPropertyConverter<bool>::FromString(value);
	else if (propertyName == "UseCDMusic")
		UseCDMusic = IniPropertyConverter<bool>::FromString(value);
	else if (propertyName == "UseDigitalMusic")
		UseDigitalMusic = IniPropertyConverter<bool>::FromString(value);
	else if (propertyName == "UseSpatial")
		UseSpatial = IniPropertyConverter<bool>::FromString(value);
	else if (propertyName == "UseReverb")
		UseReverb = IniPropertyConverter<bool>::FromString(value);
	else if (propertyName == "Use3dHardware")
		Use3dHardware = IniPropertyConverter<bool>::FromString(value);
	else if (propertyName == "LowSoundQuality")
		LowSoundQuality = IniPropertyConverter<bool>::FromString(value);
	else if (propertyName == "ReverseStereo")
		ReverseStereo = IniPropertyConverter<bool>::FromString(value);
	else if (propertyName == "Latency")
		Latency = IniPropertyConverter<int>::FromString(value);
	else if (propertyName == "OutputRate")
		OutputRate = IniPropertyConverter<AudioFrequency>::FromString(value);
	else if (propertyName == "Channels")
		Channels = IniPropertyConverter<int>::FromString(value);
	else if (propertyName == "MusicVolume")
		MusicVolume = VolumeFromString(value);
	else if (propertyName == "SoundVolume")
		SoundVolume = VolumeFromString(value);
	else if (propertyName == "AmbientFactor")
		AmbientFactor = IniPropertyConverter<float>::FromString(value);
	else
		LogMessage("Setting unknown property for SurrealAudioDevice: " + propertyName.ToString());

	if (propertyName == "MusicVolume")
		engine->packages->SetIniValue("System", Class, propertyName, IniPropertyConverter<uint8_t>::ToString(MusicVolume));
	else if (propertyName == "SoundVolume")
		engine->packages->SetIniValue("System", Class, propertyName, IniPropertyConverter<uint8_t>::ToString(SoundVolume));
	else
		engine->packages->SetIniValue("System", Class, propertyName, value);
}

void USurrealAudioDevice::LoadProperties(const NameString& from)
{
	NameString name_from = from;

	if (from == "")
		name_from = NameString(Class);

	UseFilter = IniPropertyConverter<bool>::FromIniFile(*engine->packages->GetIniFile("System"), name_from, "UseFilter", UseFilter);
	UseSurround = IniPropertyConverter<bool>::FromIniFile(*engine->packages->GetIniFile("System"), name_from, "UseSurround", UseSurround);
	UseStereo = IniPropertyConverter<bool>::FromIniFile(*engine->packages->GetIniFile("System"), name_from, "UseStereo", UseStereo);
	UseCDMusic = IniPropertyConverter<bool>::FromIniFile(*engine->packages->GetIniFile("System"), name_from, "UseCDMusic", UseCDMusic);
	UseDigitalMusic = IniPropertyConverter<bool>::FromIniFile(*engine->packages->GetIniFile("System"), name_from, "UseDigitalMusic", UseDigitalMusic);
	UseSpatial = IniPropertyConverter<bool>::FromIniFile(*engine->packages->GetIniFile("System"), name_from, "UseSpatial", UseSpatial);
	UseReverb = IniPropertyConverter<bool>::FromIniFile(*engine->packages->GetIniFile("System"), name_from, "UseReverb", UseReverb);
	Use3dHardware = IniPropertyConverter<bool>::FromIniFile(*engine->packages->GetIniFile("System"), name_from, "Use3dHardware", Use3dHardware);
	LowSoundQuality = IniPropertyConverter<bool>::FromIniFile(*engine->packages->GetIniFile("System"), name_from, "LowSoundQuality", LowSoundQuality);
	ReverseStereo = IniPropertyConverter<bool>::FromIniFile(*engine->packages->GetIniFile("System"), name_from, "ReverseStereo", ReverseStereo);
	Latency = IniPropertyConverter<int>::FromIniFile(*engine->packages->GetIniFile("System"), name_from, "Latency", Latency);
	OutputRate = IniPropertyConverter<AudioFrequency>::FromIniFile(*engine->packages->GetIniFile("System"), name_from, "OutputRate", OutputRate);
	Channels = IniPropertyConverter<int>::FromIniFile(*engine->packages->GetIniFile("System"), name_from, "Channels", Channels);
	MusicVolume = VolumeFromIni(*engine->packages->GetIniFile("System"), name_from, "MusicVolume", MusicVolume);
	SoundVolume = VolumeFromIni(*engine->packages->GetIniFile("System"), name_from, "SoundVolume", SoundVolume);
	AmbientFactor = IniPropertyConverter<float>::FromIniFile(*engine->packages->GetIniFile("System"), name_from, "AmbientFactor", AmbientFactor);
}

void USurrealAudioDevice::SaveConfig()
{
	engine->packages->SetIniValue("System", Class, "UseFilter", IniPropertyConverter<bool>::ToString(UseFilter));
	engine->packages->SetIniValue("System", Class, "UseSurround", IniPropertyConverter<bool>::ToString(UseSurround));
	engine->packages->SetIniValue("System", Class, "UseStereo", IniPropertyConverter<bool>::ToString(UseStereo));
	engine->packages->SetIniValue("System", Class, "UseCDMusic", IniPropertyConverter<bool>::ToString(UseCDMusic));
	engine->packages->SetIniValue("System", Class, "UseDigitalMusic", IniPropertyConverter<bool>::ToString(UseDigitalMusic));
	engine->packages->SetIniValue("System", Class, "UseSpatial", IniPropertyConverter<bool>::ToString(UseSpatial));
	engine->packages->SetIniValue("System", Class, "UseReverb", IniPropertyConverter<bool>::ToString(UseReverb));
	engine->packages->SetIniValue("System", Class, "Use3dHardware", IniPropertyConverter<bool>::ToString(Use3dHardware));
	engine->packages->SetIniValue("System", Class, "LowSoundQuality", IniPropertyConverter<bool>::ToString(LowSoundQuality));
	engine->packages->SetIniValue("System", Class, "ReverseStereo", IniPropertyConverter<bool>::ToString(ReverseStereo));
	engine->packages->SetIniValue("System", Class, "Latency", IniPropertyConverter<int>::ToString(Latency));
	engine->packages->SetIniValue("System", Class, "OutputRate", IniPropertyConverter<AudioFrequency>::ToString(OutputRate));
	engine->packages->SetIniValue("System", Class, "Channels", IniPropertyConverter<int>::ToString(Channels));
	engine->packages->SetIniValue("System", Class, "MusicVolume", IniPropertyConverter<uint8_t>::ToString(MusicVolume));
	engine->packages->SetIniValue("System", Class, "SoundVolume", IniPropertyConverter<uint8_t>::ToString(SoundVolume));
	engine->packages->SetIniValue("System", Class, "AmbientFactor", IniPropertyConverter<float>::ToString(AmbientFactor));
}

void USurrealAudioDevice::InitDevice()
{
	// TODO: Add configurable option for audio device
	// TODO: Add configurable option for audio output frequency
	// TODO: Add option for number of sound channels
	// TODO: Add option for music buffer count
	// TODO: Add option for music buffer size
	// m_Device = AudioDevice::Create(48000, 256, 16, 256);
	m_Device = AudioDevice::Create(OutputRate.frequency, 256, 16, 256);
	LogMessage("Audio device initialized");
}

void USurrealAudioDevice::ShutdownDevice()
{
	m_Device.reset();
	LogMessage("Audio device has been shut down");
}

void USurrealAudioDevice::SetViewport(UViewport* InViewport)
{
	if (m_Viewport != InViewport)
	{
		StopSounds();

		m_Viewport = InViewport;

		if (m_Viewport)
		{
			// HP2's PlayerPawn.Song is a file name string, not a music object (see PlayMusicFile)
			if (!engine->LaunchInfo.IsHarryPotter2() && m_Viewport->Actor()->Song() && m_Viewport->Actor()->Transition() == MTRAN_None)
				m_Viewport->Actor()->Transition() = MTRAN_Instant;

			PlayingSounds.resize(std::min(Channels, m_Device->GetTotalChannels()));
		}
	}
}

void USurrealAudioDevice::Update(const mat4& listener)
{
	StartAmbience();
	UpdateAmbience();
	UpdateSounds(listener);
	UpdateMusic();

	m_Device->SetMusicVolume(MusicVolume / 255.0f);
	m_Device->SetSoundVolume(Muted ? 0.0f : SoundVolume / 255.0f * 0.5f);
	m_Device->Update();
}

bool USurrealAudioDevice::Exec(const Array<std::string>& args)
{
	std::string command = args[0];
	for (char& c : command) c = std::toupper(c);

	// HP2's HPConsole sends MUTESOUNDS every tick while a cutscene is skipped and UNMUTESOUNDS once at the end (handled by its ALAudio).
	// The skipped dialogue and effects must not be heard, so they are stopped and new ones aren't started. Ambient sounds keep going silently.
	if (command == "MUTESOUNDS")
	{
		if (!Muted)
		{
			for (size_t i = 0; i < PlayingSounds.size(); i++)
			{
				if ((PlayingSounds[i].Id & 14) != SLOT_Ambient * 2)
					StopSound(i);
			}
			Muted = true;
		}
		return true;
	}
	else if (command == "UNMUTESOUNDS")
	{
		Muted = false;
		return true;
	}
	else if (command == "SETVOLUMES")
	{
		// HP2's options page: "SETVOLUMES MUSIC=0.5" or "SETVOLUMES SOUND=0.5", from 0 to 1. The page sets the ini values separately
		for (size_t i = 1; i < args.size(); i++)
		{
			std::string arg = args[i];
			for (char& c : arg) c = std::toupper(c);
			if (arg.rfind("MUSIC=", 0) == 0)
				MusicVolume = FractionToVolume(std::atof(arg.c_str() + 6));
			else if (arg.rfind("SOUND=", 0) == 0)
				SoundVolume = FractionToVolume(std::atof(arg.c_str() + 6));
		}
		return true;
	}
	return false;
}

void USurrealAudioDevice::StartAmbience()
{
	if (!m_Viewport || !m_Viewport->Actor())
		return;

	bool Realtime = m_Viewport->IsRealtime() && m_Viewport->Actor()->Level()->Pauser() == "";
	if (Realtime)
	{
		UActor* ViewActor = m_Viewport->Actor()->ViewTarget() ? m_Viewport->Actor()->ViewTarget() : m_Viewport->Actor();
		int actorIndex = 0;
		for (UActor* Actor : m_Viewport->Actor()->XLevel()->Actors)
		{
			if (Actor && Actor->AmbientSound() && dist_squared(ViewActor->Location(), Actor->Location()) <= square(Actor->WorldSoundRadius()))
			{
				int Id = actorIndex * 16 + SLOT_Ambient * 2;
				bool foundSound = false;
				for (size_t j = 0; j < PlayingSounds.size(); j++)
				{
					if (PlayingSounds[j].Id == Id)
					{
						foundSound = true;
						break;
					}
				}
				if (!foundSound)
					PlaySound(Actor, Id, Actor->AmbientSound(), Actor->Location(), AmbientFactor * Actor->SoundVolume() / 255.0f, Actor->WorldSoundRadius(), Actor->SoundPitch() / 64.0f, false);
			}
			actorIndex++;
		}
	}
}

void USurrealAudioDevice::UpdateAmbience()
{
	if (!m_Viewport || !m_Viewport->Actor())
		return;

	UActor* ViewActor = m_Viewport->Actor()->ViewTarget() ? m_Viewport->Actor()->ViewTarget() : m_Viewport->Actor();
	bool Realtime = m_Viewport->IsRealtime() && m_Viewport->Actor()->Level()->Pauser() == "";
	for (size_t i = 0; i < PlayingSounds.size(); i++)
	{
		PlayingSound& Playing = PlayingSounds[i];
		if ((Playing.Id & 14) == SLOT_Ambient * 2)
		{
			if (Playing.Actor->bDeleteMe() || dist_squared(ViewActor->Location(), Playing.Actor->Location()) > square(Playing.Actor->WorldSoundRadius()) || Playing.Actor->AmbientSound() != Playing.Sound || !Realtime)
			{
				// Ambient sound went out of range
				StopSound(i);
			}
			else
			{
				// Update basic sound properties
				Playing.Volume = 2.0f * (AmbientFactor * Playing.Actor->SoundVolume() / 255.0f);
				Playing.Radius = Playing.Actor->WorldSoundRadius();
				Playing.Pitch = Playing.Actor->SoundPitch() / 64.0f;
			}
		}
	}
}

//
// Deliberately stores no state on PlayingSound. The slot is already packed into Id by
// NActor::PlaySound as (slot << 1), and this file already decodes it that way for
// SLOT_Ambient, so SLOT_Talk is recoverable the same way.
//
// PropertyOffsets only resolves the lip-sync properties inside its IsDeusEx() branch, so an
// unset offset doubles as the "this game has no lip sync" test: other games return on the
// first line and observe no behaviour change at all.
static bool HasLipSync()
{
	return PropOffsets_Pawn.nextPhoneme.DataOffset != ~(size_t)0;
}

void USurrealAudioDevice::UpdateLipSync(PlayingSound& Playing)
{
	if (!HasLipSync() || !Playing.Actor || !engine->LevelInfo)
		return;
	if ((Playing.Id & 14) != SLOT_Talk * 2)
		return;

	UPawn* pawn = UObject::TryCast<UPawn>(Playing.Actor);
	if (!pawn)
		return;

	float elapsedTime = engine->LevelInfo->TimeSeconds() - Playing.StartTime;
	uint8_t letter = Playing.Sound->GetLipsyncLetterAt(std::round(elapsedTime * 10.0f) / 10.0f); // Update 10 times per second, DX has a tween time of 0.1 seconds

	if (!letter)
		return;

	pawn->bIsSpeaking() = true;
	pawn->nextPhoneme() = std::string(1, letter);
}

// Called wherever a slot is torn down, so the mouth does not freeze mid-vowel.
void USurrealAudioDevice::ClearLipSync(PlayingSound& Playing)
{
	if (!HasLipSync() || !Playing.Actor)
		return;
	if ((Playing.Id & 14) != SLOT_Talk * 2)
		return;

	if (UPawn* pawn = UObject::TryCast<UPawn>(Playing.Actor))
	{
		pawn->bIsSpeaking() = false;
		pawn->nextPhoneme() = "X";   // X == MouthClosed
	}
}

void USurrealAudioDevice::UpdateSounds(const mat4& listener)
{
	if (!m_Viewport || !m_Viewport->Actor())
		return;

	UActor* ViewActor = m_Viewport->Actor()->ViewTarget() ? m_Viewport->Actor()->ViewTarget() : m_Viewport->Actor();
	for (size_t i = 0; i < PlayingSounds.size(); i++)
	{
		PlayingSound& Playing = PlayingSounds[i];

		if (Playing.Id != 0)
		{
			// Update positioning from actor, if available
			if (Playing.Actor)
				Playing.Location = Playing.Actor->Location();

			// Update the priority
			Playing.Priority = SoundPriority(m_Viewport, Playing.Location, Playing.Volume, Playing.Radius);

			UpdateLipSync(Playing);

			// Update the sound.
			if (Playing.IsActive)
			{
				if (m_Device->IsPlaying((int)i))
				{
					m_Device->UpdateSound((int)i, Playing.Sound, Playing.Location, Playing.Volume, Playing.Radius, Playing.Pitch);
				}
				else
				{
					ClearLipSync(Playing);
					PlayingSounds[i] = {};
				}
			}
			else
			{
				m_Device->PlaySound((int)i, Playing.Sound, Playing.Location, Playing.Volume, Playing.Radius, Playing.Pitch);
				Playing.IsActive = true;
			}
		}
	}
}

void USurrealAudioDevice::UpdateMusic()
{
	// HP2's scripts drive music directly through PlayMusic/StopMusic (PlayerPawn.Song only records the file name)
	if (engine->LaunchInfo.IsHarryPotter2())
		return;

	if (m_Viewport && m_Viewport->Actor() && m_Viewport->Actor()->Transition() != MTRAN_None)
	{
		// To do: this needs to fade out the old song before switching

		if (CurrentSong)
		{
			m_Device->PlayMusic({});
			CurrentSong = nullptr;
		}

		CurrentSong = m_Viewport->Actor()->Song();
		CurrentSection = m_Viewport->Actor()->SongSection();

		if (CurrentSong && UseDigitalMusic)
		{
			int subsong = CurrentSection != 255 ? CurrentSection : 0;

			std::unique_ptr<AudioSource> source;
			if (CurrentSong->Format == "mp3" || CurrentSong->Format == "mp2")
				source = AudioSource::CreateMp3(CurrentSong->Data);
			else if (CurrentSong->Format == "ogg" || CurrentSong->Format == "event") // Some ogg files in Unreal 227 have event as format for some reason
				source = AudioSource::CreateOgg(CurrentSong->Data, true);
			else if (CurrentSong->Format == "wav")
				source = AudioSource::CreateWav(CurrentSong->Data);
			else
				source = AudioSource::CreateMod(CurrentSong->Data, true, subsong);

			if (source)
				m_Device->PlayMusic(std::move(source));
		}

		m_Viewport->Actor()->Transition() = MTRAN_None;
	}
}

bool USurrealAudioDevice::PlaySound(UActor* Actor, int Id, USound* Sound, vec3 Location, float Volume, float Radius, float Pitch, bool isTalk)
{
	if (Radius <= 0.0) // Seems we have zero radius values. Lovely.
		Radius = 1500.0f;

	if (isTalk && engine->LaunchInfo.IsDeusEx())
	{
		// Should this still be directional?
		Volume *= 2.0f;
	}
	else
	{
		// Attempt to normalize volume around 1.0 as the values used by the original games are just really broken in general.
		if (Volume >= 8.0f)
			Volume = 0.8f; // Special check for announcer garbage
		else
			Volume = (Volume - 1.0f) * 0.25f + 1.0f;
	}

	if (!m_Viewport || !Sound)
		return false;

	if (Muted && (Id & 14) != SLOT_Ambient * 2)
		return false;

	// Allocate a new slot if requested
	if ((Id & 14) == 2 * SLOT_None)
		Id = 16 * --FreeSlot;

	float Priority = SoundPriority(m_Viewport, Location, Volume, Radius);

	// If already playing, stop it
	size_t Index = PlayingSounds.size();
	float BestPriority = Priority;
	for (size_t i = 0; i < PlayingSounds.size(); i++)
	{
		PlayingSound& Playing = PlayingSounds[i];
		if ((Playing.Id & ~1) == (Id & ~1))
		{
			// Skip if not interruptable.
			if (Id & 1)
				return 0;

			// Stop the sound.
			Index = i;
			break;
		}
		else if (Playing.Priority <= BestPriority)
		{
			Index = i;
			BestPriority = Playing.Priority;
		}
	}

	// If no sound, or its priority is overruled, stop it
	if (Index == PlayingSounds.size())
		return 0;

	Sound->GetSound();
	if (!Sound->handle) // Format we can't decode
		return false;

	// Put the sound on the play-list
	StopSound(Index);
	PlayingSounds[Index] = PlayingSound(Actor, Id, Sound, Location, Volume, Radius, Pitch, Priority);
	PlayingSounds[Index].StartTime = engine->LevelInfo->TimeSeconds();

	return true;
}

void USurrealAudioDevice::ActorDestroyed(UActor* Actor)
{
	for (size_t i = 0; i < PlayingSounds.size(); i++)
	{
		if (PlayingSounds[i].Actor == Actor)
		{
			if ((PlayingSounds[i].Id & 14) == SLOT_Ambient * 2)
			{
				// Stop ambient sound when actor dies
				StopSound(i);
			}
			else
			{
				// Unbind regular sounds from actors
				PlayingSounds[i].Actor = nullptr;
			}
		}
	}
}

void USurrealAudioDevice::StopSound(UActor* Actor, int Id)
{
	for (size_t i = 0; i < PlayingSounds.size(); i++)
	{
		if (PlayingSounds[i].Actor == Actor && PlayingSounds[i].Id == Id)
		{
			StopSound(i);
			break;
		}
	}
}

void USurrealAudioDevice::StopActorSounds(UActor* Actor, USound* Sound, int Slot)
{
	for (size_t i = 0; i < PlayingSounds.size(); i++)
	{
		const PlayingSound& Playing = PlayingSounds[i];
		// NActor::PlaySound packs the slot into Id as (slot << 1)
		if (Playing.Actor == Actor && (!Sound || Playing.Sound == Sound) && (Slot < 0 || ((Playing.Id >> 1) & 7) == Slot))
			StopSound(i);
	}
}

int USurrealAudioDevice::PlayMusicFile(const std::string& song, float fadeInTime)
{
	if (!UseDigitalMusic || song.empty())
		return 0;

	// Scripts name songs with or without the .ogg extension
	fs::path filename = engine->packages->GetRootFolderPath() / "Music" / song;
	if (!filename.has_extension())
		filename += ".ogg";

	if (!fs::exists(filename))
	{
		LogMessage("Music file not found: " + filename.string());
		return 0;
	}

	// To do: fade in, and HP2 can have more than one song playing (each with its own handle)
	std::unique_ptr<AudioSource> source = AudioSource::CreateOgg(File::read_all_bytes(filename.string()), true);
	if (!source)
		return 0;

	m_Device->PlayMusic(std::move(source));
	CurrentMusicHandle = NextMusicHandle++;
	LogMessage("Playing music " + filename.filename().string() + " (handle " + std::to_string(CurrentMusicHandle) + ")");
	return CurrentMusicHandle;
}

void USurrealAudioDevice::StopMusicHandle(int handle, float fadeOutTime)
{
	if (handle != 0 && handle == CurrentMusicHandle)
		StopAllMusic(fadeOutTime);
}

void USurrealAudioDevice::StopAllMusic(float fadeOutTime)
{
	// To do: fade out
	m_Device->PlayMusic({});
	CurrentMusicHandle = 0;
}

void USurrealAudioDevice::StopSound(size_t index)
{
	PlayingSound& Playing = PlayingSounds[index];

	if (Playing.IsActive)
	{
		m_Device->StopSound((int)index);
		Playing.IsActive = false;
	}

	ClearLipSync(Playing);
	PlayingSounds[index] = {};
}

void USurrealAudioDevice::StopSounds()
{
	for (size_t i = 0; i < PlayingSounds.size(); i++)
		StopSound(i);

	m_Device->PlayMusic(nullptr);
	m_Viewport = nullptr;

	// A new level never starts muted, even if a skip was cut short by the level change
	Muted = false;
}

void USurrealAudioDevice::BreakpointTriggered()
{
	if (m_Device)
	{
		m_Device->SetSoundVolume(0.0f);
		m_Device->Update();
	}
}

void USurrealAudioDevice::AddStats(Array<std::string>& lines)
{
	const int bufsize = 1024;
	char buffer[bufsize];
	int index = 0;
	for (const PlayingSound& sound : PlayingSounds)
	{
		if (sound.IsActive)
		{
			std::snprintf(buffer, bufsize - 1, "Channel %2i: Vol: %05.2f %s", index, sound.Volume, sound.Sound->Name.ToString().c_str());
		}
		else
		{
			if (index >= 10)
				std::snprintf(buffer, bufsize - 1, "Channel %i:  None", index);
			else
				std::snprintf(buffer, bufsize - 1, "Channel %i: None", index);
		}
		buffer[bufsize - 1] = 0;
		lines.push_back(buffer);
		index++;
	}
}

float USurrealAudioDevice::SoundPriority(UViewport* Viewport, vec3 Location, float Volume, float Radius)
{
	UActor* target = Viewport->Actor();
	if (target && Viewport->Actor()->ViewTarget())
		target = Viewport->Actor()->ViewTarget();
	return target ? std::max(Volume * (1.0f - length(Location - target->Location()) / Radius), 0.0f) : 0.0f;
}
