#include "AudioFileWebSocketSender.h"

#include "IWebSocket.h"
#include "WebSocketsModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundWave.h"
#include "HAL/PlatformFilemanager.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/BulkData.h"
#include "Engine/Engine.h"
#include "Audio.h"
#include "Misc/Base64.h"
#include "MediaPlayer.h"
#include "MediaSoundComponent.h"
#include "FileMediaSource.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <shellapi.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

AAudioFileWebSocketSender::AAudioFileWebSocketSender()
{
	PrimaryActorTick.bCanEverTick = false;

	WebSocketURL = TEXT("wss://jaglak.onrender.com");
	bAutoConnect = true;
	bAutoPlayReceivedAudio = true;
	bAutoPlayWithWindowsPlayer = true; // Auto-play with Windows Media Player
	AudioPlaybackVolume = 1.0f;
	AudioComponent = nullptr;
	MediaPlayer = nullptr;
	MediaSoundComponent = nullptr;
	LastReceivedAudioFilePath = TEXT("");
}

void AAudioFileWebSocketSender::BeginPlay()
{
	Super::BeginPlay();

	// Create audio component if it doesn't exist
	if (!AudioComponent)
	{
		AudioComponent = NewObject<UAudioComponent>(this);
		if (AudioComponent)
		{
			AudioComponent->SetVolumeMultiplier(AudioPlaybackVolume);
			AudioComponent->bAutoActivate = false;
			AudioComponent->RegisterComponent();
		}
	}

	// Create media player and sound component for MP3 playback
	if (!MediaPlayer)
	{
		MediaPlayer = NewObject<UMediaPlayer>(this);
		if (MediaPlayer)
		{
			MediaPlayer->PlayOnOpen = true;
			MediaPlayer->SetLooping(false);
			MediaPlayer->SetNativeVolume(AudioPlaybackVolume);
			
			// Bind event handlers for debugging
			MediaPlayer->OnMediaOpened.AddDynamic(this, &AAudioFileWebSocketSender::OnMediaOpened);
			MediaPlayer->OnMediaOpenFailed.AddDynamic(this, &AAudioFileWebSocketSender::OnMediaOpenFailed);
			MediaPlayer->OnEndReached.AddDynamic(this, &AAudioFileWebSocketSender::OnMediaPlayerMediaEvent);
			MediaPlayer->OnPlaybackResumed.AddDynamic(this, &AAudioFileWebSocketSender::OnMediaPlayerMediaEvent);
			MediaPlayer->OnPlaybackSuspended.AddDynamic(this, &AAudioFileWebSocketSender::OnMediaPlayerMediaEvent);
		}
	}

	if (!MediaSoundComponent)
	{
		MediaSoundComponent = NewObject<UMediaSoundComponent>(this);
		if (MediaSoundComponent && MediaPlayer)
		{
			MediaSoundComponent->bAutoActivate = true;
			MediaSoundComponent->SetMediaPlayer(MediaPlayer);
			MediaSoundComponent->Channels = EMediaSoundChannels::Stereo;
			MediaSoundComponent->DynamicRateAdjustment = false;
			MediaSoundComponent->RegisterComponent();
			
			UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: Media components initialized successfully"));
		}
	}

	if (bAutoConnect)
	{
		Connect();
	}
}

void AAudioFileWebSocketSender::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Stop and cleanup audio component
	if (AudioComponent)
	{
		AudioComponent->Stop();
		AudioComponent = nullptr;
	}

	// Stop and cleanup media player
	if (MediaPlayer)
	{
		MediaPlayer->Close();
		MediaPlayer = nullptr;
	}

	if (MediaSoundComponent)
	{
		MediaSoundComponent = nullptr;
	}

	Disconnect();
	Super::EndPlay(EndPlayReason);
}

