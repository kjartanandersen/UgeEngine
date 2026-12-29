#include "ugpch.h"
#include "WindowsWindow.h"

#include "backends/imgui_impl_glfw.h"

#include "Uge/Events/ApplicationEvent.h"
#include "Uge/Events/MouseEvent.h"
#include "Uge/Events/KeyEvent.h"
#include "Platform/OpenGL/OpenGLContext.h"
#include "Uge/Utils/PlatformUtils.h"


namespace Uge
{
	extern "C" {
		_declspec(dllexport) DWORD NvOptimusEnablement = 1;
		_declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
	}

	static bool s_glfwInitialized = false;

	static void GLFWErrorCallback(int error , const char* description)
	{

		UG_CORE_ERROR("GLFW Error ({0}): {1}", error, description);

	}

	/** @brief @p what, followed by GLFW's description of the last error on this thread if there is one. */
	static std::string WithGLFWError(const std::string& what)
	{
		const char* description = nullptr;
		glfwGetError(&description);
		return description ? what + "\n\nGLFW: " + description : what;
	}

	Scope<Window> Window::Create(const WindowProps& props)
	{

		return CreateScope<WindowsWindow>(props);

	}

	WindowsWindow::WindowsWindow(const WindowProps& props)
	{

		UG_PROFILE_FUNCTION();
		Init(props);

	}

	WindowsWindow::~WindowsWindow() 
	{ 
		UG_PROFILE_FUNCTION();

		Shutdown();
	}

	void WindowsWindow::Init(const WindowProps& props)
	{
		UG_PROFILE_FUNCTION();
		m_data.m_title = props.m_title;
		m_data.m_width = props.m_width;
		m_data.m_height = props.m_height;


		UG_CORE_INFO("Creating Window {0} (Width: {1}, Height: {2})", 
					  props.m_title, props.m_width, props.m_height);


		if (!s_glfwInitialized)
		{

			// TODO: call glfwTerminate at shutdown.
			{
				UG_PROFILE_SCOPE("glfwInit - WindowsWindow::Init");

				// Set before glfwInit, so its errors are logged too.
				glfwSetErrorCallback(GLFWErrorCallback);

				if (!glfwInit())
				{
					ExitWithError(WithGLFWError("Could not start GLFW, which Uge uses for its window."));
				}
			}
			s_glfwInitialized = true;

		}

		// The renderer uses OpenGL 4.5 functions such as direct state access. Without these
		// hints the driver picks the version, and on an older one GLAD leaves those functions
		// null. With them, glfwCreateWindow fails on a driver that can't give a 4.5 context.
		// The core profile leaves out the fixed-function API, which Uge doesn't use.
		glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
		glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
		glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

#ifdef UG_DEBUG
		// OpenGLContext::Init installs the debug callback in a debug context.
		glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
#endif

		{
			UG_PROFILE_SCOPE("glfwCreateWindow - WindowsWindow::Init");
			m_window = glfwCreateWindow((int)props.m_width, (int)props.m_height,
				m_data.m_title.c_str(), nullptr, nullptr);
		}

		if (!m_window)
		{
			ExitWithError(WithGLFWError("Could not create a window with an OpenGL 4.5 context. "
				"Uge needs a graphics card and driver that support OpenGL 4.5; updating the "
				"graphics driver may help."));
		}

		m_context = CreateScope<OpenGLContext>(m_window);
		m_context->Init();

		

		glfwSetWindowUserPointer(m_window, &m_data);
		SetVSync(true);


		// Set GLFW Callbacks
		glfwSetWindowSizeCallback(m_window, [](GLFWwindow* window, int width, int height)
		{
				
				WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
				data.m_width = width;
				data.m_height = height;

				WindowResizeEvent event(width, height);
				data.m_eventCallback(event);


		});

		glfwSetWindowCloseCallback(m_window, [](GLFWwindow* window) 
		{

				WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
				WindowCloseEvent event;

				data.m_eventCallback(event);

		});

		glfwSetKeyCallback(m_window, [](GLFWwindow* window, int key, int scancode, int action, int /*mods*/) {

			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);

			ImGuiIO& io = ImGui::GetIO();

			io.AddKeyEvent(ImGuiMod_Ctrl, (glfwGetKey(window, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS) || (glfwGetKey(window, GLFW_KEY_RIGHT_CONTROL) == GLFW_PRESS));
			io.AddKeyEvent(ImGuiMod_Shift, (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS) || (glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS));
			io.AddKeyEvent(ImGuiMod_Alt, (glfwGetKey(window, GLFW_KEY_LEFT_ALT) == GLFW_PRESS) || (glfwGetKey(window, GLFW_KEY_RIGHT_ALT) == GLFW_PRESS));
			io.AddKeyEvent(ImGuiMod_Super, (glfwGetKey(window, GLFW_KEY_LEFT_SUPER) == GLFW_PRESS) || (glfwGetKey(window, GLFW_KEY_RIGHT_SUPER) == GLFW_PRESS));

			switch (action)
			{

				case GLFW_PRESS:

				{

					KeyPressedEvent event(key, scancode, 0);
					data.m_eventCallback(event);

					break;
				}



				case GLFW_RELEASE:
				{
					KeyReleasedEvent event(key, scancode);
					data.m_eventCallback(event);

					break;
				}

				case GLFW_REPEAT:
				{
					KeyPressedEvent event(key, scancode, 1);
					data.m_eventCallback(event);

					break;
				}


				default:
					break;
			}

			

		});
		
		glfwSetCharCallback(m_window, [](GLFWwindow* window, unsigned int codepoint)
		{

				WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);

				KeyTypedEvent event(codepoint);
				data.m_eventCallback(event);




		});

		glfwSetMouseButtonCallback(m_window, [](GLFWwindow* window, int button, int action, int /*mods*/)
		{

				WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);


				switch (action)
				{

					case GLFW_PRESS:
					{

						MouseButtonPressedEvent event(button);
						data.m_eventCallback(event);

						break;

					}
					case GLFW_RELEASE:
					{

						MouseButtonReleasedEvent event(button);
						data.m_eventCallback(event);
						break;

					}

					default:
						break;
				}



		});

		glfwSetScrollCallback(m_window, [](GLFWwindow* window, double xoffset, double yoffset)
		{

				WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);

				MouseScrolledEvent event((float)xoffset, (float)yoffset);

				data.m_eventCallback(event);



		});

		glfwSetCursorPosCallback(m_window, [](GLFWwindow* window, double xpos, double ypos)
		{
				WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);

				MouseMovedEvent event((float) xpos, (float) ypos);

				data.m_eventCallback(event);


		});


	}

	void WindowsWindow::Shutdown()
	{
		UG_PROFILE_FUNCTION();

		glfwDestroyWindow(m_window);


	}

	void WindowsWindow::OnUpdate()
	{
		UG_PROFILE_FUNCTION();

		glfwPollEvents();
		m_context->SwapBuffers();

	}

	void WindowsWindow::SetVSync(bool enabled)
	{

		UG_PROFILE_FUNCTION();

		if (enabled)
		{

			glfwSwapInterval(1);

		}
		else
		{

			glfwSwapInterval(0);

		}

		m_data.m_vSync = enabled;


	}

	bool WindowsWindow::IsVSync() const
	{
		return m_data.m_vSync;
	}


}