#include <ugpch.h>
#include "OpenGLFramebuffer.h"

#include <glad/glad.h>

namespace Uge
{

	static const uint32_t m_maxFramebufferSize = 8192;

	namespace Utils
	{



		static GLenum TextureTarget(bool multisampled)
		{

			return multisampled ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;

		}


		static void CreateTextures(bool multisampled, uint32_t* outID, uint32_t count)
		{
			glCreateTextures(TextureTarget(multisampled), count, outID);
		}

		static void BindTexture(bool multisampled, uint32_t id)
		{

			glBindTexture(TextureTarget(multisampled), id);

		}

		static void AttachColorTexture(uint32_t id, int samples, GLenum internalFormat, GLenum format, GLenum type,
			uint32_t width, uint32_t height, uint32_t index)
		{

			bool multisampled = samples > 1;
			if (multisampled)
			{
				glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, samples, internalFormat, width, height, GL_FALSE);
			}
			else
			{
				glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, width, height, 0, format, type, nullptr);

				const bool integerTexture = format == GL_RED_INTEGER;
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, integerTexture ? GL_NEAREST : GL_LINEAR);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, integerTexture ? GL_NEAREST : GL_LINEAR);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

			}

			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + index, 
				TextureTarget(multisampled), id, 0);


		}

		static void AttachDepthTexture(uint32_t id, int samples, GLenum format, GLenum attachmentType,
			uint32_t width, uint32_t height)
		{
			bool multisampled = samples > 1;
			if (multisampled)
			{
				glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, samples, format, width, height, GL_FALSE);
			}
			else
			{
				glTexStorage2D(GL_TEXTURE_2D, 1, format, width, height);

				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

			}

			glFramebufferTexture2D(GL_FRAMEBUFFER, attachmentType,
				TextureTarget(multisampled), id, 0);

		}



		static bool IsDepthFormat(FramebufferTextureFormat format)
		{
			switch (format)
			{
				case FramebufferTextureFormat::Depth:
				{
					return true;
					break;
				}
		
			}

			return false;
		}

		static GLenum UgeFBTextureFormatToGL(FramebufferTextureFormat format)
		{
			
			switch (format)
			{
				case Uge::FramebufferTextureFormat::RGBA8:
					return GL_RGBA8;
				case Uge::FramebufferTextureFormat::RGBA16F:
					return GL_RGBA16F;
				case Uge::FramebufferTextureFormat::RED_INTEGER:
					return GL_RED_INTEGER;
			}

			UG_CORE_ASSERT(false);
			return 0;

		}

	}


	OpenGLFramebuffer::OpenGLFramebuffer(const FramebufferSpecification& spec)
		: m_specification(spec)
	{

		for (auto format : m_specification.Attachments.Attachments)
		{

			if (!Utils::IsDepthFormat(format.TextureFormat))
			{
				m_colorAttachmentSpecifications.emplace_back(format);
			}
			else
			{
				m_depthAttachmentSpecification = format;
			}

		}

		Invalidate();

	}

	OpenGLFramebuffer::~OpenGLFramebuffer()
	{
		glDeleteFramebuffers(1, &m_rendererID);
		glDeleteTextures((GLsizei)m_colorAttachments.size(), m_colorAttachments.data());
		glDeleteTextures(1, &m_depthAttachment);

		CancelPixelRequests();
		glDeleteBuffers(1, &m_pixelBuffer);

	}

	void OpenGLFramebuffer::Invalidate()
	{

		if (m_rendererID)
		{

			glDeleteFramebuffers(1, &m_rendererID);
			glDeleteTextures((GLsizei)m_colorAttachments.size(), m_colorAttachments.data());
			glDeleteTextures(1, &m_depthAttachment);

			m_colorAttachments.clear();
			m_depthAttachment = 0;

		}

		glCreateFramebuffers(1, &m_rendererID);
		glBindFramebuffer(GL_FRAMEBUFFER, m_rendererID);
		
		bool multisample = m_specification.Samples > 1;

		// Attachments
		if (m_colorAttachmentSpecifications.size())
		{
			m_colorAttachments.resize(m_colorAttachmentSpecifications.size());
			Utils::CreateTextures(multisample, m_colorAttachments.data(), (uint32_t)m_colorAttachments.size());

			for (uint32_t i = 0; i < m_colorAttachments.size(); i++)
			{

				Utils::BindTexture(multisample, m_colorAttachments[i]);
				switch (m_colorAttachmentSpecifications[i].TextureFormat)
				{
					case FramebufferTextureFormat::RGBA8:
					{
						Utils::AttachColorTexture(m_colorAttachments[i], m_specification.Samples, 
							GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, m_specification.Width, m_specification.Height, i);
						
						break;
					}
					case FramebufferTextureFormat::RGBA16F:
					{
						Utils::AttachColorTexture(m_colorAttachments[i], m_specification.Samples,
							GL_RGBA16F, GL_RGBA, GL_FLOAT, m_specification.Width, m_specification.Height, i);

						break;
					}
					case FramebufferTextureFormat::RED_INTEGER:
					{
						Utils::AttachColorTexture(m_colorAttachments[i], m_specification.Samples,
							GL_R32I, GL_RED_INTEGER, GL_INT, m_specification.Width, m_specification.Height, i);

						break;
					}
				}

			}
		}

		if (m_depthAttachmentSpecification.TextureFormat != FramebufferTextureFormat::None)
		{

			Utils::CreateTextures(multisample, &m_depthAttachment, 1);
			Utils::BindTexture(multisample, m_depthAttachment);

			switch (m_depthAttachmentSpecification.TextureFormat)
			{
				case FramebufferTextureFormat::DEPTH24STENCIL8:
				{
					Utils::AttachDepthTexture(m_depthAttachment, m_specification.Samples, 
						GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL_ATTACHMENT, 
						m_specification.Width, m_specification.Height);
					break;
				}
			}
		}

		if (m_colorAttachments.size() > 1)
		{

			UG_CORE_ASSERT(m_colorAttachments.size() <= 4);
			GLenum buffers[4] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT3 };
			glDrawBuffers((GLsizei)m_colorAttachments.size(), buffers);
		}
		else if (m_colorAttachments.empty())
		{
			// Depth only.
			glDrawBuffer(GL_NONE);
		}

		UG_CORE_ASSERT(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, 
			"Framebuffer is incomplete!");

		


		glBindFramebuffer(GL_FRAMEBUFFER, 0);

	}

	void OpenGLFramebuffer::Bind()
	{

		glBindFramebuffer(GL_FRAMEBUFFER, m_rendererID);
		glViewport(0, 0, m_specification.Width, m_specification.Height);
	}

	void OpenGLFramebuffer::Unbind()
	{

		glBindFramebuffer(GL_FRAMEBUFFER, 0);

	}

	void OpenGLFramebuffer::Resize(uint32_t width, uint32_t height)
	{

		if (width == 0 || height == 0 || width > m_maxFramebufferSize || height > m_maxFramebufferSize)
		{
			UG_CORE_WARN("Attempt to resize framebuffer to: Width: {0}, Height: {1}", width, height);
			return;
		}

		m_specification.Width = width;
		m_specification.Height = height;

		Invalidate();


	}

	void OpenGLFramebuffer::RequestPixel(uint32_t attachmentIndex, int x, int y)
	{

		UG_CORE_ASSERT(attachmentIndex < m_colorAttachments.size());

		// Dropping the oldest read instead could leave none that ever finishes.
		const uint32_t slot = m_nextPixelRead;
		if (m_pixelFences[slot])
		{
			return;
		}

		if (!m_pixelBuffer)
		{
			constexpr GLbitfield flags = GL_MAP_READ_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
			constexpr GLsizeiptr size = s_maxPixelReads * sizeof(int);

			glCreateBuffers(1, &m_pixelBuffer);
			glNamedBufferStorage(m_pixelBuffer, size, nullptr, flags);
			m_pixelValues = (const int*)glMapNamedBufferRange(m_pixelBuffer, 0, size, flags);
		}

		// With a pack buffer bound, glReadPixels queues a copy into it and returns at once.
		// The last argument is then an offset.
		glReadBuffer(GL_COLOR_ATTACHMENT0 + attachmentIndex);
		glBindBuffer(GL_PIXEL_PACK_BUFFER, m_pixelBuffer);
		glReadPixels(x, y, 1, 1, GL_RED_INTEGER, GL_INT, (void*)(slot * sizeof(int)));
		glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);

		m_pixelFences[slot] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
		m_nextPixelRead = (slot + 1) % s_maxPixelReads;

	}

	bool OpenGLFramebuffer::TryGetPixel(int& outValue)
	{

		// From the newest read to the oldest. Reads finish in order, so once one has, the
		// older ones have too.
		bool found = false;
		for (uint32_t i = 1; i <= s_maxPixelReads; i++)
		{
			const uint32_t slot = (m_nextPixelRead + s_maxPixelReads - i) % s_maxPixelReads;
			const GLsync fence = (GLsync)m_pixelFences[slot];
			if (!fence)
			{
				continue;
			}

			if (!found)
			{
				// A timeout of 0 only asks. The buffer swap at the end of each frame submits
				// the fence, so it needs no flush here.
				const GLenum status = glClientWaitSync(fence, 0, 0);
				if (status != GL_ALREADY_SIGNALED && status != GL_CONDITION_SATISFIED)
				{
					continue;
				}

				outValue = m_pixelValues[slot];
				found = true;
			}

			glDeleteSync(fence);
			m_pixelFences[slot] = nullptr;
		}

		return found;

	}

	void OpenGLFramebuffer::CancelPixelRequests()
	{

		// A copy that is still queued only writes to the buffer. A later request in the same
		// slot is queued after it, and has a fence of its own.
		for (void*& fence : m_pixelFences)
		{
			if (fence)
			{
				glDeleteSync((GLsync)fence);
				fence = nullptr;
			}
		}

	}

	void OpenGLFramebuffer::BindColorAttachment(uint32_t index, uint32_t slot) const
	{

		UG_CORE_ASSERT(index < m_colorAttachments.size());

		glBindTextureUnit(slot, m_colorAttachments[index]);

	}

	void OpenGLFramebuffer::ClearAttachment(uint32_t attachmentIndex, int value)
	{

		UG_CORE_ASSERT(attachmentIndex < m_colorAttachments.size());

		auto& spec = m_colorAttachmentSpecifications[attachmentIndex];

		glClearTexImage(m_colorAttachments[attachmentIndex], 0, 
			Utils::UgeFBTextureFormatToGL(spec.TextureFormat), GL_INT, &value);

	}

	

}
