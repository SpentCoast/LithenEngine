#include "Graphics/Renderer.hpp"

#include <cmath>

namespace Lithen {

	Renderer::Renderer(Window& window, const VKContext& vkContext)
		: m_Window{ window }, m_Context{ vkContext }, m_Swapchain{ window, vkContext }
	{
		m_SceneTextureIDs.fill(VK_NULL_HANDLE);
		m_SceneExtent = m_Swapchain.GetExtent();

		createSceneResources();
		createCommandPool();
		createSyncObjects();
		initImGui();
	}

	Renderer::~Renderer()
	{
		m_Context.GetDevice().waitIdle();

		unregisterSceneTextures();
		ImGui_ImplVulkan_Shutdown();
		ImGui_ImplGlfw_Shutdown();
		ImGui::DestroyContext();
	}

	void Renderer::DrawFrame(const Camera& camera, const glm::vec4& lightPos, const glm::vec4& lightColor)
	{
		auto fenceResult = m_Context.GetDevice().waitForFences(*m_InFlightFences[m_FrameIndex], vk::True, UINT64_MAX);
		if (fenceResult != vk::Result::eSuccess)
		{
			throw std::runtime_error("Failed to wait for fence!");
		}

		auto [result, imageIndex] = m_Swapchain.GetHandle().acquireNextImage(UINT64_MAX, *m_PresentCompleteSemaphores[m_FrameIndex], nullptr);

		if (result == vk::Result::eErrorOutOfDateKHR)
		{
			recreateSwapchain();
			return;
		}
		if ((result != vk::Result::eSuccess) && (result != vk::Result::eSuboptimalKHR))
		{
			assert(result == vk::Result::eTimeout || result == vk::Result::eNotReady);
			throw std::runtime_error("Failed to aquire swap chain image!");
		}

		for (size_t i = 0; i < m_GameObjects.size(); ++i)
		{
			glm::mat4 modelMatrix = m_GameObjects[i].GetTransform().Mat4();
			m_DescriptorManager->UpdateUBO(m_FrameIndex, i, modelMatrix, camera, lightPos, lightColor);
		}

		m_Context.GetDevice().resetFences(*m_InFlightFences[m_FrameIndex]);
		m_CommandBuffers[m_FrameIndex].reset();
		recordCommandBuffer(imageIndex);

		vk::PipelineStageFlags waitDestinationStageMask{ vk::PipelineStageFlagBits::eColorAttachmentOutput };
		const vk::SubmitInfo submitInfo{
			1,
			&*m_PresentCompleteSemaphores[m_FrameIndex],
			&waitDestinationStageMask,
			1,
			&*m_CommandBuffers[m_FrameIndex],
			1,
			&*m_RenderFinishedSemaphores[imageIndex]
		};

		m_Context.GetQueue().submit(submitInfo, *m_InFlightFences[m_FrameIndex]);

		const vk::PresentInfoKHR presentInfoKHR{
			1,
			&*m_RenderFinishedSemaphores[imageIndex],
			1,
			&*m_Swapchain.GetHandle(),
			&imageIndex,
		};

		result = m_Context.GetQueue().presentKHR(presentInfoKHR);
		if ((result == vk::Result::eSuboptimalKHR) || (result == vk::Result::eErrorOutOfDateKHR) || m_Window.WasResized())
		{
			m_Window.ResetResizeFlag();
			recreateSwapchain();
		}
		else
		{
			assert(result == vk::Result::eSuccess);
		}

		m_FrameIndex = (m_FrameIndex + 1) % MAX_FRAMES_IN_FLIGHT;
	}

	void Renderer::BakeScene()
	{
		size_t objectCount = std::max(static_cast<size_t>(1), m_GameObjects.size());

		m_DescriptorManager = std::make_unique<DescriptorManager>(m_Context, MAX_FRAMES_IN_FLIGHT, objectCount);

		std::vector<std::shared_ptr<Texture>> textures;
		for (const auto& object : m_GameObjects)
		{
			textures.push_back(object.GetTexture());
		}

		m_DescriptorManager->CreateObjectDescriptorSets(m_GameObjects, textures);
		createGraphicsPipeline();
		createCommandBuffers();
	}

