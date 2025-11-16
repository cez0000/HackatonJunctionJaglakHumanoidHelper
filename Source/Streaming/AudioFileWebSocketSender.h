#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AudioFileWebSocketSender.generated.h"

class IWebSocket;
class UAudioComponent;
class USoundWave;
class UMediaPlayer;
class UMediaSoundComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnAudioFileSent, const FString&, FilePath);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnAudioFileSendFailed, const FString&, Reason);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnAudioFileReceived, const FString&, FilePath);

UCLASS(Blueprintable)
class STREAMING_API AAudioFileWebSocketSender : public AActor
{
	GENERATED_BODY()

public:
	AAudioFileWebSocketSender();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** WebSocket URL to use for sending audio data (e.g. ws://host:port/path or wss://...). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio Streaming")
	FString WebSocketURL;

	/** Automatically connect on BeginPlay. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio Streaming")
	bool bAutoConnect;

	/** Blueprint event fired when a file is successfully queued for sending. */
	UPROPERTY(BlueprintAssignable, Category = "Audio Streaming")
	FOnAudioFileSent OnAudioFileSent;

	/** Blueprint event fired when sending failed. */
	UPROPERTY(BlueprintAssignable, Category = "Audio Streaming")
	FOnAudioFileSendFailed OnAudioFileSendFailed;

	/** Blueprint event fired when a new audio file is received and saved. */
	UPROPERTY(BlueprintAssignable, Category = "Audio Streaming")
	FOnAudioFileReceived OnAudioFileReceived;

	/** Connect to the WebSocket server. */
	UFUNCTION(BlueprintCallable, Category = "Audio Streaming")
	void Connect();

	/** Disconnect from the WebSocket server. */
	UFUNCTION(BlueprintCallable, Category = "Audio Streaming")
	void Disconnect();

	/** Send an audio file (binary contents) over the WebSocket connection. */
	UFUNCTION(BlueprintCallable, Category = "Audio Streaming")
	void SendAudioFile(const FString& FilePath);

	/** Folder where received audio files should be saved (content or project dir). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio Streaming")
	FString ReceivedAudioSaveDirectory;

	/** Whether to automatically play received audio files. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio Streaming")
	bool bAutoPlayReceivedAudio;

	/** Whether to automatically open received audio files with Windows default player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio Streaming")
	bool bAutoPlayWithWindowsPlayer;

	/** Volume for playing received audio (0.0 to 1.0). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio Streaming", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float AudioPlaybackVolume;

	/** The path of the last received audio file (for Blueprint use). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Audio Streaming")
	FString LastReceivedAudioFilePath;

	/** Save binary audio data to a file and return the file path. */
	UFUNCTION(BlueprintCallable, Category = "Audio Streaming")
	FString SaveAudioFileFromBinaryData(const TArray<uint8>& AudioData);

	/** Get the file path of an existing audio file (returns empty if file doesn't exist). */
	UFUNCTION(BlueprintCallable, Category = "Audio Streaming")
	FString GetAudioFilePath(const FString& FileName);

	/** Open and play an audio file using Windows default player. */
	UFUNCTION(BlueprintCallable, Category = "Audio Streaming")
	void PlayAudioFileWithWindowsPlayer(const FString& FilePath);

protected:
	TSharedPtr<IWebSocket> WebSocket;

	/** Audio component for playing received audio files. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Audio Streaming")
	UAudioComponent* AudioComponent;

	/** Media player for playing compressed audio formats like MP3. */
	UPROPERTY()
	UMediaPlayer* MediaPlayer;

	/** Media sound component for audio playback through media framework. */
	UPROPERTY()
	UMediaSoundComponent* MediaSoundComponent;

	void OnWebSocketConnected();
	void OnWebSocketConnectionError(const FString& Error);
	void OnWebSocketClosed(int32 StatusCode, const FString& Reason, bool bWasClean);
	void OnWebSocketMessage(const FString& Message);
	void OnWebSocketRawMessage(const void* Data, SIZE_T Size, SIZE_T BytesRemaining);

	bool SaveAudioFileFromBase64(const FString& Base64Data, FString& OutSavedPath);
	
	/** Play audio file from the given file path. */
	void PlayAudioFile(const FString& FilePath);
	
	/** Create a sound wave from binary data and play it. */
	void PlayAudioFromBinaryData(const TArray<uint8>& AudioData);

	/** Media player event handlers */
	UFUNCTION()
	void OnMediaOpened(FString OpenedUrl);
	
	UFUNCTION()
	void OnMediaOpenFailed(FString FailedUrl);
	
	UFUNCTION()
	void OnMediaPlayerMediaEvent();
};

