// Copyright Epic Games, Inc. All Rights Reserved.

#include "CameraStreamingActor.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"
#include "Engine/Engine.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Engine/World.h"
#include "TimerManager.h"

// WebSocket includes
#include "IWebSocket.h"
#include "WebSocketsModule.h"

ACameraStreamingActor::ACameraStreamingActor()
{
	PrimaryActorTick.bCanEverTick = true;

	// Create scene capture component
	SceneCaptureComponent = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("SceneCaptureComponent"));
	RootComponent = SceneCaptureComponent;

	// Initialize default values
	WebSocketURL = TEXT("wss://jaglak.onrender.com");
	TargetFPS = 30;
	StreamWidth = 1280;
	StreamHeight = 720;
	JPEGQuality = 85;
	ExposureBias = 8.0f; // Very high for bright output
	CameraISO = 3200.0f; // Very high for bright capture
	bIsStreaming = false;
	bAutoStartStreaming = false;
	FrameInterval = 1.0f / TargetFPS;
	LastFrameTime = 0.0f;
}

void ACameraStreamingActor::BeginPlay()
{
	Super::BeginPlay();

	// Create render target
	RenderTarget = NewObject<UTextureRenderTarget2D>(this);
	RenderTarget->InitAutoFormat(StreamWidth, StreamHeight);
	RenderTarget->UpdateResourceImmediate(true);

	// Setup scene capture component
	if (SceneCaptureComponent)
	{
		SceneCaptureComponent->TextureTarget = RenderTarget;
		
		// Use BaseColor (Unlit) rendering - matches Unreal's Unlit view mode
		SceneCaptureComponent->CaptureSource = SCS_BaseColor;
		
		SceneCaptureComponent->bCaptureEveryFrame = false;
		SceneCaptureComponent->bCaptureOnMovement = false;
		
		UE_LOG(LogTemp, Warning, TEXT("CameraStreamingActor: Using UNLIT (BaseColor) capture mode"));
	}

	// Calculate frame interval
	FrameInterval = 1.0f / FMath::Max(1, TargetFPS);
	LastFrameTime = GetWorld()->GetTimeSeconds();

	// Auto-start streaming if enabled
	if (bAutoStartStreaming)
	{
		StartStreaming();
	}
}

void ACameraStreamingActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Stop streaming
	if (bIsStreaming)
	{
		StopStreaming();
	}

	Super::EndPlay(EndPlayReason);
}

void ACameraStreamingActor::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	// Capture frames every 10 seconds
	if (bIsStreaming)
	{
		float CurrentTime = GetWorld()->GetTimeSeconds();
		if (CurrentTime - LastFrameTime >= 10.0f) // Send every 10 seconds
		{
			CaptureAndSendFrame();
			LastFrameTime = CurrentTime;
		}
	}
}

void ACameraStreamingActor::CaptureAndSendFrame()
{
	if (!SceneCaptureComponent || !RenderTarget)
	{
		return;
	}

	// Capture the scene
	SceneCaptureComponent->CaptureScene();

	// Wait a frame for the capture to complete before reading pixels
	// The capture happens asynchronously, so we need to delay reading
	FTimerHandle TempTimer;
	GetWorld()->GetTimerManager().SetTimer(TempTimer, [this]()
		{
			// Convert and send frame
			TArray<uint8> JPEGData;
			ConvertRenderTargetToJPEG(JPEGData);

			if (JPEGData.Num() > 0)
			{
				// Send frame via WebSocket
				SendFrameToServer(JPEGData);
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("CameraStreamingActor: Failed to convert render target to JPEG - JPEGData is empty"));
			}
		}, 0.05f, false); // Wait 50ms for capture to complete
}

