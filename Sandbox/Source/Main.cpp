#include <Lithen.hpp>

#include <imgui.h>
#include <imgui_internal.h>

#include <memory>
#include <string>
#include <vector>
#include <iostream>

enum class SelectionType
{
	None,
	GameObject,
	PointLight
};

int main(int argc, char** argv)
{
	try
	{
		Lithen::Engine engine;

		auto roomModel = std::make_shared<Lithen::Model>(engine.GetContext(), "Models/viking_room.glb");
		auto roomTexture = std::make_shared<Lithen::Texture>(Lithen::Texture::LoadFromFile(engine.GetContext(), "Textures/viking_room.ktx2"));

		auto cubeModel = std::make_shared<Lithen::Model>(engine.GetContext(), "Models/cube.glb");
		auto cubeTexture = std::make_shared<Lithen::Texture>(Lithen::Texture::LoadFromFile(engine.GetContext(), "Textures/cube.ktx2"));

		auto monkeyModel = std::make_shared<Lithen::Model>(engine.GetContext(), "Models/monkey.glb");
		auto monkeyTexture = std::make_shared<Lithen::Texture>(Lithen::Texture::LoadFromFile(engine.GetContext(), "Textures/monkey.ktx2"));

		Lithen::GameObject obj1{ roomModel, roomTexture };
		obj1.GetTransform().Translation = { 0.0f, 0.0f, 0.0f };

		Lithen::GameObject obj2{ cubeModel, cubeTexture };
		obj2.GetTransform().Translation = { 2.0f, 0.0f, 0.0f };

		Lithen::GameObject obj3{ monkeyModel, monkeyTexture };
		obj3.GetTransform().Translation = { -2.0f, 0.0f, 0.0f };

		engine.GetGameObjects().push_back(std::move(obj1));
		engine.GetGameObjects().push_back(std::move(obj2));
		engine.GetGameObjects().push_back(std::move(obj3));

		std::vector<std::string> objectNames = {
			"Viking Room",
			"Cube",
			"Monkey"
		};

		engine.BakeScene();

		Lithen::Camera camera{ glm::vec3{ 0.0f, 4.0f, 3.0f }, 45.0f, engine.GetWindowAspectRatio(), 0.1f, 100.0f };
		camera.LookAt(glm::vec3{ 0.0f, 0.0f, 0.0f });

		float lastFrameTime = static_cast<float>(glfwGetTime());
		glm::vec2 lastMousePos = Lithen::Input::GetMousePosition();

		SelectionType selectionType = SelectionType::GameObject;
		size_t selectedObjectIndex = 0;

		bool showScene = true;
		bool showHierarchy = true;
		bool showInspector = true;
		bool firstFrame = true;
		bool resetLayout = false;
		bool isDraggingCamera = false;

		while (engine.Update())
		{
			float currentFrameTime = static_cast<float>(glfwGetTime());
			float deltaTime = currentFrameTime - lastFrameTime;
			lastFrameTime = currentFrameTime;

			if (ImGui::BeginMainMenuBar())
			{
				if (ImGui::BeginMenu("Window"))
				{
					ImGui::MenuItem("Scene", nullptr, &showScene);
					ImGui::MenuItem("Hierarchy", nullptr, &showHierarchy);
					ImGui::MenuItem("Inspector", nullptr, &showInspector);
					ImGui::Separator();
					if (ImGui::MenuItem("Reset Layout"))
					{
						showScene = true;
						showHierarchy = true;
						showInspector = true;
						resetLayout = true;
					}
					ImGui::EndMenu();
				}

				char statsText[64];
				float fps = ImGui::GetIO().Framerate;
				float frameMs = (fps > 0.0f) ? (1000.0f / fps) : 0.0f;
				snprintf(statsText, sizeof(statsText), "%.1f FPS (%.2f ms)", fps, frameMs);
				float textWidth = ImGui::CalcTextSize(statsText).x;
				ImGui::SetCursorPosX(ImGui::GetWindowWidth() - textWidth - ImGui::GetStyle().ItemSpacing.x * 2.0f);
				ImGui::TextDisabled("%s", statsText);

				ImGui::EndMainMenuBar();
			}

			ImGuiViewport* viewport = ImGui::GetMainViewport();
			ImGuiID dockspaceId = ImHashStr("LithenEditorDockSpace");

			if (resetLayout || firstFrame)
			{
				ImGuiDockNode* rootNode = ImGui::DockBuilderGetNode(dockspaceId);
				if (resetLayout || rootNode == nullptr || !rootNode->IsSplitNode())
				{
					ImGui::DockBuilderRemoveNode(dockspaceId);
					ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
					ImGui::DockBuilderSetNodePos(dockspaceId, viewport->WorkPos);
					ImGui::DockBuilderSetNodeSize(dockspaceId, viewport->WorkSize);

					ImGuiID dockMainId = dockspaceId;
					ImGuiID dockLeftId = ImGui::DockBuilderSplitNode(dockMainId, ImGuiDir_Left, 0.20f, nullptr, &dockMainId);
					ImGuiID dockRightId = ImGui::DockBuilderSplitNode(dockMainId, ImGuiDir_Right, 0.28f, nullptr, &dockMainId);

					ImGui::DockBuilderDockWindow("Hierarchy", dockLeftId);
					ImGui::DockBuilderDockWindow("Scene", dockMainId);
					ImGui::DockBuilderDockWindow("Inspector", dockRightId);
					ImGui::DockBuilderFinish(dockspaceId);
				}
				firstFrame = false;
				resetLayout = false;
			}

			ImGui::DockSpaceOverViewport(dockspaceId, viewport, ImGuiDockNodeFlags_None);

			bool isSceneFocused = false;
			bool isSceneHovered = false;
			if (showScene)
			{
				ImGui::SetNextWindowSize(ImVec2(800.0f, 600.0f), ImGuiCond_FirstUseEver);
				ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
				if (ImGui::Begin("Scene", &showScene, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
				{
					ImVec2 viewportSize = ImGui::GetContentRegionAvail();
					ImVec2 fbScale = ImGui::GetIO().DisplayFramebufferScale;
					uint32_t vpWidth = (viewportSize.x > 0.0f) ? static_cast<uint32_t>(viewportSize.x * fbScale.x) : 0;
					uint32_t vpHeight = (viewportSize.y > 0.0f) ? static_cast<uint32_t>(viewportSize.y * fbScale.y) : 0;

					if (vpWidth > 0 && vpHeight > 0)
					{
						camera.SetAspectRatio(viewportSize.x / viewportSize.y);
						engine.ResizeSceneViewport(vpWidth, vpHeight);
						ImGui::Image(engine.GetSceneTextureID(), viewportSize);
						isSceneHovered = ImGui::IsItemHovered();

						if (isSceneHovered && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)))
						{
							ImGui::SetWindowFocus();
							isDraggingCamera = true;
						}
					}

					isSceneFocused = ImGui::IsWindowFocused();
				}
				ImGui::End();
				ImGui::PopStyleVar();
			}

			auto& objects = engine.GetGameObjects();

			if (showHierarchy)
			{
				ImGui::SetNextWindowSize(ImVec2(260.0f, 500.0f), ImGuiCond_FirstUseEver);
				if (ImGui::Begin("Hierarchy", &showHierarchy))
				{
					ImGuiTreeNodeFlags sceneFlags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_Framed;
					if (ImGui::TreeNodeEx("SampleScene", sceneFlags))
					{
						for (size_t i = 0; i < objects.size(); ++i)
						{
							ImGui::PushID(static_cast<int>(i));
							const std::string label = (i < objectNames.size()) ? objectNames[i] : ("GameObject " + std::to_string(i));
							bool isSelected = (selectionType == SelectionType::GameObject && selectedObjectIndex == i);
							if (ImGui::Selectable(label.c_str(), isSelected))
							{
								selectionType = SelectionType::GameObject;
								selectedObjectIndex = i;
							}
							ImGui::PopID();
						}

						bool isLightSelected = (selectionType == SelectionType::PointLight);
						if (ImGui::Selectable("Point Light", isLightSelected))
						{
							selectionType = SelectionType::PointLight;
						}

						ImGui::TreePop();
					}

					if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered())
					{
						selectionType = SelectionType::None;
					}
				}
				ImGui::End();
			}

			if (showInspector)
			{
				ImGui::SetNextWindowSize(ImVec2(320.0f, 500.0f), ImGuiCond_FirstUseEver);
				if (ImGui::Begin("Inspector", &showInspector))
				{
					if (selectionType == SelectionType::GameObject && selectedObjectIndex < objects.size())
					{
						const std::string label = (selectedObjectIndex < objectNames.size())
							? objectNames[selectedObjectIndex]
							: ("GameObject " + std::to_string(selectedObjectIndex));

						ImGui::Text("%s", label.c_str());
						ImGui::Separator();

						if (ImGui::CollapsingHeader("Transform", ImGuiTreeNodeFlags_DefaultOpen))
						{
							auto& transform = objects[selectedObjectIndex].GetTransform();

							ImGui::DragFloat3("Position", &transform.Translation.x, 0.1f);

							glm::vec3 rotationDeg = glm::degrees(transform.Rotation);
							if (ImGui::DragFloat3("Rotation", &rotationDeg.x, 1.0f))
							{
								transform.Rotation = glm::radians(rotationDeg);
							}

							ImGui::DragFloat3("Scale", &transform.Scale.x, 0.05f);

							if (ImGui::Button("Reset Transform"))
							{
								transform.Translation = { 0.0f, 0.0f, 0.0f };
								transform.Rotation = { 0.0f, 0.0f, 0.0f };
								transform.Scale = { 1.0f, 1.0f, 1.0f };
							}
						}
					}
					else if (selectionType == SelectionType::PointLight)
					{
						ImGui::Text("Point Light");
						ImGui::Separator();

						if (ImGui::CollapsingHeader("Light", ImGuiTreeNodeFlags_DefaultOpen))
						{
							ImGui::DragFloat3("Position", &engine.GlobalLightPos.x, 0.1f);
							ImGui::ColorEdit3("Color", &engine.GlobalLightColor.x);
							ImGui::DragFloat("Intensity", &engine.GlobalLightPos.w, 0.5f, 0.0f, 1000.0f);
							ImGui::DragFloat("Ambient", &engine.GlobalLightColor.w, 0.01f, 0.0f, 1.0f);
						}
					}
					else
					{
						ImGui::TextDisabled("Select an object in the Hierarchy to inspect.");
					}
				}
				ImGui::End();
			}

			glm::vec2 currentMousePos = Lithen::Input::GetMousePosition();
			bool lookButtonDown = Lithen::Input::IsMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT) ||
				Lithen::Input::IsMouseButtonPressed(GLFW_MOUSE_BUTTON_RIGHT);

			if (!lookButtonDown)
			{
				isDraggingCamera = false;
			}

			if (isDraggingCamera)
			{
				float xOffset = currentMousePos.x - lastMousePos.x;
				float yOffset = lastMousePos.y - currentMousePos.y;
				camera.ProcessMouseLook(xOffset, yOffset);
			}
			lastMousePos = currentMousePos;

			if ((isSceneFocused || isDraggingCamera) && !ImGui::GetIO().WantTextInput)
			{
				camera.OnUpdate(deltaTime);
			}

			engine.Render(camera);
		}

		engine.WaitIdle();
	}
	catch (const std::exception& e)
	{
		std::cerr << e.what() << std::endl;
		return EXIT_FAILURE;
	}

	return EXIT_SUCCESS;
}
