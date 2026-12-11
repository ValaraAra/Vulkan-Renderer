#pragma once

#include "culling.h"
#include "models.h"
#include "resources.h"
#include "scene.h"

#include <SDL3/SDL_vulkan.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <glm/glm.hpp>
#include <optional>
#include <shaderc/shaderc.hpp>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <vma/vk_mem_alloc.h> // Would be best to forward declare instead, but fine for now
#include <vulkan/vulkan.h>

namespace tracy
{
class VkCtx;
}

enum class CullMode
{
	None,
	CPU,
	GPU,
	Validation,
};

struct ValidationResult
{
	uint32_t cpuCount = 0;
	uint32_t gpuCount = 0;

	uint32_t gpuMissedCount = 0;
	uint32_t gpuExtraCount = 0;
};

// Same order as PipelineStatisticFlags bits
struct PipelineStatistics
{
	uint64_t inputVertices = 0;
	uint64_t inputPrimitives = 0;
	uint64_t vertexInvocations = 0;
	uint64_t clippingInvocations = 0;
	uint64_t clippingPrimitives = 0;
	uint64_t fragmentInvocations = 0;
	uint64_t computeInvocations = 0;
};

struct FrameStats
{
	CullMode cullMode = CullMode::None;
	uint32_t objectCount = 0;
	uint32_t submittedCount = 0;
	uint32_t drawnCount = 0;
	uint32_t pixelCount = 0;
	float cullMs = 0.0f;
	float sceneMs = 0.0f;
	float overlayMs = 0.0f;
	float totalMs = 0.0f;
	PipelineStatistics cullStatistics;
	PipelineStatistics sceneStatistics;
};

struct GPUImage
{
	VkImage image = VK_NULL_HANDLE;
	VkImageView imageView = VK_NULL_HANDLE;
	VmaAllocation allocation = nullptr;
};

struct GPUBuffer
{
	VkBuffer buffer = VK_NULL_HANDLE;
	uint64_t deviceAddress = 0;
	VmaAllocation allocation = nullptr;
};

struct RenderItem
{
	glm::mat4 worldMatrix;
	uint32_t materialIndex = 0;
	uint32_t subMeshIndex = 0;
};

// Debug AABB
struct DebugBox
{
	glm::vec3 center;
	uint32_t color = 0;
	glm::vec3 extent;
	uint32_t padding = 0;
};

// Debug frustum
struct DebugFrustum
{
	glm::mat4 transform;
	uint32_t color = 0;
};

struct SubMeshInfo
{
	uint32_t indexCount = 0;
	uint32_t firstIndex = 0;
	int32_t vertexOffset = 0;
};

struct FrameResources
{
	VkCommandPool commandPool{VK_NULL_HANDLE};
	VkCommandBuffer commandBuffer{VK_NULL_HANDLE};
	VkSemaphore imageAcquiredSemaphore{VK_NULL_HANDLE};
	VkDescriptorSet descriptorSet{VK_NULL_HANDLE};
	GPUBuffer indirectDrawBuffer;
	GPUBuffer renderItemBuffer;
	GPUBuffer gpuDrawBuffer;
	GPUBuffer countBuffer;
	uint32_t* countPointer = nullptr;
	GPUBuffer visibilityBuffer;
	uint32_t* visibilityPointer = nullptr;
	GPUBuffer debugBuffer;
	VkDrawIndirectCommand* debugCommand = nullptr;
	DebugBox* debugBoxes = nullptr;
	VkDrawIndexedIndirectCommand* indirectDrawPointer = nullptr;
	RenderItem* renderItemPointer = nullptr;
	size_t drawCapacity = 0;
	VkQueryPool timestampPool{VK_NULL_HANDLE};
	VkQueryPool statisticsPool{VK_NULL_HANDLE};
	FrameStats stats;
};

struct FrameConstants
{
	uint64_t vertexBufferAddress = 0;
	uint64_t materialBufferAddress = 0;
	uint64_t renderItemsBufferAddress = 0;
	glm::mat4 viewProjection;
};

struct CullConstants
{
	FrustumPlanes planes;
	uint64_t boundsAddress = 0;
	uint64_t objectsAddress = 0;
	uint64_t subMeshesAddress = 0;
	uint64_t commandsAddress = 0;
	uint64_t countAddress = 0;
	uint64_t debugAddress = 0;
	uint64_t visibilityAddress = 0;
	uint32_t objectCount = 0;
	uint32_t debugFirstBox = 0;
};

struct DebugConstants
{
	glm::mat4 viewProjection;
	glm::mat4 frustumTransform;
	uint64_t boxesAddress = 0;
	uint32_t maxBoxes = 0;
	uint32_t frustumColor = 0;
};

