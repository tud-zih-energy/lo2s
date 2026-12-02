// SPDX-FileCopyrightText: 2016 (c) Technische Universität Dresden
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <lo2s/monitor/process_monitor.hpp>

#include <lo2s/config.hpp>
#include <lo2s/log.hpp>
#include <lo2s/monitor/process_monitor_main.hpp>
#include <lo2s/types/process.hpp>
#include <lo2s/types/thread.hpp>
#include <lo2s/util.hpp>

#include <exception>
#include <optional>
#include <tuple>
#include <utility>

#include <cassert>

namespace lo2s::monitor
{

ProcessMonitor::ProcessMonitor()
{
#ifdef HAVE_BPF
    if (config().perf.posix_io.enabled)
    {
        posix_monitor_ = std::make_unique<PosixMonitor>(trace_);
        posix_monitor_->start();
    }
#endif
    trace_.emplace_monitoring_thread(gettid(), "ProcessMonitor", "ProcessMonitor");

    process_monitor_main(trace_, *this);
}

void ProcessMonitor::insert_process(std::optional<Process> parent, Process child,
                                    std::optional<std::string> proc_name, bool spawn)
{
    auto& h = trace_.thread_registry().emplace(child.as_thread(), child, proc_name, parent);
    insert_thread(child, child.as_thread(), proc_name, spawn);

    if (parent.has_value())
    {
        h.is_forked_from(parent.value());
    }
}

void ProcessMonitor::insert_thread(std::optional<Process> parent [[maybe_unused]], Thread child,
                                   std::optional<std::string> name, bool spawn)
{
#ifdef HAVE_BPF
    if (posix_monitor_)
    {
        posix_monitor_->insert_thread(child);
    }
#endif
    trace_.thread_registry().emplace(child, parent, name);

    if (config().perf.sampling.enabled ||
        !perf::EventComposer::instance().has_group_counters_for(child) ||
        !perf::EventComposer::instance().has_userspace_counters_for(child))
    {
        try
        {
            const auto inserted =
                threads_.emplace(std::piecewise_construct, std::forward_as_tuple(child),
                                 std::forward_as_tuple(child, trace_, spawn));
            assert(inserted.second);
            // actually start thread
            inserted.first->second.start();
        }
        catch (const std::exception& e)
        {
            Log::warn() << "Could not start measurement for " << child << ": " << e.what();
        }
    }

}

void ProcessMonitor::update_process_name(Process process, const std::string& name)
{
    trace_.thread_registry().emplace(process.as_thread(), process, name);
}

void ProcessMonitor::exit_thread(Thread thread)
{
#ifdef HAVE_BPF
    if (posix_monitor_)
    {
        posix_monitor_->exit_thread(thread);
    }
#endif
    if (threads_.count(thread) != 0)
    {
        threads_.at(thread).stop();
    }
    threads_.erase(thread);
}

ProcessMonitor::~ProcessMonitor()
{
    for (auto& thread : threads_)
    {
        thread.second.stop();
    }
#ifdef HAVE_BPF
    if (posix_monitor_)
    {
        posix_monitor_->stop();
    }
#endif
}
} // namespace lo2s::monitor
