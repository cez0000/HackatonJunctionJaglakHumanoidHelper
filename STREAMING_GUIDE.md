# Camera Streaming Actor - Usage Guide

## Overview
The `ACameraStreamingActor` is a C++ actor class that captures video from a camera in Unreal Engine and streams it to a web server via HTTP POST requests. Each frame is captured, converted to JPEG format, and sent to a configurable server address.

## Features
- Captures video frames from a SceneCaptureComponent2D
- Converts frames to JPEG format
- Sends frames via HTTP POST to a configurable server
- Configurable resolution, FPS, and JPEG quality
- Blueprint-callable functions for easy integration

## Setup Instructions

### 1. Compile the Project
1. Open the project in Unreal Engine
2. The project should automatically compile the C++ code
3. If not, right-click on the `.uproject` file and select "Generate Visual Studio project files"
4. Compile the project in Visual Studio or let Unreal Engine compile it

### 2. Create a Blueprint from the Actor
1. In the Content Browser, right-click and select "Blueprint Class"
2. Search for "Camera Streaming Actor" and select it as the parent class
3. Name your blueprint (e.g., "BP_CameraStreamer")
4. Open the blueprint

### 3. Configure the Streaming Settings
In the Blueprint's Details panel, you'll find these editable properties under the "Streaming" category:

- **Server Address**: The IP address or hostname of your web server (e.g., "localhost", "192.168.1.100", or "myserver.com")
- **Server Port**: The port number (e.g., 8080)
- **Stream Endpoint**: The endpoint path on your server (e.g., "/stream" or "/video")
- **Target FPS**: Frames per second (1-60)
- **Stream Width**: Frame width in pixels (64-4096)
- **Stream Height**: Frame height in pixels (64-4096)
- **JPEG Quality**: Compression quality 1-100 (higher = better quality, larger file size)
- **Auto Start Streaming**: If checked, streaming starts automatically when the actor begins play

### 4. Position the Camera
- The actor includes a `SceneCaptureComponent2D` which acts as the camera
- Position and rotate the actor in your level to capture the desired view
- The component will capture whatever is in its view frustum

### 5. Use Blueprint Functions
You can call these functions from Blueprint graphs:

- **Start Streaming**: Begin sending frames to the server
- **Stop Streaming**: Stop sending frames
- **Set Server Address**: Change the server address at runtime
- **Set Server Port**: Change the server port at runtime
- **Set Stream Endpoint**: Change the endpoint path at runtime
- **Set Target FPS**: Change the frame rate at runtime
- **Set Stream Resolution**: Change the resolution at runtime
- **Set JPEG Quality**: Change the JPEG quality at runtime

## Example Blueprint Usage

### Starting Streaming on Button Press
1. Create an Input Action or Event
2. Call "Start Streaming" function on your Camera Streaming Actor reference

### Stopping Streaming
1. Create an Input Action or Event
2. Call "Stop Streaming" function on your Camera Streaming Actor reference

### Changing Server Address at Runtime
1. Create a function or event
2. Call "Set Server Address" with a new address string
3. Optionally call "Set Server Port" with a new port number

## Server Requirements

Your web server should have an endpoint that accepts:
- **Method**: POST
- **Content-Type**: image/jpeg
- **Body**: JPEG image data (binary)

### Example Server Endpoint (Node.js/Express)
```javascript
app.post('/stream', (req, res) => {
  const imageData = req.body; // JPEG binary data
  // Process or save the image
  res.status(200).send('OK');
});
```

### Example Server Endpoint (Python/Flask)
```python
from flask import Flask, request

app = Flask(__name__)

@app.route('/stream', methods=['POST'])
def receive_stream():
    image_data = request.data  # JPEG binary data
    # Process or save the image
    return 'OK', 200
```

## URL Construction

The actor automatically constructs the full URL from:
- Server Address (with http:// prefix if not provided)
- Server Port (if > 0)
- Stream Endpoint

Examples:
- Address: "localhost", Port: 8080, Endpoint: "/stream" → `http://localhost:8080/stream`
- Address: "192.168.1.100", Port: 3000, Endpoint: "/video" → `http://192.168.1.100:3000/video`
- Address: "https://myserver.com", Port: 0, Endpoint: "/api/stream" → `https://myserver.com/api/stream`

## Performance Considerations

- **Frame Rate**: Higher FPS means more network traffic and CPU usage
- **Resolution**: Higher resolution means larger JPEG files and more bandwidth
- **JPEG Quality**: Higher quality means larger files but better image quality
- **Synchronous Capture**: The current implementation uses synchronous pixel readback, which may cause slight frame drops at high FPS

## Troubleshooting

1. **Streaming not starting**: Check that Server Address is set
2. **Frames not being received**: Check server logs, verify URL is correct, check firewall settings
3. **Poor performance**: Reduce FPS, resolution, or JPEG quality
4. **Compilation errors**: Ensure all required modules are included in Streaming.Build.cs

## Technical Details

- Uses `USceneCaptureComponent2D` for frame capture
- Uses `UTextureRenderTarget2D` for render target
- Uses `IImageWrapper` for JPEG compression
- Uses Unreal's HTTP module for network requests
- Frames are sent as individual HTTP POST requests (MJPEG-like streaming)

