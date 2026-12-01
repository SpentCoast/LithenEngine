#pragma once
#include "LithenPCH.hpp"

#include "Core/GameObject.hpp"

#include "Graphics/VulkanContext.hpp"
#include "Graphics/Swapchain.hpp"
#include "Graphics/Buffer.hpp"
#include "Graphics/Texture.hpp"
#include "Graphics/GraphicsPipeline.hpp"
#include "Graphics/DescriptorManager.hpp"
#include "Graphics/Model.hpp"
#include "Graphics/Camera.hpp"

namespace Lithen {

	namespace {

		constexpr int MAX_FRAMES_IN_FLIGHT = 2;

	}

	class Renderer
	{
	public:
		Renderer(Window& window, const VKContext& vkContext);
		~Renderer();

		void DrawFrame(const Camera& camera, const glm::vec4& lightPos, const glm::vec4& lightColor);
		void BakeScene();

		std::vector<GameObject>& GetGameObjects() { return m_GameObjects; }
		ImTextureID GetSceneTextureID() const { return reinterpret_cast<ImTextureID>(m_SceneTextureIDs[m_FrameIndex]); }
		void ResizeSceneViewport(uint32_t width, uint32_t height);

	private:
		void createGraphicsPipeline();
		void createCommandPool();
		void createSceneResources();
		void createCommandBuffers();
		void createSyncObjects();
		void initImGui();
		void applyImGuiStyle();
		void registerSceneTextures();
		void unregisterSceneTextures();

		void recreateSwapchain();

		void createImGuiPool();

		void recordCommandBuffer(uint32_t imageIndex);
		void transitionImageLayout(
			vk::Image image,
			vk::ImageLayout oldLayout,
			vk::ImageLayout newLayout,
			vk::AccessFlags2 srcAccessMask,
			vk::AccessFlags2 dstAccessMask,
			vk::PipelineStageFlags2 srcStageMask,
			vk::PipelineStageFlags2 dstStageMask,
			vk::ImageAspectFlags imageAspectFlags);

	private:
		Window& m_Window;
		const VKContext& m_Context;
		Swapchain m_Swapchain;

		std::vector<GameObject> m_GameObjects;

		std::unique_ptr<GraphicsPipeline> m_GraphicsPipeline;
		std::unique_ptr<DescriptorManager> m_DescriptorManager;

		vk::raii::DescriptorPool m_ImGuiDescriptorPool = nullptr;

		vk::raii::CommandPool m_CommandPool = nullptr;
		std::vector<vk::raii::CommandBuffer> m_CommandBuffers;

		vk::Extent2D m_SceneExtent{ 0, 0 };
		std::array<Texture, MAX_FRAMES_IN_FLIGHT> m_ColorTextures;
		std::array<Texture, MAX_FRAMES_IN_FLIGHT> m_DepthTextures;
		std::array<Texture, MAX_FRAMES_IN_FLIGHT> m_SceneTextures;
		std::array<VkDescriptorSet, MAX_FRAMES_IN_FLIGHT> m_SceneTextureIDs;

		std::vector<vk::raii::Semaphore> m_PresentCompleteSemaphores;
		std::vector<vk::raii::Semaphore> m_RenderFinishedSemaphores;
		std::vector<vk::raii::Fence> m_InFlightFences;
		uint32_t m_FrameIndex = 0;
	};

}