void AAudioFileWebSocketSender::Connect()
{
	if (WebSocket.IsValid() && WebSocket->IsConnected())
	{
		return;
	}

	if (WebSocketURL.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("AudioFileWebSocketSender: WebSocket URL is empty"));
		return;
	}

	WebSocket = FWebSocketsModule::Get().CreateWebSocket(WebSocketURL);

	if (!WebSocket.IsValid())
	{
		UE_LOG(LogTemp, Error, TEXT("AudioFileWebSocketSender: Failed to create WebSocket for %s"), *WebSocketURL);
		return;
	}

	WebSocket->OnConnected().AddUObject(this, &AAudioFileWebSocketSender::OnWebSocketConnected);
	WebSocket->OnConnectionError().AddUObject(this, &AAudioFileWebSocketSender::OnWebSocketConnectionError);
	WebSocket->OnClosed().AddUObject(this, &AAudioFileWebSocketSender::OnWebSocketClosed);
	WebSocket->OnMessage().AddUObject(this, &AAudioFileWebSocketSender::OnWebSocketMessage);
	WebSocket->OnRawMessage().AddUObject(this, &AAudioFileWebSocketSender::OnWebSocketRawMessage);

	WebSocket->Connect();
	UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: Connecting to %s"), *WebSocketURL);
}

void AAudioFileWebSocketSender::Disconnect()
{
	if (WebSocket.IsValid())
	{
		if (WebSocket->IsConnected())
		{
			WebSocket->Close();
		}

		WebSocket.Reset();
	}
}

void AAudioFileWebSocketSender::SendAudioFile(const FString& FilePath)
{
	if (!WebSocket.IsValid() || !WebSocket->IsConnected())
	{
		FString Reason = TEXT("WebSocket is not connected");
		UE_LOG(LogTemp, Warning, TEXT("AudioFileWebSocketSender: %s"), *Reason);
		OnAudioFileSendFailed.Broadcast(Reason);
		return;
	}

	if (FilePath.IsEmpty())
	{
		FString Reason = TEXT("File path is empty");
		OnAudioFileSendFailed.Broadcast(Reason);
		return;
	}

	FString AbsolutePath = FilePath;
	if (!FPaths::FileExists(AbsolutePath))
	{
		AbsolutePath = FPaths::ConvertRelativePathToFull(FilePath);
	}

	TArray<uint8> FileBytes;
	if (!FFileHelper::LoadFileToArray(FileBytes, *AbsolutePath))
	{
		FString Reason = FString::Printf(TEXT("Failed to load audio file: %s"), *AbsolutePath);
		UE_LOG(LogTemp, Error, TEXT("AudioFileWebSocketSender: %s"), *Reason);
		OnAudioFileSendFailed.Broadcast(Reason);
		return;
	}

	WebSocket->Send(FileBytes.GetData(), FileBytes.Num(), true);

	UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: Sent audio file '%s' (%d bytes)"), *AbsolutePath, FileBytes.Num());
	OnAudioFileSent.Broadcast(AbsolutePath);
}

void AAudioFileWebSocketSender::OnWebSocketConnected()
{
	UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: WebSocket connected"));
}

void AAudioFileWebSocketSender::OnWebSocketConnectionError(const FString& Error)
{
	UE_LOG(LogTemp, Error, TEXT("AudioFileWebSocketSender: Connection error: %s"), *Error);
	OnAudioFileSendFailed.Broadcast(Error);
	WebSocket.Reset();
}

void AAudioFileWebSocketSender::OnWebSocketClosed(int32 StatusCode, const FString& Reason, bool bWasClean)
{
	UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: WebSocket closed (%d, clean=%d). Reason: %s"), StatusCode, bWasClean, *Reason);
}

