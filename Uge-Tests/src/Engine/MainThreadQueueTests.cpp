/**
 * @file MainThreadQueueTests.cpp
 * @brief Tests for Uge::MainThreadQueue.
 */

#include <ugpch.h>

#include "Uge/Core/MainThreadQueue.h"

#include <gtest/gtest.h>

#include <chrono>
#include <future>
#include <thread>
#include <vector>

TEST(MainThreadQueueTest, RunsEachFunctionOnceInTheOrderSubmitted)
{
	Uge::MainThreadQueue queue;
	std::vector<int> calls;

	queue.Submit([&] { calls.push_back(1); });
	queue.Submit([&] { calls.push_back(2); });
	queue.Submit([&] { calls.push_back(3); });

	queue.Execute();
	EXPECT_EQ(calls, (std::vector<int>{ 1, 2, 3 }));

	queue.Execute();
	EXPECT_EQ(calls, (std::vector<int>{ 1, 2, 3 }));
}

TEST(MainThreadQueueTest, WorkSubmittedByQueuedWorkRunsOnTheNextExecute)
{
	Uge::MainThreadQueue queue;
	std::vector<int> calls;

	queue.Submit([&]
	{
		calls.push_back(1);
		queue.Submit([&] { calls.push_back(2); });
	});

	queue.Execute();
	EXPECT_EQ(calls, (std::vector<int>{ 1 }));

	queue.Execute();
	EXPECT_EQ(calls, (std::vector<int>{ 1, 2 }));
}

TEST(MainThreadQueueTest, SubmittingFromAnotherThreadDoesNotWaitForRunningWork)
{
	Uge::MainThreadQueue queue;

	std::promise<void> submitted;
	std::future<void> submittedFuture = submitted.get_future();
	std::thread worker;
	bool submitReturnedWhileWorkRan = false;

	// The queued function waits for the worker's Submit to return. If Submit waited for the
	// function instead, the wait would time out.
	queue.Submit([&]
	{
		worker = std::thread([&]
		{
			queue.Submit([] {});
			submitted.set_value();
		});
		submitReturnedWhileWorkRan = submittedFuture.wait_for(std::chrono::seconds(5)) == std::future_status::ready;
	});

	queue.Execute();
	worker.join();

	EXPECT_TRUE(submitReturnedWhileWorkRan);
}