void ACameraStreamingActor::ConvertRenderTargetToJPEG(TArray<uint8>& OutJPEGData) const
{
	OutJPEGData.Empty();

	if (!RenderTarget)
	{
		UE_LOG(LogTemp, Warning, TEXT("CameraStreamingActor: RenderTarget is null"));
		return;
	}

	// Get render target resource
	FTextureRenderTargetResource* RTResource = RenderTarget->GameThread_GetRenderTargetResource();
	if (!RTResource)
	{
		UE_LOG(LogTemp, Warning, TEXT("CameraStreamingActor: Failed to get render target resource"));
		return;
	}

	// Get render target size
	FIntPoint Size(RenderTarget->SizeX, RenderTarget->SizeY);
	if (Size.X <= 0 || Size.Y <= 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("CameraStreamingActor: Invalid render target size: %dx%d"), Size.X, Size.Y);
		return;
	}

	// Read pixels from render target
	TArray<FColor> PixelData;
	PixelData.SetNum(Size.X * Size.Y);

	FReadSurfaceDataFlags ReadFlags(RCM_UNorm, CubeFace_MAX);
	ReadFlags.SetLinearToGamma(false);

	// Read pixels from render target synchronously
	// Note: This blocks the game thread. For better performance, use async readback
	RTResource->ReadPixels(PixelData, ReadFlags);

	if (PixelData.Num() == 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("CameraStreamingActor: ReadPixels returned empty data"));
		return;
	}

	// Convert to JPEG using ImageWrapper
	IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName("ImageWrapper"));
	TSharedPtr<IImageWrapper> ImageWrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::JPEG);

	if (!ImageWrapper.IsValid())
	{
		UE_LOG(LogTemp, Error, TEXT("CameraStreamingActor: Failed to create ImageWrapper"));
		return;
	}

	// Set image data - note: SetRaw expects RGBA/BGRA format
	if (!ImageWrapper->SetRaw(PixelData.GetData(), PixelData.Num() * sizeof(FColor), Size.X, Size.Y, ERGBFormat::BGRA, 8))
	{
		UE_LOG(LogTemp, Error, TEXT("CameraStreamingActor: Failed to set raw image data"));
		return;
	}

	// Compress to JPEG
	const TArray64<uint8>& CompressedData = ImageWrapper->GetCompressed(JPEGQuality);
	if (CompressedData.Num() == 0)
	{
		UE_LOG(LogTemp, Error, TEXT("CameraStreamingActor: JPEG compression returned empty data"));
		return;
	}

	// Skopiuj dane z TArray64<uint8> do TArray<uint8>
	OutJPEGData.Reset();
	OutJPEGData.Append(CompressedData.GetData(), CompressedData.Num());

	UE_LOG(LogTemp, VeryVerbose, TEXT("CameraStreamingActor: Successfully converted %dx%d render target to JPEG (%d bytes)"),
		Size.X, Size.Y, OutJPEGData.Num());
}

void ACameraStreamingActor::SendFrameToServer(const TArray<uint8>& FrameData)
{
	// Force a breakpoint-able line at the very start
	volatile int32 DebugCheck = 42;
	DebugCheck = FrameData.Num(); // Use the parameter so it can't be optimized away

	if (FrameData.Num() == 0)
	{
		return;
	}

	// Check if WebSocket is connected
	if (!WebSocket.IsValid() || !WebSocket->IsConnected())
	{
		UE_LOG(LogTemp, Warning, TEXT("CameraStreamingActor: WebSocket is not connected"));
		return;
	}

	// Send frame as binary data over WebSocket
	WebSocket->Send(FrameData.GetData(), FrameData.Num(), true);
}

