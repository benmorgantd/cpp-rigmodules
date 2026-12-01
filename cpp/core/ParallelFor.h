#pragma once

// Maya-free core: no Maya headers in this file.
// A parallel loop over an index range, for work where each index is independent of the others (a vertex's solve, one
// pose's evaluation). Header-only: it is a template over the per-thread state and the step.

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <thread>
#include <vector>

namespace ParallelFor
{
	// Runs step(i, state) for every i in [0, count), on up to the machine's hardware threads. Threads take chunkSize indices at a
	// time from a shared counter, so uneven steps balance themselves. makeState() is called once per thread, and each thread
	// passes its own state to every step it runs, so scratch buffers are allocated once per thread, never per index. step must
	// only write to memory that no other index writes (its own index's slot, or its state). Returns when every index is done.
	// With one thread's worth of work it runs on the calling thread and starts no thread.
	template <typename MakeState, typename Step>
	void run(std::size_t count, std::size_t chunkSize, MakeState&& makeState, Step&& step)
	{
		if (count == 0)
		{
			return;
		}
		chunkSize = std::max<std::size_t>(chunkSize, 1);
		const unsigned int hardwareThreads = std::thread::hardware_concurrency();
		const std::size_t maxWorkers = hardwareThreads > 0 ? static_cast<std::size_t>(hardwareThreads) : 1;
		const std::size_t neededWorkers = (count + chunkSize - 1) / chunkSize;
		const std::size_t workerCount = std::min(maxWorkers, neededWorkers);
		if (workerCount <= 1)
		{
			auto state = makeState();
			for (std::size_t i = 0; i < count; ++i)
			{
				step(i, state);
			}
			return;
		}

		std::atomic<std::size_t> next{ 0 };
		auto runWorker = [&]()
		{
			auto state = makeState();
			while (true)
			{
				const std::size_t begin = next.fetch_add(chunkSize, std::memory_order_relaxed);
				if (begin >= count)
				{
					break;
				}
				const std::size_t end = std::min(begin + chunkSize, count);
				for (std::size_t i = begin; i < end; ++i)
				{
					step(i, state);
				}
			}
		};

		std::vector<std::thread> workers;
		workers.reserve(workerCount - 1);
		for (std::size_t w = 1; w < workerCount; ++w)
		{
			workers.emplace_back(runWorker);
		}
		runWorker();
		for (std::thread& worker : workers)
		{
			worker.join();
		}
	}
}
