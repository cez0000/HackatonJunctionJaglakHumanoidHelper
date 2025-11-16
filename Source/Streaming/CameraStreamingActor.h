// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "CameraStreamingActor.generated.h"

USTRUCT(BlueprintType)
struct FCameraStreamingCommand
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Streaming")
	FString Action;

	UPROPERTY(BlueprintReadOnly, Category = "Streaming")
	float Value = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Streaming")
	FString Payload;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnStreamingCommandReceived, const FCameraStreamingCommand&, Command);

// Forward declaration for WebSocket
class IWebSocket;

UCLASS(BlueprintType, Blueprintable)
class STREAMING_API ACameraStreamingActor : public AActor
{
	GENERATED_BODY()

public:
	ACameraStreamingActor();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaTime) override;

	// Scene capture component for capturing camera view
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Streaming")
	class USceneCaptureComponent2D* SceneCaptureComponent;

	// Render target for capturing frames
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Streaming")
	class UTextureRenderTarget2D* RenderTarget;

	// WebSocket server URL (e.g., "wss://jaglak.onrender.com" or "ws://localhost:8080")
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Streaming", meta = (DisplayName = "WebSocket URL"))
	FString WebSocketURL;

	// Target frames per second for streaming
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Streaming", meta = (DisplayName = "Target FPS", ClampMin = "1", ClampMax = "60"))
	int32 TargetFPS;

	// Stream width in pixels
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Streaming", meta = (DisplayName = "Stream Width", ClampMin = "64", ClampMax = "4096"))
	int32 StreamWidth;

	// Stream height in pixels
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Streaming", meta = (DisplayName = "Stream Height", ClampMin = "64", ClampMax = "4096"))
	int32 StreamHeight;

	// JPEG quality (1-100)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Streaming", meta = (DisplayName = "JPEG Quality", ClampMin = "1", ClampMax = "100"))
	int32 JPEGQuality;

	// Exposure bias for brightness control (higher = brighter)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Streaming", meta = (DisplayName = "Exposure Bias", ClampMin = "0.0", ClampMax = "15.0"))
	float ExposureBias;

	// Camera ISO sensitivity (higher = brighter)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Streaming", meta = (DisplayName = "Camera ISO", ClampMin = "100.0", ClampMax = "6400.0"))
	float CameraISO;

	// Whether streaming is currently active
	UPROPERTY(BlueprintReadOnly, Category = "Streaming")
	bool bIsStreaming;

	// Whether to auto-start streaming on BeginPlay
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Streaming", meta = (DisplayName = "Auto Start Streaming"))
	bool bAutoStartStreaming;

	// Blueprint event for incoming WebSocket commands
	UPROPERTY(BlueprintAssignable, Category = "Streaming")
	FOnStreamingCommandReceived OnCommandReceived;

public:
	// Start streaming video frames
	UFUNCTION(BlueprintCallable, Category = "Streaming")
	void StartStreaming();

	// Stop streaming video frames
	UFUNCTION(BlueprintCallable, Category = "Streaming")
	void StopStreaming();

	// Set the WebSocket URL
	UFUNCTION(BlueprintCallable, Category = "Streaming")
	void SetWebSocketURL(const FString& NewURL);

	// Set target frames per second
	UFUNCTION(BlueprintCallable, Category = "Streaming")
	void SetTargetFPS(int32 NewFPS);

	// Set stream resolution
	UFUNCTION(BlueprintCallable, Category = "Streaming")
	void SetStreamResolution(int32 Width, int32 Height);

	// Set JPEG quality
	UFUNCTION(BlueprintCallable, Category = "Streaming")
	void SetJPEGQuality(int32 Quality);

	// Send action done message to WebSocket
	UFUNCTION(BlueprintCallable, Category = "Streaming")
	void SendActionDone();


private:
	// Timer handle for frame capture
	FTimerHandle FrameCaptureTimerHandle;

	// Time between frames (calculated from TargetFPS)
	float FrameInterval;

	// Last frame capture time
	float LastFrameTime;

	// WebSocket connection
	TSharedPtr<IWebSocket> WebSocket;

	// Function to capture and send a frame
	void CaptureAndSendFrame();

	// WebSocket event callbacks
	void OnWebSocketConnected();
	void OnWebSocketConnectionError(const FString& Error);
	void OnWebSocketClosed(int32 StatusCode, const FString& Reason, bool bWasClean);
	void OnWebSocketMessage(const FString& Message);
	void OnWebSocketRawMessage(const void* Data, SIZE_T Size, SIZE_T BytesRemaining);

	// Convert render target to JPEG bytes
	void ConvertRenderTargetToJPEG(TArray<uint8>& OutJPEGData) const;

	// Send frame data to server via WebSocket
	// Using __declspec(noinline) to prevent compiler from inlining this function for debugging
	__declspec(noinline) void SendFrameToServer(const TArray<uint8>& FrameData);
};

