#pragma once
#include "LithenPCH.hpp"

#include "Core/Window.hpp"
#include "Core/Input.hpp"

#include "Graphics/VulkanContext.hpp"
#include "Graphics/Renderer.hpp"
#include "Graphics/Camera.hpp"

namespace Lithen {

	class Engine
	{
	public:
		Engine();
		~Engine();

		bool Update();
		void Render(const Camera& camera);
		void WaitIdle();

		float GetWindowAspectRatio() const;

		std::vector<GameObject>& GetGameObjects() { return m_Renderer.GetGameObjects(); }
		const VKContext& GetContext() const { return m_VKContext; }
		ImTextureID GetSceneTextureID() const { return m_Renderer.GetSceneTextureID(); }
		void ResizeSceneViewport(uint32_t width, uint32_t height) { m_Renderer.ResizeSceneViewport(width, height); }

		void BakeScene() { m_Renderer.BakeScene(); }

	public:
		glm::vec4 GlobalLightPos{ 0.0f, 4.0f, 3.0f, 15.0f };
		glm::vec4 GlobalLightColor{ 1.0f, 1.0f, 1.0f, 0.1f };

	private:
		Window m_Window;
		VKContext m_VKContext;
		Renderer m_Renderer;
	};

}