void AAudioFileWebSocketSender::OnWebSocketMessage(const FString& Message)
{
	UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: Received message: %s"), *Message);

	TSharedPtr<FJsonObject> JsonObject;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Message);
	if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid())
	{
		FString TypeString;
		if (JsonObject->TryGetStringField(TEXT("type"), TypeString) && TypeString.Equals(TEXT("audio"), ESearchCase::IgnoreCase))
		{
			FString AudioData;
			if (JsonObject->TryGetStringField(TEXT("audio"), AudioData))
			{
				FString SavedPath;
				if (SaveAudioFileFromBase64(AudioData, SavedPath))
				{
					UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: Saved audio to %s"), *SavedPath);
					OnAudioFileSent.Broadcast(SavedPath);
					
					// Update last received file path and broadcast event
					LastReceivedAudioFilePath = SavedPath;
					OnAudioFileReceived.Broadcast(SavedPath);
					
					// Play the audio file with Windows default player if enabled
					if (bAutoPlayWithWindowsPlayer)
					{
						PlayAudioFileWithWindowsPlayer(SavedPath);
					}
					
					// Play the audio file in Unreal if auto-play is enabled
					if (bAutoPlayReceivedAudio && AudioComponent)
					{
						PlayAudioFile(SavedPath);
					}
				}
				else
				{
					FString Reason = TEXT("Failed to decode audio payload");
					UE_LOG(LogTemp, Error, TEXT("AudioFileWebSocketSender: %s"), *Reason);
					OnAudioFileSendFailed.Broadcast(Reason);
				}
			}
		}
	}
}

void AAudioFileWebSocketSender::OnWebSocketRawMessage(const void* Data, SIZE_T Size, SIZE_T BytesRemaining)
{
	const int32 PayloadBytes = static_cast<int32>(Size);
	const int32 RemainingBytes = static_cast<int32>(BytesRemaining);
	UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: Received binary message (%d bytes, %d bytes remaining)"),
		PayloadBytes, RemainingBytes);
}

bool AAudioFileWebSocketSender::SaveAudioFileFromBase64(const FString& Base64Data, FString& OutSavedPath)
{
	FString DataString = Base64Data;

	// Strip data URI prefix (e.g., data:audio/mpeg;base64,)
	const FString Prefix = TEXT("base64,");
	int32 PrefixIndex = DataString.Find(Prefix);
	if (PrefixIndex != INDEX_NONE)
	{
		DataString = DataString.RightChop(PrefixIndex + Prefix.Len());
	}

	TArray<uint8> BinaryData;
	if (!FBase64::Decode(DataString, BinaryData))
	{
		return false;
	}

	if (BinaryData.Num() == 0)
	{
		return false;
	}

	// Determine save directory
	FString BaseDir = ReceivedAudioSaveDirectory.IsEmpty()
		? FPaths::ProjectSavedDir()
		: FPaths::ConvertRelativePathToFull(ReceivedAudioSaveDirectory);

	IFileManager::Get().MakeDirectory(*BaseDir, true);

	const FString FileName = FString::Printf(TEXT("WS_Audio_%s.mp3"), *FDateTime::UtcNow().ToString(TEXT("%Y%m%d_%H%M%S_%f")));
	const FString FullPath = FPaths::Combine(BaseDir, FileName);

	if (!FFileHelper::SaveArrayToFile(BinaryData, *FullPath))
	{
		return false;
	}

	OutSavedPath = FullPath;
	return true;
}