class RenderError : public std::runtime_error
{
  public:
	using std::runtime_error::runtime_error;
};

class Renderer
{
  public:
	void initialize(SDL_Window* window);
	void loadModel(const Model& model);
	void unloadScene();
	void render(
		const glm::mat4& viewProjectionMatrix, const glm::mat4& cullViewProjectionMatrix, CullMode cullMode, bool showBounds
	);
	void shutdown();

	const std::string& getDeviceName() const
	{ return deviceName; }

	uint32_t getObjectCount() const
	{ return static_cast<uint32_t>(staticObjects.size()); }
	const FrameStats& getFrameStats() const
	{ return lastStats; }
	const ValidationResult& getValidationResult() const
	{ return lastValidation; }
	const AABB& getSceneBounds() const
	{ return sceneBounds; }

	void invalidateSwapchain();

	void debugAABB(const AABB& aabb, const glm::vec4& color);
	void debugFrustum(const glm::mat4& viewProjection, const glm::vec4& color);

  private:
	static VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(
		VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
		VkDebugUtilsMessageTypeFlagsEXT messageType,
		const VkDebugUtilsMessengerCallbackDataEXT* pCallbackData,
		void* pUserData
	);

	void createVulkanInstance();
	void createSurface();
	VkPhysicalDevice selectPhysicalDevice();
	void selectGraphicsQueue();
	void createDevice();
	void initializeVMA();
	void createSwapchain();
	void destroySwapchain();
	VkShaderModule createShaderModule(const std::string& filename, shaderc_shader_kind kind) const;
	void createShaders();
	VkPipeline createGraphicsPipeline();
	void createSyncResources();
	void recreateImageAcquiredSemaphore(FrameResources& frameResource);
	void createCommandBuffers();
	VkCommandBuffer startTransientCommandBuffer();
	void submitTransientCommandBuffer(VkCommandBuffer commandBuffer);
	std::pair<uint32_t, GPUBuffer>
	createImage(VkCommandBuffer commandBuffer, unsigned char* imageData, uint32_t width, uint32_t height, int channels);
	GPUBuffer createBuffer(
		VkBufferUsageFlags usage,
		size_t byteSize,
		bool mappable,
		VmaMemoryUsage memoryUsage,
		VkMemoryPropertyFlags memoryProperties = 0,
		VmaAllocationCreateFlags hostAccess = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT
	);
	GPUBuffer createStaticBuffer(VkBufferUsageFlags usage, const void* data, size_t byteSize);
	void mapCopyBufferData(const GPUBuffer& buffer, size_t bufferOffset, const void* data, size_t byteSize);
	void createFallbackTexture();

	std::vector<uint32_t> uploadImages(const std::vector<Image>& cpuImages);
	std::vector<uint32_t> uploadSamplers(const std::vector<ModelSampler>& modelSamplers);

	uint32_t addBuffer(const GPUBuffer& buffer);

	void createDescriptorSets();
	void updateTextureDescriptors();

	void recreateFrameResourceDrawBuffers(FrameResources& resource, size_t size);

	VkDrawIndexedIndirectCommand buildDrawCommand(const SubMesh& subMesh, uint32_t firstInstance);
	void buildRenderItems(std::vector<RenderItem>& items);
	void buildStaticObjects();

	uint32_t cullCPU(FrameResources& frameResource, const FrustumPlanes& planes);

	VkPipeline createCullPipeline();
	void cullGPU(FrameResources& frameResource, const FrustumPlanes& planes, bool writeDebugBoxes, bool writeVisibility);

	void createDebugBuffer(FrameResources& frameResource);
	VkPipeline createDebugPipeline();

	void initializeImGui();

  private:
	constexpr static uint32_t VulkanAPIVersion{VK_API_VERSION_1_4};
	constexpr static uint32_t MaxFramesInFlight{2};
	constexpr static size_t MaxTextures{1024};
	constexpr static size_t InitialDrawBufferSize{1024};
	constexpr static uint32_t MaxDebugBoxes{262144};
	constexpr static uint32_t TimestampCount{4};
	constexpr static uint32_t StatisticsCount{2}; // cull, scene
	constexpr static VkQueryPipelineStatisticFlags PipelineStatisticFlags{
		VK_QUERY_PIPELINE_STATISTIC_INPUT_ASSEMBLY_VERTICES_BIT | VK_QUERY_PIPELINE_STATISTIC_INPUT_ASSEMBLY_PRIMITIVES_BIT
		| VK_QUERY_PIPELINE_STATISTIC_VERTEX_SHADER_INVOCATIONS_BIT | VK_QUERY_PIPELINE_STATISTIC_CLIPPING_INVOCATIONS_BIT
		| VK_QUERY_PIPELINE_STATISTIC_CLIPPING_PRIMITIVES_BIT | VK_QUERY_PIPELINE_STATISTIC_FRAGMENT_SHADER_INVOCATIONS_BIT
		| VK_QUERY_PIPELINE_STATISTIC_COMPUTE_SHADER_INVOCATIONS_BIT
	};
	constexpr static VkFormat SwapchainFormat{VK_FORMAT_B8G8R8A8_SRGB};
	constexpr static VkFormat DepthFormat{VK_FORMAT_D32_SFLOAT};

