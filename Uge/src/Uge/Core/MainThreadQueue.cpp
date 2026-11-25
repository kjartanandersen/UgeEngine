#include <ugpch.h>
#include "MainThreadQueue.h"

namespace Uge
{

	void MainThreadQueue::Submit(std::function<void()> func)
	{
		std::scoped_lock lock(m_mutex);
		m_queue.emplace_back(std::move(func));
	}

	void MainThreadQueue::Execute()
	{
		// Taken out under the lock and run after it is released: a function that submits
		// would otherwise lock the mutex a second time on this thread.
		std::vector<std::function<void()>> queue;
		{
			std::scoped_lock lock(m_mutex);
			queue.swap(m_queue);
		}

		for (auto& func : queue)
		{
			func();
		}
	}

}