	void Renderer::ResizeSceneViewport(uint32_t width, uint32_t height)
	{
		if (width == 0 || height == 0)
		{
			return;
		}
		if (width == m_SceneExtent.width && height == m_SceneExtent.height)
		{
			return;
		}

		m_Context.GetDevice().waitIdle();

		unregisterSceneTextures();
		m_SceneExtent = vk::Extent2D{ width, height };
		createSceneResources();
		registerSceneTextures();
	}

	void Renderer::createGraphicsPipeline()
	{
		auto bindingDescription = Vertex::GetBindingDescription();
		auto attributeDescriptions = Vertex::GetAttributeDescriptions();
		vk::PipelineVertexInputStateCreateInfo vertexInputInfo{
			{},
			1,
			&bindingDescription,
			static_cast<uint32_t>(attributeDescriptions.size()),
			attributeDescriptions.data()
		};

		m_GraphicsPipeline = std::make_unique<GraphicsPipeline>(
			m_Context,
			"Shaders/slang.spv",
			m_Context.GetMsaaSamples(),
			m_DescriptorManager->GetLayout(),
			m_Swapchain.GetFormat(),
			Texture::FindDepthFormat(m_Context),
			vertexInputInfo);
	}

	void Renderer::createCommandPool()
	{
		vk::CommandPoolCreateInfo poolInfo{ vk::CommandPoolCreateFlagBits::eResetCommandBuffer, m_Context.GetQueueIndex() };
		m_CommandPool = vk::raii::CommandPool{ m_Context.GetDevice(), poolInfo };
	}

	void Renderer::createSceneResources()
	{
		vk::Format depthFormat = Texture::FindDepthFormat(m_Context);
		vk::SampleCountFlagBits msaa = m_Context.GetMsaaSamples();

		for (int i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i)
		{
			if (msaa != vk::SampleCountFlagBits::e1)
			{
				m_ColorTextures[i] = Texture::CreateAttachment(
					m_Context,
					m_SceneExtent.width,
					m_SceneExtent.height,
					msaa,
					m_Swapchain.GetFormat(),
					vk::ImageUsageFlagBits::eTransientAttachment |
					vk::ImageUsageFlagBits::eColorAttachment,
					vk::ImageAspectFlagBits::eColor
				);
			}

			m_DepthTextures[i] = Texture::CreateAttachment(
				m_Context,
				m_SceneExtent.width,
				m_SceneExtent.height,
				msaa,
				depthFormat,
				vk::ImageUsageFlagBits::eDepthStencilAttachment,
				vk::ImageAspectFlagBits::eDepth
			);

			m_SceneTextures[i] = Texture::CreateAttachment(
				m_Context,
				m_SceneExtent.width,
				m_SceneExtent.height,
				vk::SampleCountFlagBits::e1,
				m_Swapchain.GetFormat(),
				vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eSampled,
				vk::ImageAspectFlagBits::eColor,
				true
			);
		}
	}

	void Renderer::createCommandBuffers()
	{
		vk::CommandBufferAllocateInfo allocInfo{
			m_CommandPool,
			vk::CommandBufferLevel::ePrimary,
			MAX_FRAMES_IN_FLIGHT
		};
		m_CommandBuffers = vk::raii::CommandBuffers{ m_Context.GetDevice(), allocInfo };
	}

