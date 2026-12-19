/**
 * @file OpenGLFramebuffer.h
 * @brief OpenGL implementation of Uge::Framebuffer.
 * @ingroup group_platform
 */

#pragma once

#include "Uge/Renderer/Framebuffer.h"

namespace Uge
{
	/**
	 * @brief An OpenGL framebuffer with colour and depth attachments.
	 * @ingroup group_platform
	 */
	class OpenGLFramebuffer : public Framebuffer
	{
	public:
		/**
		 * @brief Creates the framebuffer and its attachments.
		 * @param spec The settings.
		 */
		OpenGLFramebuffer(const FramebufferSpecification& spec);
		/** @brief Deletes the framebuffer and its attachments. */
		virtual ~OpenGLFramebuffer();

		virtual const FramebufferSpecification& GetSpecification() const override { return m_specification; };

		/**
		 * @brief Recreates the framebuffer and its attachments, losing their contents.
		 */
		void Invalidate();

		virtual void Bind() override;
		virtual void Unbind() override;

		virtual void Resize(uint32_t width, uint32_t height) override;

		virtual void RequestPixel(uint32_t attachmentIndex, int x, int y) override;
		virtual bool TryGetPixel(int& outValue) override;
		virtual void CancelPixelRequests() override;

		virtual void ClearAttachment(uint32_t attachmentIndex, int value) override;


		virtual uint32_t GetColorAttachment(uint32_t index = 0) const override
		{
			UG_CORE_ASSERT(index < m_colorAttachments.size());
			return m_colorAttachments[index];
		};

		virtual void BindColorAttachment(uint32_t index, uint32_t slot) const override;

	private:
		uint32_t m_rendererID = 0;
		FramebufferSpecification m_specification;

		std::vector<FramebufferTextureSpecification> m_colorAttachmentSpecifications;
		FramebufferTextureSpecification m_depthAttachmentSpecification = FramebufferTextureFormat::None;

		std::vector<uint32_t> m_colorAttachments;
		uint32_t m_depthAttachment = 0;

		/// Pixel reads in progress at once. Drivers let the CPU get a few frames ahead of the GPU.
		static constexpr uint32_t s_maxPixelReads = 3;

		uint32_t m_pixelBuffer = 0; ///< One `int` per read. Created by the first request.
		const int* m_pixelValues = nullptr; ///< m_pixelBuffer, mapped for as long as it exists.
		void* m_pixelFences[s_maxPixelReads] = {}; ///< A `GLsync` per read in progress, null for a free slot.
		uint32_t m_nextPixelRead = 0; ///< The next request's slot, which holds the oldest read if none is free.


	};




}