void ACameraStreamingActor::StartStreaming()
{
	if (bIsStreaming)
	{
		return;
	}

	if (WebSocketURL.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("CameraStreamingActor: Cannot start streaming - WebSocket URL is not set"));
		return;
	}

	// Create WebSocket connection using the built-in WebSockets module
	WebSocket = FWebSocketsModule::Get().CreateWebSocket(WebSocketURL);

	if (!WebSocket.IsValid())
	{
		UE_LOG(LogTemp, Error, TEXT("CameraStreamingActor: Failed to create WebSocket"));
		return;
	}

	// Set up event handlers
	WebSocket->OnConnected().AddUObject(this, &ACameraStreamingActor::OnWebSocketConnected);
	WebSocket->OnConnectionError().AddUObject(this, &ACameraStreamingActor::OnWebSocketConnectionError);
	WebSocket->OnClosed().AddUObject(this, &ACameraStreamingActor::OnWebSocketClosed);
	WebSocket->OnMessage().AddUObject(this, &ACameraStreamingActor::OnWebSocketMessage);
	WebSocket->OnRawMessage().AddUObject(this, &ACameraStreamingActor::OnWebSocketRawMessage);

	// Connect to the server
	WebSocket->Connect();
	UE_LOG(LogTemp, Log, TEXT("CameraStreamingActor: Connecting to WebSocket: %s"), *WebSocketURL);
}

void ACameraStreamingActor::StopStreaming()
{
	if (!bIsStreaming)
	{
		return;
	}

	// Close WebSocket connection if it exists
	if (WebSocket.IsValid() && WebSocket->IsConnected())
	{
		WebSocket->Close();
	}

	bIsStreaming = false;
	WebSocket.Reset();
	UE_LOG(LogTemp, Log, TEXT("CameraStreamingActor: Stopped streaming"));
}

void ACameraStreamingActor::SetWebSocketURL(const FString& NewURL)
{
	WebSocketURL = NewURL;

	// If currently streaming, reconnect with new URL
	if (bIsStreaming && WebSocket.IsValid())
	{
		StopStreaming();
		StartStreaming();
	}
}

void ACameraStreamingActor::SetTargetFPS(int32 NewFPS)
{
	TargetFPS = FMath::Clamp(NewFPS, 1, 60);
	FrameInterval = 1.0f / FMath::Max(1, TargetFPS);
}

void ACameraStreamingActor::SetStreamResolution(int32 Width, int32 Height)
{
	StreamWidth = FMath::Clamp(Width, 64, 4096);
	StreamHeight = FMath::Clamp(Height, 64, 4096);

	// Recreate render target with new resolution
	if (RenderTarget)
	{
		RenderTarget->ResizeTarget(StreamWidth, StreamHeight);
		RenderTarget->UpdateResourceImmediate(true);
	}
}

void ACameraStreamingActor::SetJPEGQuality(int32 Quality)
{
	JPEGQuality = FMath::Clamp(Quality, 1, 100);
}

void ACameraStreamingActor::SendActionDone()
{
	// Check if WebSocket is connected
	if (!WebSocket.IsValid() || !WebSocket->IsConnected())
	{
		UE_LOG(LogTemp, Warning, TEXT("CameraStreamingActor: Cannot send actionDone - WebSocket is not connected"));
		return;
	}

	// Create JSON object with actionDone: true
	TSharedPtr<FJsonObject> JsonObject = MakeShareable(new FJsonObject);
	JsonObject->SetBoolField(TEXT("actionDone"), true);

	// Serialize JSON to string
	FString OutputString;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutputString);
	FJsonSerializer::Serialize(JsonObject.ToSharedRef(), Writer);

	// Send message via WebSocket
	WebSocket->Send(OutputString);
	UE_LOG(LogTemp, Log, TEXT("CameraStreamingActor: Sent actionDone message: %s"), *OutputString);
}

void ACameraStreamingActor::OnWebSocketConnected()
{
	bIsStreaming = true;
	LastFrameTime = GetWorld()->GetTimeSeconds();
	UE_LOG(LogTemp, Log, TEXT("CameraStreamingActor: WebSocket connected successfully"));
}

void ACameraStreamingActor::OnWebSocketConnectionError(const FString& Error)
{
	UE_LOG(LogTemp, Error, TEXT("CameraStreamingActor: WebSocket connection error: %s"), *Error);
	bIsStreaming = false;
	WebSocket.Reset();
}

