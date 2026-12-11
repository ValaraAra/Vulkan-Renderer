cmake_minimum_required(VERSION 3.28)
project(VulkanRenderer LANGUAGES CXX)

# Options
option(PROFILING "Enable Tracy profiling." OFF)
option(PROFILING_ON_DEMAND "Only start profiling when a Tracy connection is established." OFF)
option(COPY_RESOURCES "Copy shaders/assets for release builds." OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Find packages
find_package(SDL3 REQUIRED)
find_package(Vulkan REQUIRED COMPONENTS volk shaderc_combined)
find_package(glm REQUIRED)

# Fetch content
include(FetchContent)

FetchContent_Declare(
	tracy
	GIT_REPOSITORY https://github.com/wolfpld/tracy.git
	GIT_TAG v0.14.1
	GIT_SHALLOW TRUE
	GIT_SUBMODULES ""
)

FetchContent_Declare(
	imgui
	GIT_REPOSITORY https://github.com/ocornut/imgui.git
	GIT_TAG v1.93.1
	GIT_SHALLOW TRUE
	GIT_SUBMODULES ""
)

# Set Tracy options
set(TRACY_ENABLE ${PROFILING})
set(TRACY_ON_DEMAND ${PROFILING_ON_DEMAND})

FetchContent_MakeAvailable(tracy imgui)

# External
add_library(external STATIC external/tinygltf.cpp)
target_include_directories(external SYSTEM PUBLIC external)

add_library(imgui STATIC
	"${imgui_SOURCE_DIR}/imgui.cpp"
	"${imgui_SOURCE_DIR}/imgui_draw.cpp"
	"${imgui_SOURCE_DIR}/imgui_tables.cpp"
	"${imgui_SOURCE_DIR}/imgui_widgets.cpp"
	"${imgui_SOURCE_DIR}/imgui_demo.cpp"
	"${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp"
	"${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp"
)
target_include_directories(imgui SYSTEM PUBLIC "${imgui_SOURCE_DIR}" "${imgui_SOURCE_DIR}/backends")
target_compile_definitions(imgui PUBLIC IMGUI_IMPL_VULKAN_USE_VOLK IMGUI_IMPL_VULKAN_VOLK_FILENAME=<Volk/volk.h>)
target_link_libraries(imgui PUBLIC Vulkan::volk SDL3::SDL3)

# Main app
add_executable(vulkanapp
	src/main.cpp
	src/application.h
	src/application.cpp
	src/renderer.h
	src/renderer.cpp
	src/utility.h
	src/utility.cpp
	src/camera.h
	src/camera.cpp
	src/models.h
	src/models.cpp
	src/resources.h
	src/scene.h
	src/axes.h
	src/controllers.h
	src/controllers.cpp
	src/culling.h
	src/culling.cpp
	src/demo.h
	src/demo.cpp
)

target_compile_features(vulkanapp PRIVATE cxx_std_23)

if(MSVC)
	target_compile_options(vulkanapp PRIVATE /W4)
else()
	target_compile_options(vulkanapp PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Resource paths
if(COPY_RESOURCES)
	set(SHADER_DIR_VALUE "shaders")
	set(ASSET_DIR_VALUE "assets")
else()
	set(SHADER_DIR_VALUE "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
	set(ASSET_DIR_VALUE "${CMAKE_CURRENT_SOURCE_DIR}/assets")
endif()

target_compile_definitions(vulkanapp PRIVATE
	VK_NO_PROTOTYPES
	GLM_FORCE_DEPTH_ZERO_TO_ONE
	SHADER_DIR="${SHADER_DIR_VALUE}"
	ASSET_DIR="${ASSET_DIR_VALUE}"
)

target_link_libraries(vulkanapp PRIVATE
	external
	imgui
	Vulkan::volk
	Vulkan::shaderc_combined
	SDL3::SDL3
	glm::glm
	TracyClient
)

# Copy resources to build directory
if(COPY_RESOURCES)
	foreach(dir shaders assets)
		file(GLOB_RECURSE files CONFIGURE_DEPENDS LIST_DIRECTORIES false "${CMAKE_CURRENT_SOURCE_DIR}/${dir}/*")
		set(stamp "${CMAKE_BINARY_DIR}/${dir}_resources.stamp")

		add_custom_command(OUTPUT "${stamp}"
			DEPENDS ${files}
			COMMAND ${CMAKE_COMMAND} -E rm -rf "$<TARGET_FILE_DIR:vulkanapp>/${dir}"
			COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/${dir}" "$<TARGET_FILE_DIR:vulkanapp>/${dir}"
			COMMAND ${CMAKE_COMMAND} -E touch "${stamp}"
		)

		add_custom_target(vulkanapp_${dir} DEPENDS "${stamp}")
		add_dependencies(vulkanapp vulkanapp_${dir})
	endforeach()
endif()