void AAudioFileWebSocketSender::PlayAudioFile(const FString& FilePath)
{
	if (FilePath.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("AudioFileWebSocketSender: Cannot play audio - file path is empty"));
		return;
	}

	if (!FPaths::FileExists(FilePath))
	{
		UE_LOG(LogTemp, Warning, TEXT("AudioFileWebSocketSender: Cannot play audio - file does not exist: %s"), *FilePath);
		return;
	}

	if (!MediaPlayer || !MediaSoundComponent)
	{
		UE_LOG(LogTemp, Error, TEXT("AudioFileWebSocketSender: Media player not initialized"));
		return;
	}

	// Close any currently playing media
	if (MediaPlayer->IsPlaying())
	{
		MediaPlayer->Close();
	}

	// Convert to absolute path with proper file:// URI format
	FString AbsolutePath = FPaths::ConvertRelativePathToFull(FilePath);
	
	// Normalize path separators for file:// URL (use forward slashes)
	AbsolutePath = AbsolutePath.Replace(TEXT("\\"), TEXT("/"));
	
	// Try using OpenUrl directly with file:// protocol
	FString FileURL = FString::Printf(TEXT("file:///%s"), *AbsolutePath);
	
	UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: Attempting to play audio from: %s"), *FileURL);
	UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: Raw path: %s"), *AbsolutePath);
	UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: MediaPlayer valid: %s, MediaSoundComponent valid: %s"), 
		MediaPlayer ? TEXT("Yes") : TEXT("No"),
		MediaSoundComponent ? TEXT("Yes") : TEXT("No"));

	// Use OpenUrl instead of OpenSource for better compatibility
	if (MediaPlayer->OpenUrl(FileURL))
	{
		UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: Successfully opened media URL"));
		
		// Explicitly call Play() - PlayOnOpen is not reliable
		if (MediaPlayer->Play())
		{
			UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: Play() called successfully"));
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("AudioFileWebSocketSender: Play() returned false, media may not be ready yet"));
		}
	}
	else
	{
		UE_LOG(LogTemp, Error, TEXT("AudioFileWebSocketSender: Failed to open media URL: %s"), *FileURL);
		
		// Try alternative: direct file path without file:// protocol
		UE_LOG(LogTemp, Warning, TEXT("AudioFileWebSocketSender: Trying alternative path format..."));
		FString AbsolutePathWindows = FPaths::ConvertRelativePathToFull(FilePath);
		if (MediaPlayer->OpenUrl(AbsolutePathWindows))
		{
			UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: Successfully opened with direct path"));
			
			// Explicitly call Play()
			if (MediaPlayer->Play())
			{
				UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: Play() called successfully"));
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("AudioFileWebSocketSender: Play() returned false"));
			}
		}
		else
		{
			UE_LOG(LogTemp, Error, TEXT("AudioFileWebSocketSender: All attempts to open media failed"));
		}
	}
}

FString AAudioFileWebSocketSender::SaveAudioFileFromBinaryData(const TArray<uint8>& AudioData)
{
	if (AudioData.Num() == 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("AudioFileWebSocketSender: Cannot save audio file - data is empty"));
		return TEXT("");
	}

	// Determine save directory
	FString BaseDir = ReceivedAudioSaveDirectory.IsEmpty()
		? FPaths::ProjectSavedDir()
		: FPaths::ConvertRelativePathToFull(ReceivedAudioSaveDirectory);

	IFileManager::Get().MakeDirectory(*BaseDir, true);

	// Create a unique filename
	const FString FileName = FString::Printf(TEXT("Audio_%s.mp3"), *FDateTime::UtcNow().ToString(TEXT("%Y%m%d_%H%M%S_%f")));
	const FString FullPath = FPaths::Combine(BaseDir, FileName);

	if (!FFileHelper::SaveArrayToFile(AudioData, *FullPath))
	{
		UE_LOG(LogTemp, Error, TEXT("AudioFileWebSocketSender: Failed to save audio file to %s"), *FullPath);
		return TEXT("");
	}

	UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: Saved audio file to %s (%d bytes)"), *FullPath, AudioData.Num());
	return FullPath;
}

FString AAudioFileWebSocketSender::GetAudioFilePath(const FString& FileName)
{
	// Determine save directory
	FString BaseDir = ReceivedAudioSaveDirectory.IsEmpty()
		? FPaths::ProjectSavedDir()
		: FPaths::ConvertRelativePathToFull(ReceivedAudioSaveDirectory);

	const FString FullPath = FPaths::Combine(BaseDir, FileName);
	
	if (FPaths::FileExists(FullPath))
	{
		return FullPath;
	}

	return TEXT("");
}