void ACameraStreamingActor::OnWebSocketClosed(int32 StatusCode, const FString& Reason, bool bWasClean)
{
	UE_LOG(LogTemp, Log, TEXT("CameraStreamingActor: WebSocket closed. Status: %d, Reason: %s, Clean: %d"), StatusCode, *Reason, bWasClean);
	bIsStreaming = false;
	WebSocket.Reset();
}

void ACameraStreamingActor::OnWebSocketMessage(const FString& Message)
{
	FCameraStreamingCommand Command;

	bool bParsed = false;
	FString PayloadToParse = Message;

	if (Message.StartsWith(TEXT("{")))
	{
		TSharedPtr<FJsonObject> JsonObject;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Message);
		if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid())
		{
			// Handle wrappers like {"type":"text","text":"{...}"}
			FString TypeString;
			if (JsonObject->TryGetStringField(TEXT("type"), TypeString) && TypeString.Equals(TEXT("text"), ESearchCase::IgnoreCase))
			{
				FString InnerText;
				if (JsonObject->TryGetStringField(TEXT("text"), InnerText))
				{
					PayloadToParse = InnerText;
				}
			}

			if (!PayloadToParse.StartsWith(TEXT("{")))
			{
				Command.Action = PayloadToParse;
				Command.Payload = PayloadToParse;
				bParsed = !Command.Action.IsEmpty();
				if (bParsed)
				{
					Command.Value = 0.0f;
				}
				goto BroadcastCommand;
			}
		}
	}

	if (PayloadToParse.StartsWith(TEXT("{")))
	{
		TSharedPtr<FJsonObject> InnerJson;
		TSharedRef<TJsonReader<>> InnerReader = TJsonReaderFactory<>::Create(PayloadToParse);
		if (FJsonSerializer::Deserialize(InnerReader, InnerJson) && InnerJson.IsValid())
		{
			FString ActionString;
			if (InnerJson->TryGetStringField(TEXT("action"), ActionString))
			{
				Command.Action = ActionString;
			}

			double NumberValue = 0.0;
			if (InnerJson->TryGetNumberField(TEXT("value"), NumberValue))
			{
				Command.Value = static_cast<float>(NumberValue);
			}

			FString PayloadString;
			if (InnerJson->TryGetStringField(TEXT("payload"), PayloadString))
			{
				Command.Payload = PayloadString;
			}
			else
			{
				Command.Payload = PayloadToParse;
			}

			bParsed = !Command.Action.IsEmpty();
		}
	}

	if (!bParsed)
	{
		Command.Action = PayloadToParse;
		Command.Value = 0.0f;
		Command.Payload = PayloadToParse;
	}

BroadcastCommand:
	UE_LOG(LogTemp, Log, TEXT("CameraStreamingActor: Received command Action=%s Value=%.2f PayloadPreview=%s"),
		*Command.Action,
		Command.Value,
		*Command.Payload.Left(128));

	OnCommandReceived.Broadcast(Command);
}

void ACameraStreamingActor::OnWebSocketRawMessage(const void* Data, SIZE_T Size, SIZE_T BytesRemaining)
{
	//// Skopiuj dane do bufora
	//TArray<uint8> MessageData;
	//MessageData.AddUninitialized(Size);
	//FMemory::Memcpy(MessageData.GetData(), Data, Size);

	//// Przykład: konwersja binariów do stringa (jeśli to tekst)
	//FString ReceivedString = FString(ANSI_TO_TCHAR(reinterpret_cast<const char*>(MessageData.GetData())));

	//UE_LOG(LogTemp, Log, TEXT("Received raw WS message (%d bytes): %s"), Size, *ReceivedString);

	//// Jeśli zostają jeszcze kolejne fragmenty wiadomości
	//if (BytesRemaining > 0)
	//{
	//	UE_LOG(LogTemp, Warning, TEXT("Bytes remaining: %d"), BytesRemaining);
	//}

	// Tutaj zrób co potrzebujesz (np. przetwarzanie danych kamery)
}