	void Renderer::createSyncObjects()
	{
		assert(m_PresentCompleteSemaphores.empty() && m_RenderFinishedSemaphores.empty() && m_InFlightFences.empty());

		for (size_t i = 0; i < m_Swapchain.GetImages().size(); ++i)
		{
			m_RenderFinishedSemaphores.emplace_back(m_Context.GetDevice(), vk::SemaphoreCreateInfo{});
		}

		for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i)
		{
			m_PresentCompleteSemaphores.emplace_back(m_Context.GetDevice(), vk::SemaphoreCreateInfo{});
			m_InFlightFences.emplace_back(m_Context.GetDevice(), vk::FenceCreateInfo{ vk::FenceCreateFlagBits::eSignaled });
		}
	}

	void Renderer::initImGui()
	{
		createImGuiPool();
		IMGUI_CHECKVERSION();
		ImGui::CreateContext();

		ImGuiIO& io = ImGui::GetIO();
		io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
		io.ConfigWindowsMoveFromTitleBarOnly = true;

		applyImGuiStyle();
		ImGui_ImplGlfw_InitForVulkan(m_Window.GetWindowHandle(), true);

		ImGui_ImplVulkan_InitInfo initInfo{};
		initInfo.ApiVersion = VK_API_VERSION_1_4;
		initInfo.Instance = *m_Context.GetInstance();
		initInfo.PhysicalDevice = *m_Context.GetPhysicalDevice();
		initInfo.Device = *m_Context.GetDevice();
		initInfo.QueueFamily = m_Context.GetQueueIndex();
		initInfo.Queue = *m_Context.GetQueue();
		initInfo.PipelineCache = VK_NULL_HANDLE;
		initInfo.DescriptorPool = *m_ImGuiDescriptorPool;
		initInfo.MinImageCount = MAX_FRAMES_IN_FLIGHT;
		initInfo.ImageCount = std::max<uint32_t>(MAX_FRAMES_IN_FLIGHT, static_cast<uint32_t>(m_Swapchain.GetImages().size()));

		initInfo.UseDynamicRendering = true;

		initInfo.PipelineInfoMain.Subpass = 0;
		initInfo.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;

		VkFormat colorFormat = static_cast<VkFormat>(m_Swapchain.GetFormat());

		initInfo.PipelineInfoMain.PipelineRenderingCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR;
		initInfo.PipelineInfoMain.PipelineRenderingCreateInfo.pNext = nullptr;
		initInfo.PipelineInfoMain.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
		initInfo.PipelineInfoMain.PipelineRenderingCreateInfo.pColorAttachmentFormats = &colorFormat;
		initInfo.PipelineInfoMain.PipelineRenderingCreateInfo.depthAttachmentFormat = VK_FORMAT_UNDEFINED;
		initInfo.PipelineInfoMain.PipelineRenderingCreateInfo.stencilAttachmentFormat = VK_FORMAT_UNDEFINED;

		ImGui_ImplVulkan_Init(&initInfo);

		registerSceneTextures();
	}

	void Renderer::applyImGuiStyle()
	{
		ImGui::StyleColorsDark();
		ImGuiStyle& style = ImGui::GetStyle();

		style.WindowPadding = ImVec2(8.0f, 8.0f);
		style.FramePadding = ImVec2(6.0f, 4.0f);
		style.ItemSpacing = ImVec2(6.0f, 4.0f);
		style.IndentSpacing = 16.0f;
		style.ScrollbarSize = 12.0f;
		style.GrabMinSize = 8.0f;

		style.WindowBorderSize = 1.0f;
		style.ChildBorderSize = 1.0f;
		style.PopupBorderSize = 1.0f;
		style.FrameBorderSize = 0.0f;
		style.TabBorderSize = 0.0f;
		style.DockingSeparatorSize = 2.0f;

		style.WindowRounding = 0.0f;
		style.ChildRounding = 2.0f;
		style.FrameRounding = 3.0f;
		style.PopupRounding = 3.0f;
		style.ScrollbarRounding = 4.0f;
		style.GrabRounding = 3.0f;
		style.TabRounding = 3.0f;

		ImVec4* colors = style.Colors;
		colors[ImGuiCol_Text]                   = ImVec4(0.86f, 0.86f, 0.86f, 1.00f);
		colors[ImGuiCol_TextDisabled]           = ImVec4(0.50f, 0.50f, 0.50f, 1.00f);
		colors[ImGuiCol_WindowBg]               = ImVec4(0.16f, 0.16f, 0.16f, 1.00f);
		colors[ImGuiCol_ChildBg]                = ImVec4(0.16f, 0.16f, 0.16f, 1.00f);
		colors[ImGuiCol_PopupBg]                = ImVec4(0.14f, 0.14f, 0.14f, 0.98f);
		colors[ImGuiCol_Border]                 = ImVec4(0.09f, 0.09f, 0.09f, 1.00f);
		colors[ImGuiCol_BorderShadow]           = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
		colors[ImGuiCol_FrameBg]                = ImVec4(0.11f, 0.11f, 0.11f, 1.00f);
		colors[ImGuiCol_FrameBgHovered]         = ImVec4(0.20f, 0.20f, 0.20f, 1.00f);
		colors[ImGuiCol_FrameBgActive]          = ImVec4(0.24f, 0.24f, 0.24f, 1.00f);
		colors[ImGuiCol_TitleBg]                = ImVec4(0.12f, 0.12f, 0.12f, 1.00f);
		colors[ImGuiCol_TitleBgActive]          = ImVec4(0.14f, 0.14f, 0.14f, 1.00f);
		colors[ImGuiCol_TitleBgCollapsed]       = ImVec4(0.10f, 0.10f, 0.10f, 1.00f);
		colors[ImGuiCol_MenuBarBg]              = ImVec4(0.12f, 0.12f, 0.12f, 1.00f);
		colors[ImGuiCol_ScrollbarBg]            = ImVec4(0.12f, 0.12f, 0.12f, 1.00f);
		colors[ImGuiCol_ScrollbarGrab]          = ImVec4(0.28f, 0.28f, 0.28f, 1.00f);
		colors[ImGuiCol_ScrollbarGrabHovered]   = ImVec4(0.36f, 0.36f, 0.36f, 1.00f);
		colors[ImGuiCol_ScrollbarGrabActive]    = ImVec4(0.45f, 0.45f, 0.45f, 1.00f);
		colors[ImGuiCol_CheckMark]              = ImVec4(0.24f, 0.52f, 0.78f, 1.00f);
		colors[ImGuiCol_SliderGrab]             = ImVec4(0.24f, 0.52f, 0.78f, 1.00f);
		colors[ImGuiCol_SliderGrabActive]       = ImVec4(0.30f, 0.60f, 0.88f, 1.00f);
		colors[ImGuiCol_Button]                 = ImVec4(0.26f, 0.26f, 0.26f, 1.00f);
		colors[ImGuiCol_ButtonHovered]          = ImVec4(0.32f, 0.32f, 0.32f, 1.00f);
		colors[ImGuiCol_ButtonActive]           = ImVec4(0.17f, 0.36f, 0.53f, 1.00f);
		colors[ImGuiCol_Header]                 = ImVec4(0.22f, 0.22f, 0.22f, 1.00f);
		colors[ImGuiCol_HeaderHovered]          = ImVec4(0.28f, 0.28f, 0.28f, 1.00f);
		colors[ImGuiCol_HeaderActive]           = ImVec4(0.17f, 0.36f, 0.53f, 1.00f);
		colors[ImGuiCol_Separator]              = ImVec4(0.10f, 0.10f, 0.10f, 1.00f);
		colors[ImGuiCol_SeparatorHovered]       = ImVec4(0.24f, 0.52f, 0.78f, 0.78f);
		colors[ImGuiCol_SeparatorActive]        = ImVec4(0.24f, 0.52f, 0.78f, 1.00f);
		colors[ImGuiCol_ResizeGrip]             = ImVec4(0.24f, 0.52f, 0.78f, 0.25f);
		colors[ImGuiCol_ResizeGripHovered]      = ImVec4(0.24f, 0.52f, 0.78f, 0.67f);
		colors[ImGuiCol_ResizeGripActive]       = ImVec4(0.24f, 0.52f, 0.78f, 0.95f);
		colors[ImGuiCol_Tab]                    = ImVec4(0.12f, 0.12f, 0.12f, 1.00f);
		colors[ImGuiCol_TabHovered]             = ImVec4(0.24f, 0.24f, 0.24f, 1.00f);
		colors[ImGuiCol_TabSelected]            = ImVec4(0.20f, 0.20f, 0.20f, 1.00f);
		colors[ImGuiCol_TabSelectedOverline]    = ImVec4(0.24f, 0.52f, 0.78f, 1.00f);
		colors[ImGuiCol_TabDimmed]              = ImVec4(0.11f, 0.11f, 0.11f, 1.00f);
		colors[ImGuiCol_TabDimmedSelected]      = ImVec4(0.17f, 0.17f, 0.17f, 1.00f);
		colors[ImGuiCol_DockingPreview]         = ImVec4(0.24f, 0.52f, 0.78f, 0.55f);
		colors[ImGuiCol_DockingEmptyBg]         = ImVec4(0.10f, 0.10f, 0.10f, 1.00f);

		vk::Format fmt = m_Swapchain.GetFormat();
		bool isSrgb = (fmt == vk::Format::eB8G8R8A8Srgb || fmt == vk::Format::eR8G8B8A8Srgb || fmt == vk::Format::eA8B8G8R8SrgbPack32);
		if (isSrgb)
		{
			auto srgbToLinear = [](float c) -> float {
				return (c <= 0.04045f) ? (c / 12.92f) : std::pow((c + 0.055f) / 1.055f, 2.4f);
			};
			for (int i = 0; i < ImGuiCol_COUNT; ++i)
			{
				colors[i].x = srgbToLinear(colors[i].x);
				colors[i].y = srgbToLinear(colors[i].y);
				colors[i].z = srgbToLinear(colors[i].z);
			}
		}
	}

	void Renderer::registerSceneTextures()
	{
		for (int i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i)
		{
			m_SceneTextureIDs[i] = ImGui_ImplVulkan_AddTexture(
				static_cast<VkImageView>(*m_SceneTextures[i].GetImageView()),
				VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
			);
		}
	}

	void Renderer::unregisterSceneTextures()
	{
		for (int i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i)
		{
			if (m_SceneTextureIDs[i] != VK_NULL_HANDLE)
			{
				ImGui_ImplVulkan_RemoveTexture(m_SceneTextureIDs[i]);
				m_SceneTextureIDs[i] = VK_NULL_HANDLE;
			}
		}
	}

	void Renderer::recreateSwapchain()
	{
		vk::Format oldFormat = m_Swapchain.GetFormat();
		m_Swapchain.Recreate();

		if (m_RenderFinishedSemaphores.size() != m_Swapchain.GetImages().size())
		{
			m_RenderFinishedSemaphores.clear();
			for (size_t i = 0; i < m_Swapchain.GetImages().size(); ++i)
			{
				m_RenderFinishedSemaphores.emplace_back(m_Context.GetDevice(), vk::SemaphoreCreateInfo{});
			}
		}

		if (m_Swapchain.GetFormat() != oldFormat)
		{
			unregisterSceneTextures();
			createSceneResources();
			registerSceneTextures();
			if (m_DescriptorManager)
			{
				createGraphicsPipeline();
			}
		}
	}

	void Renderer::createImGuiPool()
	{
		std::array<vk::DescriptorPoolSize, 11> poolSizes = {
			vk::DescriptorPoolSize{ vk::DescriptorType::eSampler, 1000 },
			vk::DescriptorPoolSize{ vk::DescriptorType::eCombinedImageSampler, 1000 },
			vk::DescriptorPoolSize{ vk::DescriptorType::eSampledImage, 1000 },
			vk::DescriptorPoolSize{ vk::DescriptorType::eStorageImage, 1000 },
			vk::DescriptorPoolSize{ vk::DescriptorType::eUniformTexelBuffer, 1000 },
			vk::DescriptorPoolSize{ vk::DescriptorType::eStorageTexelBuffer, 1000 },
			vk::DescriptorPoolSize{ vk::DescriptorType::eUniformBuffer, 1000 },
			vk::DescriptorPoolSize{ vk::DescriptorType::eStorageBuffer, 1000 },
			vk::DescriptorPoolSize{ vk::DescriptorType::eUniformBufferDynamic, 1000 },
			vk::DescriptorPoolSize{ vk::DescriptorType::eStorageBufferDynamic, 1000 },
			vk::DescriptorPoolSize{ vk::DescriptorType::eInputAttachment, 1000 }
		};

		vk::DescriptorPoolCreateInfo poolInfo{
			vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
			1000 * 11,
			poolSizes
		};
		m_ImGuiDescriptorPool = vk::raii::DescriptorPool{ m_Context.GetDevice(), poolInfo };
	}

	void Renderer::recordCommandBuffer(uint32_t imageIndex)
	{
		auto& commandBuffer = m_CommandBuffers[m_FrameIndex];
		commandBuffer.begin({});

		bool useMsaa = m_Context.GetMsaaSamples() != vk::SampleCountFlagBits::e1;

		transitionImageLayout(
			*m_SceneTextures[m_FrameIndex].GetImage(),
			vk::ImageLayout::eUndefined,
			vk::ImageLayout::eColorAttachmentOptimal,
			vk::AccessFlagBits2::eNone,
			vk::AccessFlagBits2::eColorAttachmentWrite,
			vk::PipelineStageFlagBits2::eTopOfPipe,
			vk::PipelineStageFlagBits2::eColorAttachmentOutput,
			vk::ImageAspectFlagBits::eColor
		);

		if (useMsaa)
		{
			transitionImageLayout(
				*m_ColorTextures[m_FrameIndex].GetImage(),
				vk::ImageLayout::eUndefined,
				vk::ImageLayout::eColorAttachmentOptimal,
				vk::AccessFlagBits2::eNone,
				vk::AccessFlagBits2::eColorAttachmentWrite,
				vk::PipelineStageFlagBits2::eTopOfPipe,
				vk::PipelineStageFlagBits2::eColorAttachmentOutput,
				vk::ImageAspectFlagBits::eColor
			);
		}

		transitionImageLayout(
			*m_DepthTextures[m_FrameIndex].GetImage(),
			vk::ImageLayout::eUndefined,
			vk::ImageLayout::eDepthAttachmentOptimal,
			vk::AccessFlagBits2::eNone,
			vk::AccessFlagBits2::eDepthStencilAttachmentRead | vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
			vk::PipelineStageFlagBits2::eTopOfPipe,
			vk::PipelineStageFlagBits2::eEarlyFragmentTests | vk::PipelineStageFlagBits2::eLateFragmentTests,
			vk::ImageAspectFlagBits::eDepth
		);

		vk::ClearValue sceneClearColor = vk::ClearColorValue{ 0.015f, 0.017f, 0.021f, 1.0f };
		vk::ClearValue uiClearColor = vk::ClearColorValue{ 0.0f, 0.0f, 0.0f, 1.0f };
		vk::ClearValue clearDepth = vk::ClearDepthStencilValue{ 1.0f, 0 };

		vk::RenderingAttachmentInfo sceneColorAttachment{};
		if (useMsaa)
		{
			sceneColorAttachment = vk::RenderingAttachmentInfo{
				*m_ColorTextures[m_FrameIndex].GetImageView(),
				vk::ImageLayout::eColorAttachmentOptimal,
				vk::ResolveModeFlagBits::eAverage,
				*m_SceneTextures[m_FrameIndex].GetImageView(),
				vk::ImageLayout::eColorAttachmentOptimal,
				vk::AttachmentLoadOp::eClear,
				vk::AttachmentStoreOp::eDontCare,
				sceneClearColor
			};
		}
		else
		{
			sceneColorAttachment = vk::RenderingAttachmentInfo{
				*m_SceneTextures[m_FrameIndex].GetImageView(),
				vk::ImageLayout::eColorAttachmentOptimal,
				vk::ResolveModeFlagBits::eNone,
				nullptr,
				vk::ImageLayout::eUndefined,
				vk::AttachmentLoadOp::eClear,
				vk::AttachmentStoreOp::eStore,
				sceneClearColor
			};
		}

		vk::RenderingAttachmentInfo depthAttachment{
			*m_DepthTextures[m_FrameIndex].GetImageView(),
			vk::ImageLayout::eDepthAttachmentOptimal,
			{}, {}, {},
			vk::AttachmentLoadOp::eClear,
			vk::AttachmentStoreOp::eDontCare,
			clearDepth
		};

		vk::RenderingInfo sceneRenderingInfo{
			{},
			vk::Rect2D{ vk::Offset2D{ 0, 0 }, m_SceneExtent },
			1,
			{},
			1,
			&sceneColorAttachment,
			&depthAttachment
		};

		commandBuffer.beginRendering(sceneRenderingInfo);
		commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, *m_GraphicsPipeline->GetHandle());
		commandBuffer.setViewport(
			0,
			vk::Viewport{
				0.0f,
				0.0f,
				static_cast<float>(m_SceneExtent.width),
				static_cast<float>(m_SceneExtent.height),
				0.0f,
				1.0f
			});
		commandBuffer.setScissor(0, vk::Rect2D{ vk::Offset2D{0, 0}, m_SceneExtent });

		for (size_t i = 0; i < m_GameObjects.size(); ++i)
		{
			auto& obj = m_GameObjects[i];

			obj.GetModel()->Bind(commandBuffer);

			commandBuffer.bindDescriptorSets(
				vk::PipelineBindPoint::eGraphics,
				*m_GraphicsPipeline->GetLayout(),
				0,
				m_DescriptorManager->GetSet(i, m_FrameIndex),
				nullptr
			);

			obj.GetModel()->Draw(commandBuffer);
		}
		commandBuffer.endRendering();

		transitionImageLayout(
			*m_SceneTextures[m_FrameIndex].GetImage(),
			vk::ImageLayout::eColorAttachmentOptimal,
			vk::ImageLayout::eShaderReadOnlyOptimal,
			vk::AccessFlagBits2::eColorAttachmentWrite,
			vk::AccessFlagBits2::eShaderRead,
			vk::PipelineStageFlagBits2::eColorAttachmentOutput,
			vk::PipelineStageFlagBits2::eFragmentShader,
			vk::ImageAspectFlagBits::eColor
		);

		transitionImageLayout(
			m_Swapchain.GetImages()[imageIndex],
			vk::ImageLayout::eUndefined,
			vk::ImageLayout::eColorAttachmentOptimal,
			vk::AccessFlagBits2::eNone,
			vk::AccessFlagBits2::eColorAttachmentWrite,
			vk::PipelineStageFlagBits2::eColorAttachmentOutput,
			vk::PipelineStageFlagBits2::eColorAttachmentOutput,
			vk::ImageAspectFlagBits::eColor
		);

		vk::RenderingAttachmentInfo uiColorAttachment{
			*m_Swapchain.GetImageViews()[imageIndex],
			vk::ImageLayout::eColorAttachmentOptimal,
			vk::ResolveModeFlagBits::eNone,
			nullptr,
			vk::ImageLayout::eUndefined,
			vk::AttachmentLoadOp::eClear,
			vk::AttachmentStoreOp::eStore,
			uiClearColor
		};

		vk::RenderingInfo uiRenderingInfo{
			{},
			vk::Rect2D{ vk::Offset2D{ 0, 0 }, m_Swapchain.GetExtent() },
			1,
			{},
			1,
			&uiColorAttachment,
			nullptr
		};

		commandBuffer.beginRendering(uiRenderingInfo);
		ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), *commandBuffer);
		commandBuffer.endRendering();

		transitionImageLayout(
			m_Swapchain.GetImages()[imageIndex],
			vk::ImageLayout::eColorAttachmentOptimal,
			vk::ImageLayout::ePresentSrcKHR,
			vk::AccessFlagBits2::eColorAttachmentWrite,
			vk::AccessFlagBits2::eNone,
			vk::PipelineStageFlagBits2::eColorAttachmentOutput,
			vk::PipelineStageFlagBits2::eBottomOfPipe,
			vk::ImageAspectFlagBits::eColor
		);

		commandBuffer.end();
	}

	void Renderer::transitionImageLayout(
		vk::Image image,
		vk::ImageLayout oldLayout,
		vk::ImageLayout newLayout,
		vk::AccessFlags2 srcAccessMask,
		vk::AccessFlags2 dstAccessMask,
		vk::PipelineStageFlags2 srcStageMask,
		vk::PipelineStageFlags2 dstStageMask,
		vk::ImageAspectFlags imageAspectFlags)
	{
		vk::ImageMemoryBarrier2 imageMemoryBarrier{
			srcStageMask,
			srcAccessMask,
			dstStageMask,
			dstAccessMask,
			oldLayout,
			newLayout,
			VK_QUEUE_FAMILY_IGNORED,
			VK_QUEUE_FAMILY_IGNORED,
			image,
			vk::ImageSubresourceRange{
				imageAspectFlags,
				0,
				1,
				0,
				1
			}
		};

		vk::DependencyInfo dependencyInfo{
			{}, {}, {}, {}, {},
			1,
			&imageMemoryBarrier
		};

		m_CommandBuffers[m_FrameIndex].pipelineBarrier2(dependencyInfo);
	}

}