	SDL_Window* window{nullptr};

	VkDebugUtilsMessengerEXT debugMessenger{VK_NULL_HANDLE};

	uint64_t frameIndex{0};
	uint64_t nextSignalValue{MaxFramesInFlight + 1};

	VkInstance vulkanInstance{VK_NULL_HANDLE};
	VkPhysicalDevice physicalDevice{VK_NULL_HANDLE};
	VkDevice device{VK_NULL_HANDLE};
	std::string deviceName{"Unknown Device"};
	VkSurfaceKHR surface{VK_NULL_HANDLE};
	VmaAllocator vmaAllocator{nullptr};

	// Device limits
	uint32_t maxDrawIndirectCount{0};
	float timestampPeriod{0.0f};

	uint32_t graphicsQueueFamilyIndex{UINT32_MAX};
	VkQueue graphicsQueue{VK_NULL_HANDLE};

	VkSwapchainKHR swapchain{VK_NULL_HANDLE};
	std::vector<VkImage> swapchainImages;
	std::vector<VkImageView> swapchainImageViews;
	std::vector<VkSemaphore> renderCompleteSemaphores;
	bool requireSwapchainRecreation{false};
	uint32_t swapchainWidth{0};
	uint32_t swapchainHeight{0};

	VkImage depthImage{VK_NULL_HANDLE};
	VkImageView depthImageView{VK_NULL_HANDLE};
	VmaAllocation depthImageAllocation{nullptr};

	VkPipelineLayout pipelineLayout{VK_NULL_HANDLE};
	VkPipeline pipeline{VK_NULL_HANDLE};

	VkShaderModule vertShader{VK_NULL_HANDLE};
	VkShaderModule fragShader{VK_NULL_HANDLE};

	VkPipelineLayout cullPipelineLayout{VK_NULL_HANDLE};
	VkPipeline cullPipeline{VK_NULL_HANDLE};

	VkShaderModule cullShader{VK_NULL_HANDLE};

	VkPipelineLayout debugPipelineLayout{VK_NULL_HANDLE};
	VkPipeline debugPipeline{VK_NULL_HANDLE};

	VkShaderModule debugVertShader{VK_NULL_HANDLE};
	VkShaderModule debugFragShader{VK_NULL_HANDLE};

	VkSemaphore timelineSemaphore{VK_NULL_HANDLE};
	std::array<FrameResources, MaxFramesInFlight> frameResources;

	VkCommandPool transientCommandPool{VK_NULL_HANDLE};

	// CPU resources
	std::vector<Mesh> meshes;
	std::vector<SubMesh> subMeshes;

	// GPU resources
	uint32_t vertexBufferID = InvalidIndex;
	uint32_t indexBufferID = InvalidIndex;
	uint32_t materialBufferID = InvalidIndex;
	uint32_t subMeshInfoBufferID = InvalidIndex;
	std::vector<GPUImage> images;
	std::vector<VkSampler> samplers;
	std::vector<Texture> textures;
	std::vector<GPUBuffer> buffers;
	std::vector<Material> materials;

	// Static object data
	uint32_t objectBufferID = InvalidIndex;
	uint32_t boundsBufferID = InvalidIndex;
	uint32_t unculledDrawBufferID = InvalidIndex;
	std::vector<RenderItem> staticObjects;
	std::vector<AABB> objectBounds;
	AABB sceneBounds{};

	// Descriptors
	VkDescriptorSetLayout globalDescriptorSetLayout{VK_NULL_HANDLE};
	VkDescriptorSet globalDescriptorSet{VK_NULL_HANDLE};
	VkDescriptorPool descriptorPool{VK_NULL_HANDLE};

	// Scene data
	Scene scene;
	uint32_t rootNodeID = InvalidIndex;
	uint32_t lastRootNodeID = InvalidIndex;
	std::vector<std::pair<Node*, glm::mat4>> nodeRenderStack;
	std::vector<VkDrawIndexedIndirectCommand> stagedDrawCommands;
	std::vector<RenderItem> stagedRenderItems;

	// Debug
	FrameStats lastStats;
	tracy::VkCtx* tracyContext{nullptr};
	ValidationResult lastValidation;
	std::vector<DebugBox> pendingDebugBoxes;
	std::optional<DebugFrustum> pendingFrustum;
};