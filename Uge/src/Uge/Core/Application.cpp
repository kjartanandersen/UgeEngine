#include "ugpch.h"
#include "Application.h"


#include "Uge/Core/Log.h"
#include "Uge/Renderer/Renderer.h"
#include "Uge/Physics/Physics.h"
#include "Uge/Scripting/ScriptEngine.h"
#include "Uge/Project/Project.h"

#include "Uge/Core/Input.h"
#include "Uge/Core/KeyCodes.h"

#include "Uge/Utils/PlatformUtils.h"

namespace Uge
{
	
	Application* Application::s_instance = nullptr;

	Application::Application(const ApplicationSpecification& spec)
		: m_specification(spec)
	{
		UG_PROFILE_FUNCTION();
		UG_CORE_ASSERT(!s_instance, "Application Already Exists!");

		s_instance = this;

		if (!m_specification.WorkingDirectory.empty())
		{
			std::filesystem::current_path(m_specification.WorkingDirectory);
		}

		m_window = Window::Create(WindowProps(m_specification.Name));
		m_window->SetEventCallback(UG_BIND_EVENT_FN(Application::OnEvent));

		m_window->SetVSync(true);

		Renderer::Init();
		Physics::Init();

		m_ImGuiLayer = new ImGuiLayer();
		PushOverlay(m_ImGuiLayer);


	}

	Application::~Application()
	{

		UG_PROFILE_FUNCTION();

		// Layers go first, while the subsystems they use still exist.
		m_layerStack.Clear();

		ScriptEngine::Shutdown();

		// Unloads every asset while the GL context still exists.
		Project::Unload();

		Physics::Shutdown();

		// Needs the GL context, which lasts until m_window is destroyed.
		Renderer::Shutdown();

	}

	void Application::Run()
	{
		UG_PROFILE_FUNCTION();

		// The first frame is timed from here; the clock started when the window was created.
		m_lastFrameTime = Time::GetTime();

		while (m_running)
		{
			UG_PROFILE_SCOPE("RunLoop");

			// Subtracted in double, so the frame time keeps its precision however long the
			// application has run.
			const double time = Time::GetTime();
			Timestep timestep = (float)(time - m_lastFrameTime);
			m_lastFrameTime = time;

			// Ends the previous frame's profiling and records its duration.
			FrameProfiler::BeginFrame(timestep.GetMilliseconds());

			m_mainThreadQueue.Execute();

			if (!m_minimized)
			{
				
				UG_PROFILE_SCOPE("LayerStack OnUpdate");
				for (auto layer : m_layerStack)
				{
					layer->OnUpdate(timestep);

				}

			}
			m_ImGuiLayer->Begin();
			{
				UG_PROFILE_SCOPE("LayerStack OnImGuiRender");

				for (auto layer : m_layerStack)
				{
					layer->OnImGuiRender();

				}

			}

			m_ImGuiLayer->End();
			

			m_window->OnUpdate();

		}
	}

	void Application::OnEvent(Event& e)
	{
		UG_PROFILE_FUNCTION();

		EventDispatcher dispatcher(e);

		dispatcher.Dispatch<WindowCloseEvent>(UG_BIND_EVENT_FN(Application::OnWindowClose));
		dispatcher.Dispatch<WindowResizeEvent>(UG_BIND_EVENT_FN(Application::OnWindowResize));

		for ( auto it = m_layerStack.end(); it != m_layerStack.begin(); )
		{

			if (e.m_handled)
				break;

			(*--it)->OnEvent(e);


		}


	}

	void Application::SubmitToMainThreadQueue(std::function<void()> func)
	{
		m_mainThreadQueue.Submit(std::move(func));
	}

	bool Application::OnWindowClose(WindowCloseEvent& /*e*/)
	{
		
		m_running = false;



		return true;

	}

	bool Application::OnWindowResize(WindowResizeEvent& e)
	{
		UG_PROFILE_FUNCTION();


		if (e.GetWidth() == 0 || e.GetHeight() == 0)
		{
			m_minimized = true;
			return false;

		}

		m_minimized = false;
		Renderer::OnWindowResize(e.GetWidth(), e.GetHeight());
		return false;
	}

	void Application::PushLayer(Layer* layer)
	{
		UG_PROFILE_FUNCTION();

		m_layerStack.PushLayer(layer);
		layer->OnAttach();


	}

	void Application::PushOverlay(Layer* overlay)
	{
		UG_PROFILE_FUNCTION();

		m_layerStack.PushOverlay(overlay);
		overlay->OnAttach();


	}

}

