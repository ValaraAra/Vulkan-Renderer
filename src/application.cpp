#include "application.h"

#include <filesystem>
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

	// Load scene
	try
	{
		const std::filesystem::path path = std::filesystem::path{ASSET_DIR} / "models/gltf/sponza/scene.gltf";

		Model model = modelLoader.loadGLTF(path);
		renderer.loadModel(model);

		// Free model image mem (give image a destructor at some point, not really safe currently)
		for (Image& image : model.images)
		{
			stbi_image_free(image.data);
		}
	}
	catch (const std::runtime_error& error)
	{
		showError("Scene loading failed!\n\n" + std::string(error.what()));
		return false;
	}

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

		// Update camera
		camera.setAspect(windowWidth / static_cast<float>(windowHeight));

		// Update controller
		std::visit([&](auto& controller) { updateController(controller, camera, inputState, deltaTime); }, cameraController);

		// Render
		try
		{
			const glm::mat4 viewProjection = camera.getViewProjection();
			if (!freezeFrustum) { cullViewProjection = viewProjection; }

			renderer.render(viewProjection, cullViewProjection, cullMode);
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

	ImGui::Text("Cull Mode: %s", cullMode == CullMode::None ? "None" : (cullMode == CullMode::CPU ? "CPU" : "GPU"));

	ImGui::End();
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
			cullMode = static_cast<CullMode>((static_cast<int>(cullMode) + 1) % 3);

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