void AAudioFileWebSocketSender::PlayAudioFromBinaryData(const TArray<uint8>& AudioData)
{
	UE_LOG(LogTemp, Warning, TEXT("AudioFileWebSocketSender: PlayAudioFromBinaryData called with %d bytes"), AudioData.Num());
	
	if (AudioData.Num() == 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("AudioFileWebSocketSender: Cannot play audio - data is empty"));
		return;
	}

	// Save the binary data to a temporary file and play it with Windows Media Player
	FString TempFilePath = SaveAudioFileFromBinaryData(AudioData);
	UE_LOG(LogTemp, Warning, TEXT("AudioFileWebSocketSender: Saved file to: %s"), *TempFilePath);
	
	if (!TempFilePath.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("AudioFileWebSocketSender: Calling PlayAudioFileWithWindowsPlayer..."));
		PlayAudioFileWithWindowsPlayer(TempFilePath);
	}
	else
	{
		UE_LOG(LogTemp, Error, TEXT("AudioFileWebSocketSender: Failed to save audio data to temporary file"));
	}
}

void AAudioFileWebSocketSender::OnMediaOpened(FString OpenedUrl)
{
	UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: Media opened successfully: %s"), *OpenedUrl);
	UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: IsPlaying: %s, IsPaused: %s, IsReady: %s"), 
		MediaPlayer->IsPlaying() ? TEXT("Yes") : TEXT("No"),
		MediaPlayer->IsPaused() ? TEXT("Yes") : TEXT("No"),
		MediaPlayer->IsReady() ? TEXT("Yes") : TEXT("No"));
}

void AAudioFileWebSocketSender::OnMediaOpenFailed(FString FailedUrl)
{
	UE_LOG(LogTemp, Error, TEXT("AudioFileWebSocketSender: Media failed to open: %s"), *FailedUrl);
}

void AAudioFileWebSocketSender::OnMediaPlayerMediaEvent()
{
	UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: Media event triggered"));
}

void AAudioFileWebSocketSender::PlayAudioFileWithWindowsPlayer(const FString& FilePath)
{
	UE_LOG(LogTemp, Warning, TEXT("AudioFileWebSocketSender: PlayAudioFileWithWindowsPlayer called with: %s"), *FilePath);
	
	if (FilePath.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("AudioFileWebSocketSender: Cannot play audio - file path is empty"));
		return;
	}

	if (!FPaths::FileExists(FilePath))
	{
		UE_LOG(LogTemp, Warning, TEXT("AudioFileWebSocketSender: Cannot play audio - file does not exist: %s"), *FilePath);
		return;
	}

#if PLATFORM_WINDOWS
	// Convert FString to wide string for Windows API
	FString AbsolutePath = FPaths::ConvertRelativePathToFull(FilePath);
	
	// Convert FString to wide string (LPWSTR)
	FString WidePath = AbsolutePath.Replace(TEXT("/"), TEXT("\\"));
	const TCHAR* PathPtr = *WidePath;
	
	UE_LOG(LogTemp, Warning, TEXT("AudioFileWebSocketSender: Opening with ShellExecute: %s"), *WidePath);
	
	// Use ShellExecute to open the file with its default associated program
	HINSTANCE Result = ShellExecuteW(
		NULL,
		L"open",
		PathPtr,
		NULL,
		NULL,
		SW_SHOWNORMAL
	);

	if (reinterpret_cast<intptr_t>(Result) > 32)
	{
		UE_LOG(LogTemp, Log, TEXT("AudioFileWebSocketSender: Opened audio file with Windows default player: %s"), *AbsolutePath);
	}
	else
	{
		UE_LOG(LogTemp, Error, TEXT("AudioFileWebSocketSender: Failed to open audio file with Windows player. Error code: %d"), 
			static_cast<int32>(reinterpret_cast<intptr_t>(Result)));
	}
#else
	UE_LOG(LogTemp, Warning, TEXT("AudioFileWebSocketSender: Windows player is only available on Windows platform"));
#endif
}

