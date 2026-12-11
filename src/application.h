#pragma once
#include "camera.h"
#include "controllers.h"
#include "demo.h"
#include "models.h"
#include "renderer.h"

#include <SDL3/SDL.h>
#include <filesystem>
#include <glm/glm.hpp>
#include <optional>
#include <vector>

class Application
{
  public:
	bool initialize();
	void run();
	void shutdown();

  private:
	void drawUI();
	void showError(const std::string& errorMessage);
	bool handleEvent(SDL_Event& event);
	std::string sceneName(uint32_t scene) const;

  private:
	static constexpr int DefaultWidth = 1280;
	static constexpr int DefaultHeight = 720;

	// Fifth of a second max delta time (5 fps, 200ms)
	static constexpr float MaxDeltaTime = 0.2f;

	// Demo scene index
	static constexpr uint32_t DemoScene = InvalidIndex - 1;

	// Demo object count range
	static constexpr uint32_t MinDemoObjects = 1000;
	static constexpr uint32_t MaxDemoObjects = 1000000;

	// Demo occluder count range
	static constexpr uint32_t MinDemoOccluders = 0;
	static constexpr uint32_t MaxDemoOccluders = 2000;

	// Demo world radius range
	static constexpr float MinDemoRadius = 50.0f;
	static constexpr float MaxDemoRadius = 1000.0f;

	SDL_Window* window = nullptr;
	Renderer renderer;

	Camera camera;
	CameraController cameraController;
	float scrollDelta = 0.0f;

	CullMode cullMode = CullMode::None;
	glm::mat4 cullViewProjection{1.0f};
	bool freezeFrustum = false;
	bool showBounds = false;

	ModelLoader modelLoader;
	std::vector<std::filesystem::path> sceneDirs;
	uint32_t selectedScene = DemoScene;
	uint32_t loadedScene = InvalidIndex;
	std::optional<uint32_t> pendingScene;
	DemoSceneSettings demoSettings;

	bool running = false;
};