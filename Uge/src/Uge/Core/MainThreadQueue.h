/**
 * @file MainThreadQueue.h
 * @brief Work that other threads hand to the main thread.
 * @ingroup group_core
 */

#pragma once

#include <functional>
#include <mutex>
#include <vector>

namespace Uge
{

	/**
	 * @brief A queue of functions that any thread can add to and one thread runs.
	 * @ingroup group_core
	 *
	 * Uge::Application owns one and runs it at the start of each frame. Execute() takes the
	 * queued functions out under the lock and calls them after releasing it, so a function
	 * can submit more work, and another thread can submit while a function runs.
	 */
	class MainThreadQueue
	{
	public:
		/**
		 * @brief Adds a function to the queue.
		 * @param func Work to run once, on the next call to Execute().
		 *
		 * Thread-safe.
		 */
		void Submit(std::function<void()> func);

		/**
		 * @brief Calls every queued function, in the order they were submitted.
		 *
		 * A function submitted while this runs, including by one of the functions, waits for
		 * the next call.
		 */
		void Execute();

	private:
		std::mutex m_mutex;
		std::vector<std::function<void()>> m_queue;
	};

}
