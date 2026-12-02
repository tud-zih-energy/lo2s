// SPDX-FileCopyrightText: 2026 (c) Technische Universität Dresden
//
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <lo2s/calling_context.hpp>
#include <lo2s/memory_map.hpp>
#include <lo2s/resolvers/manual_function_resolver.hpp>
#include <lo2s/types/process.hpp>
#include <lo2s/types/thread.hpp>

#include <map>
#include <mutex>
#include <optional>
#include <shared_mutex>

#include "otf2xx/definition/calling_context.hpp"
#include "otf2xx/definition/system_tree_node.hpp"

namespace lo2s::trace
{
class Trace;
class ThreadRegistry;

class ThreadHandle
{

public:
    ThreadHandle(Thread thread, std::optional<Process> process, std::optional<std::string> name,
                 std::optional<Process> parent, trace::Trace& t, ThreadRegistry& reg);

    ThreadHandle(const ThreadHandle&) = delete;
    ThreadHandle(ThreadHandle&&) = delete;
    ThreadHandle& operator=(const ThreadHandle&) = delete;
    ThreadHandle& operator=(ThreadHandle&&) = delete;

    ~ThreadHandle() = default;

    otf2::definition::system_tree_node& system_tree_node();
    otf2::definition::regions_group& regions_group();
    otf2::definition::comm& comm();
    otf2::definition::region& region();
    otf2::definition::calling_context& calling_context();
    otf2::definition::location_group& location_group();
    otf2::definition::comm_group& comm_group();

    otf2::definition::calling_context&
    for_gpu_kernel(uint64_t kernel_id, const otf2::definition::calling_context& parent);
    otf2::definition::calling_context& for_openmp(const CallingContext& context,
                                                  const otf2::definition::calling_context& parent);
    otf2::definition::calling_context& for_address(Address addr,
                                                   const otf2::definition::calling_context& parent);
    otf2::definition::calling_context& cctx_for_syscall(int64_t syscall_id);

    std::optional<Process> process()
    {
        return process_;
    }

    std::optional<Process> parent()
    {
        return parent_;
    }

    template <class T, class... Args>
    T& emplace_process_definition(Args... args);

    std::optional<ProcessFunctionMap>& get_function_resolver();

    void is_forked_from(Process parent);

    std::shared_ptr<ManualFunctionResolver>
    get_gpu_resolver(const std::map<Address, std::string>& functions);

    std::optional<std::shared_ptr<ManualFunctionResolver>> gpu_function_resolver()
    {
        if (gpu_function_resolver_ == nullptr)
        {
            return std::nullopt;
        }

        return gpu_function_resolver_;
    }

    std::string canonical_name() const;

    void update(std::optional<Process> process, std::optional<std::string> name,
                std::optional<Process> parent);

    bool is_process() const
    {
        // Err on the side of caution, if we don't know the process, assume it is one.
        if (!process_.has_value())
        {
            return true;
        }

        return process_->as_thread() == thread_;
    }

private:
    Thread thread_;

    Trace& t_;
    ThreadRegistry& reg_;

    std::optional<std::string> name_;
    std::optional<Process> process_;
    std::optional<Process> parent_;

    std::recursive_mutex m_;

    std::optional<ProcessFunctionMap> function_resolver_;
    std::shared_ptr<ManualFunctionResolver> gpu_function_resolver_ = nullptr;
};

class ThreadRegistry
{
public:
    explicit ThreadRegistry(Trace& t) : t_(t)
    {
        auto p = Process::idle();
        emplace(p.as_thread(), p, "<idle>");
    }

    ThreadHandle& emplace(Thread thread, std::optional<Process> process = std::nullopt,
                          std::optional<std::string> name = std::nullopt,
                          std::optional<Process> parent = std::nullopt);

    const std::map<Thread, ThreadHandle>& threads()
    {
        return threads_;
    }

    void finalize();

private:
    std::map<Thread, ThreadHandle> threads_;
    std::recursive_mutex m_;
    trace::Trace& t_;
};
} // namespace lo2s::trace
