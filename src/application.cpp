#include "application.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>
#include <iostream>
#include <stb_image.h>
#include <stdexcept>
#include <tracy/Tracy.hpp>
#include <variant>

bool Application::initialize()
{
	// SDL initialization
	if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
	{
		showError("SDL initialization failed! " + std::string(SDL_GetError()));
		return false;
	}

	// SDL window creation
	window = SDL_CreateWindow("Vulkan Renderer", DefaultWidth, DefaultHeight, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
	if (!window)
	{
		showError("SDL window creation failed! " + std::string(SDL_GetError()));
		return false;
	}

	// ImGui initialization
	ImGui::CreateContext();
	ImGui_ImplSDL3_InitForVulkan(window);

	// Match user display scale
	const float dpiScale = SDL_GetWindowDisplayScale(window);

	ImGuiStyle& style = ImGui::GetStyle();
	style.ScaleAllSizes(dpiScale);
	style.FontScaleDpi = dpiScale;

	// Renderer initialization
	try
	{
		renderer.initialize(window);
	}
	catch (const RenderError& error)
	{
		showError("Renderer initialization failed!\n\n" + std::string(error.what()));
		return false;
	}

	// Find scenes (glTF folders containing a scene.gltf)
	const std::filesystem::path sceneDir = std::filesystem::path{ASSET_DIR} / "models/gltf";
	std::error_code errorCode;

	for (const auto& entry : std::filesystem::directory_iterator(sceneDir, errorCode))
	{
		if (std::filesystem::exists(entry.path() / "scene.gltf")) { sceneDirs.push_back(entry.path()); }
	}
	std::ranges::sort(sceneDirs);

	std::cout << std::format("Found {} scenes.", sceneDirs.size()) << std::endl;

	return true;
}

void Application::run()
{
	// Set start time
	uint64_t previousTime = SDL_GetTicksNS();

	running = true;
	while (running)
	{
		ZoneScopedN("Tick");

		// Update time
		uint64_t currentTime = SDL_GetTicksNS();
		const float deltaTime = std::min((currentTime - previousTime) / 1e9f, MaxDeltaTime);
		previousTime = currentTime;

		// Reset scroll delta
		scrollDelta = 0.0f;

		// Handle events
		SDL_Event event{0};
		{
			ZoneScopedN("Events");

			while (SDL_PollEvent(&event))
			{
				if (!handleEvent(event)) { break; }
			}

			if (!running) { break; }
		}

		// Camera input state
		glm::vec2 mouseDelta{0.0f};
		SDL_GetRelativeMouseState(&mouseDelta.x, &mouseDelta.y);

		InputState inputState{};
		if (SDL_GetWindowRelativeMouseMode(window))
		{
			const bool* keys = SDL_GetKeyboardState(nullptr);

			inputState.moveAxis.x = static_cast<float>(keys[SDL_SCANCODE_D] - keys[SDL_SCANCODE_A]);
			inputState.moveAxis.y = static_cast<float>(keys[SDL_SCANCODE_SPACE] - keys[SDL_SCANCODE_LCTRL]);
			inputState.moveAxis.z = static_cast<float>(keys[SDL_SCANCODE_W] - keys[SDL_SCANCODE_S]);

			inputState.lookDelta = mouseDelta;
			inputState.scrollDelta = scrollDelta;

			inputState.shift = keys[SDL_SCANCODE_LSHIFT];
		}

		// Get window size
		int windowWidth, windowHeight;
		SDL_GetWindowSizeInPixels(window, &windowWidth, &windowHeight);

		// Window size validity (minimized or resized to 0 width/height)
		const bool validSize = windowWidth > 0 && windowHeight > 0 && !(SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED);

		// Skip rendering if the window doesn't have a valid size
		if (!validSize)
		{
			// Exclude skipped time from deltaTime
			previousTime = SDL_GetTicksNS();

			// Sleep for 100ms or until an event arrives
			SDL_WaitEventTimeout(nullptr, 100);

			continue;
		}

		// Draw UI
		ImGui_ImplVulkan_NewFrame();
		ImGui_ImplSDL3_NewFrame();
		ImGui::NewFrame();
		drawUI();
		ImGui::Render();

		// Change scene
		if (pendingScene)
		{
			try
			{
				renderer.unloadScene();
				loadedScene = InvalidIndex;

				if (*pendingScene == DemoScene) { renderer.loadModel(generateDemoScene(demoSettings)); }
				else if (*pendingScene != InvalidIndex)
				{
					Model model = modelLoader.loadGLTF(sceneDirs[*pendingScene] / "scene.gltf");
					renderer.loadModel(model);

					// Free model image mem (give image a destructor at some point, not really safe currently)
					for (Image& image : model.images)
					{
						stbi_image_free(image.data);
					}
				}

				if (*pendingScene != InvalidIndex)
				{
					loadedScene = *pendingScene;

					// Frame the scene (orbit)
					const AABB& bounds = renderer.getSceneBounds();

					OrbitController& orbit = cameraController.emplace<OrbitController>(camera);
					orbit.target = bounds.center;
					orbit.distance = glm::length(bounds.extent) / std::sin(glm::radians(0.5f * camera.getFovDeg()));
				}
			}
			catch (const std::runtime_error& error)
			{
				// Fall back to an empty scene
				renderer.unloadScene();
				showError("Scene loading failed!\n\n" + std::string(error.what()));
			}

			pendingScene.reset();
		}

		// Update camera
		camera.setAspect(windowWidth / static_cast<float>(windowHeight));

		// Update controller
		std::visit([&](auto& controller) { updateController(controller, camera, inputState, deltaTime); }, cameraController);

		// Render
		try
		{
			const glm::mat4 viewProjection = camera.getViewProjection();

			if (!freezeFrustum) { cullViewProjection = viewProjection; }
			else
			{
				renderer.debugFrustum(cullViewProjection, glm::vec4(1.0f, 0.85f, 0.25f, 1.0f));
			}

			renderer.render(viewProjection, cullViewProjection, cullMode, showBounds);
		}
		catch (const RenderError& error)
		{
			showError("Rendering failed!\n\n" + std::string(error.what()));

			running = false;
			break;
		}

		// Profile
		FrameMark;
	}
}

void Application::shutdown()
{
	renderer.shutdown();

	if (ImGui::GetCurrentContext())
	{
		ImGui_ImplSDL3_Shutdown();
		ImGui::DestroyContext();
	}

	if (window) { SDL_DestroyWindow(window); }

	SDL_Quit();
}

// Draw UI (ImGUI)
void Application::drawUI()
{
	ImGui::Begin("Debug UI");

	ImGui::TextUnformatted(renderer.getDeviceName().c_str());

	/*=======================
		Performance
	=======================*/
	ImGui::SeparatorText("Performance");

	// CPU timings
	const ImGuiIO& imguiIO = ImGui::GetIO();
	ImGui::Text("%.1f FPS (%.2f ms)", imguiIO.Framerate, 1000.0f / imguiIO.Framerate);

	// GPU timings
	const FrameStats& stats = renderer.getFrameStats();
	ImGui::Text(
		"GPU %.2f ms (cull %.3f, scene %.2f, overlay %.2f)", stats.totalMs, stats.cullMs, stats.sceneMs, stats.overlayMs
	);

	/*=======================
		Scene
	=======================*/
	ImGui::SeparatorText("Scene");

	// Scene selection
	ImGui::SetNextItemWidth(-FLT_MIN);
	if (ImGui::BeginCombo("##Scene", sceneName(selectedScene).c_str()))
	{
		if (ImGui::Selectable("demo", selectedScene == DemoScene)) { selectedScene = DemoScene; }
		if (selectedScene == DemoScene) { ImGui::SetItemDefaultFocus(); }

		for (uint32_t i = 0; i < sceneDirs.size(); ++i)
		{
			if (ImGui::Selectable(sceneName(i).c_str(), i == selectedScene)) { selectedScene = i; }
			if (i == selectedScene) { ImGui::SetItemDefaultFocus(); }
		}
		ImGui::EndCombo();
	}

	// Load and unload buttons
	if (ImGui::Button("Load")) { pendingScene = selectedScene; }

	ImGui::SameLine();
	ImGui::BeginDisabled(loadedScene == InvalidIndex);
	if (ImGui::Button("Unload")) { pendingScene = InvalidIndex; }
	ImGui::EndDisabled();

	ImGui::SameLine();
	ImGui::Text("Loaded: %s", sceneName(loadedScene).c_str());

	/*=======================
		Demo Scene
	=======================*/
	if (loadedScene == DemoScene)
	{
		ImGui::SeparatorText("Demo Scene");

		ImGui::InputScalar("Seed", ImGuiDataType_U32, &demoSettings.seed);
		ImGui::SliderScalar(
			"Objects",
			ImGuiDataType_U32,
			&demoSettings.objectCount,
			&MinDemoObjects,
			&MaxDemoObjects,
			"%u",
			ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp
		);
		ImGui::SliderScalar(
			"Occluders",
			ImGuiDataType_U32,
			&demoSettings.occluderCount,
			&MinDemoOccluders,
			&MaxDemoOccluders,
			"%u",
			ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp
		);
		ImGui::SliderFloat(
			"Radius",
			&demoSettings.worldRadius,
			MinDemoRadius,
			MaxDemoRadius,
			"%.0f m",
			ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp
		);

		if (ImGui::Button("Regenerate")) { pendingScene = DemoScene; }
	}

	/*=======================
		Culling
	=======================*/
	ImGui::SeparatorText("Culling");

	// Cull mode
	int mode = static_cast<int>(cullMode);
	ImGui::RadioButton("None", &mode, 0);
	ImGui::SameLine();
	ImGui::RadioButton("CPU", &mode, 1);
	ImGui::SameLine();
	ImGui::RadioButton("GPU", &mode, 2);
	ImGui::SameLine();
	ImGui::RadioButton("Validation", &mode, 3);
	cullMode = static_cast<CullMode>(mode);

	// Freeze frustum
	ImGui::Spacing();
	ImGui::Checkbox("Freeze Frustum", &freezeFrustum);
	ImGui::SameLine();
	ImGui::Checkbox("Show Bounds", &showBounds);

	// Draw counts
	ImGui::Spacing();

	const float drawnPercent = stats.objectCount > 0 ? 100.0f * stats.drawnCount / stats.objectCount : 0.0f;
	ImGui::Text(
		"Objects %u, submitted %u, drawn %u, %.0f%%", stats.objectCount, stats.submittedCount, stats.drawnCount, drawnPercent
	);

	// Pipeline statistics (millions)
	const PipelineStatistics& scene = stats.sceneStatistics;
	ImGui::Text("Triangles %.2fM in, %.2fM after clip", scene.inputPrimitives / 1e6, scene.clippingPrimitives / 1e6);
	ImGui::Text(
		"VS %.2fM, FS %.2fM, CS %.2fM",
		scene.vertexInvocations / 1e6,
		scene.fragmentInvocations / 1e6,
		stats.cullStatistics.computeInvocations / 1e6
	);

	// Overdraw (fragment invocations per pixel)
	const float overdraw = stats.pixelCount > 0 ? static_cast<float>(scene.fragmentInvocations) / stats.pixelCount : 0.0f;
	ImGui::Text("Overdraw %.2fx", overdraw);

	// Validation result
	if (cullMode == CullMode::Validation)
	{
		ImVec4 green = ImVec4(0.0f, 1.0f, 0.0f, 1.0f);
		ImVec4 red = ImVec4(1.0f, 0.0f, 0.0f, 1.0f);

		const ValidationResult& result = renderer.getValidationResult();

		// Overall
		const bool match = result.cpuCount == result.gpuCount;
		const ImVec4 color = match ? green : red;

		ImGui::TextColored(color, "CPU %u, GPU %u, %s", result.cpuCount, result.gpuCount, match ? "match" : "mismatch!");

		// Per object
		const bool objectsMatch = result.gpuMissedCount == 0 && result.gpuExtraCount == 0;
		const ImVec4 objectsColor = objectsMatch ? green : red;

		ImGui::TextColored(objectsColor, "GPU missed %u, extra %u", result.gpuMissedCount, result.gpuExtraCount);
	}

	/*=======================
		Camera
	=======================*/
	ImGui::SeparatorText("Camera");

	// Controller mode
	const bool orbit = std::holds_alternative<OrbitController>(cameraController);
	if (ImGui::RadioButton("Orbit", orbit) && !orbit) { cameraController.emplace<OrbitController>(camera); }
	ImGui::SameLine();
	if (ImGui::RadioButton("First person", !orbit) && orbit) { cameraController.emplace<FirstPersonController>(camera); }

	// Active controller (inactive is null)
	auto* orbitController = std::get_if<OrbitController>(&cameraController);
	auto* firstPersonController = std::get_if<FirstPersonController>(&cameraController);

	// Position (editable in first person)
	glm::vec3 cameraPosition = camera.getPosition();
	glm::vec3& position = firstPersonController ? firstPersonController->position : cameraPosition;

	ImGui::BeginDisabled(!firstPersonController);
	ImGui::DragFloat3("Position", &position.x, 0.1f, 0.0f, 0.0f, "%.2f");
	ImGui::EndDisabled();

	// Forward vector
	glm::vec3 forward = camera.getForward();
	ImGui::BeginDisabled();
	ImGui::DragFloat3("Forward", &forward.x, 0.0f, 0.0f, 0.0f, "%.2f");
	ImGui::EndDisabled();

	// Controller settings
	if (orbitController)
	{
		ImGui::DragFloat3("Target", &orbitController->target.x, 0.1f, 0.0f, 0.0f, "%.2f");
		ImGui::DragFloat("Distance", &orbitController->distance, 0.1f, 0.5f, camera.getFarPlane(), "%.2f");
		ImGui::SliderFloat("Rotation speed", &orbitController->rotationSpeed, 0.1f, 5.0f);
	}
	else if (firstPersonController)
	{
		ImGui::SliderFloat(
			"Move speed", &firstPersonController->moveSpeed, 0.1f, 50.0f, "%.1f", ImGuiSliderFlags_Logarithmic
		);

		// Sensitivity (shared log slider)
		float sensitivity = firstPersonController->yawSensitivity;

		if (ImGui::SliderFloat("Sensitivity", &sensitivity, 0.001f, 0.02f, "%.4f", ImGuiSliderFlags_Logarithmic))
		{
			firstPersonController->yawSensitivity = sensitivity;
			firstPersonController->pitchSensitivity = sensitivity;
		}
	}

	ImGui::End();
}

std::string Application::sceneName(uint32_t scene) const
{
	if (scene == InvalidIndex) { return "none"; }
	if (scene == DemoScene) { return "demo"; }
	return sceneDirs[scene].filename().string();
}

// SDL error message box
void Application::showError(const std::string& errorMessage)
{ SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Error", errorMessage.c_str(), window); }

// Returns false if further event handling should stop early
bool Application::handleEvent(SDL_Event& event)
{
	ImGui_ImplSDL3_ProcessEvent(&event);

	if (event.type == SDL_EVENT_QUIT)
	{
		running = false;
		return false;
	}

	if (event.type == SDL_EVENT_WINDOW_RESIZED)
	{
		renderer.invalidateSwapchain();
		return true;
	}

	// Clicking into the window captures the mouse
	if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT
		&& !ImGui::GetIO().WantCaptureMouse)
	{
		SDL_SetWindowRelativeMouseMode(window, true);
		ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouse;
		return true;
	}

	// Input disabled unless mouse is captured
	if (SDL_GetWindowRelativeMouseMode(window))
	{
		// Mouse scrolling delta
		if (event.type == SDL_EVENT_MOUSE_WHEEL)
		{
			scrollDelta += event.wheel.y;
			return true;
		}

		// Escape frees the mouse
		if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.scancode == SDL_SCANCODE_ESCAPE)
		{
			SDL_SetWindowRelativeMouseMode(window, false);
			ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
			return true;
		}

		// V toggles between orbit and first person camera controls
		if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.scancode == SDL_SCANCODE_V)
		{
			if (std::holds_alternative<OrbitController>(cameraController))
			{
				cameraController.emplace<FirstPersonController>(camera);
			}
			else
			{
				cameraController.emplace<OrbitController>(camera);
			}
			return true;
		}

		// C cycles CullMode
		if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.scancode == SDL_SCANCODE_C)
		{
			cullMode = static_cast<CullMode>((static_cast<int>(cullMode) + 1) % 4);

			std::cout << "Cull mode: " << static_cast<int>(cullMode) << std::endl;
			return true;
		}

		// F freezes the frustum
		if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.scancode == SDL_SCANCODE_F)
		{
			freezeFrustum = !freezeFrustum;

			std::cout << "Frustum " << (freezeFrustum ? "frozen" : "live") << std::endl;
			return true;
		}
	}

	return true;
}
