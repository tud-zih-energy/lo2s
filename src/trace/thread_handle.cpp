// SPDX-FileCopyrightText: 2026 (c) Technische Universität Dresden
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include <lo2s/trace/thread_handle.hpp>

#include <lo2s/log.hpp>
#include <lo2s/memory_map.hpp>
#include <lo2s/trace/trace.hpp>
#include <lo2s/types/process.hpp>
#include <lo2s/types/thread.hpp>

#include <otf2xx/definition/calling_context.hpp>

#include <memory>
#include <mutex>
#include <string>

#include <cstdint>

#include <fmt/format.h>

namespace lo2s::trace
{

ThreadHandle::ThreadHandle(Thread thread, std::optional<Process> new_process,
                           std::optional<std::string> new_name, std::optional<Process> new_parent,
                           trace::Trace& t, ThreadRegistry& reg)
: thread_(thread), t_(t), reg_(reg), name_(std::move(new_name)), process_(new_process),
  parent_(new_parent)
{
    if (parent_.has_value())
    {
        reg_.emplace(parent_->as_thread(), parent_);
    }

    if (is_process())
    {
        function_resolver_ = std::make_optional(ProcessFunctionMap(thread_.as_process()));
    }
}

void ThreadHandle::update(std::optional<Process> new_process, std::optional<std::string> new_name,
                          std::optional<Process> new_parent)
{
    if (new_name.has_value())
    {
        name_ = new_name.value();
    }

    if (new_parent.has_value())
    {
        parent_ = new_parent.value();
    }

    if (new_process.has_value())
    {
        process_ = new_process.value();
    }
}

/* This is called from a serial context */
otf2::definition::calling_context&
ThreadHandle::for_gpu_kernel(uint64_t kernel_id, const otf2::definition::calling_context& parent)
{
    LineInfo line_info = LineInfo::for_unknown_function();

    auto gpu_res = gpu_function_resolver();
    if (gpu_res.has_value())
    {
        line_info = gpu_res.value()->lookup_line_info(Address{ kernel_id });
    }

    auto& new_cctx = t_.registry().create<otf2::definition::calling_context>(
        t_.intern_region(line_info), t_.intern_scl(line_info), parent);

    return new_cctx;
}

/* This is called from a serial context */
otf2::definition::calling_context&
ThreadHandle::for_openmp(const CallingContext& context,
                         const otf2::definition::calling_context& parent)
{
    LineInfo line_info = LineInfo::for_unknown_function();

    ompt::OMPTCctx cctx = context.to_omp_cctx();
    const auto addr = Address(cctx.addr);

    auto& fr = get_function_resolver();
    if (fr.has_value())
    {
        const auto it = fr->find(addr);

        if (it != fr->end())
        {
            line_info = it->second->lookup_line_info(addr, it->first.range.start.value());
        }
    }

    if (line_info == LineInfo::for_unknown_function() && process_.has_value() &&
        reg_.emplace(process_->as_thread()).name_.has_value())
    {
        line_info.dso = reg_.emplace(process_.value().as_thread()).name_.value();
    }

    std::string omp_name;
    switch (cctx.type)
    {
    case ompt::OMPType::PARALLEL:
        omp_name = fmt::format("ompt::parallel({})", cctx.num_threads);
        break;
    case ompt::OMPType::MASTER:
        omp_name = "ompt::master";
        break;
    case ompt::OMPType::SYNC:
        omp_name = "ompt::sync";
        break;
    case ompt::OMPType::LOOP:
        omp_name = "ompt::loop";
        break;
    case ompt::OMPType::WORKSHARE:
        omp_name = "ompt::workshare";
        break;
    case ompt::OMPType::OTHER:
        omp_name = "ompt::other";
        break;
    }

    if (line_info == LineInfo::for_unknown_function())
    {
        line_info.function = omp_name;
    }
    else
    {
        line_info.function = fmt::format("{} {}", omp_name, line_info.function);
    }

    auto& new_cctx = t_.registry().create<otf2::definition::calling_context>(
        t_.intern_region(line_info), t_.intern_scl(line_info), parent);

    return new_cctx;
}

otf2::definition::calling_context&
ThreadHandle::for_address(Address addr, const otf2::definition::calling_context& parent)
{
    Log::trace() << "Resolving: " << addr << " in " << thread_;

    LineInfo line_info = LineInfo::for_unknown_function();

    if (get_function_resolver().has_value())
    {
        auto& fr = get_function_resolver().value();
        const auto it = fr.find(addr);
        if (it != fr.end() && it->second != nullptr)
        {
            Log::trace() << "Resolving " << addr << " in object: ";
            Log::trace() << it->first.to_string() << " " << it->second->name()
                         << "PID: " << thread_.as_int() << " (" << canonical_name() << ")";
            line_info = it->second->lookup_line_info(
                addr, (it->first.range.start.value() - it->first.pgoff.value()));
        }
        else
        {
            Log::trace() << "No object found for: " << addr << " in " << thread_.as_int() << " ("
                         << canonical_name() << ")";
        }
    }

    auto& new_cctx = t_.registry().create<otf2::definition::calling_context>(
        t_.intern_region(line_info), t_.intern_scl(line_info), parent);

    t_.registry().create<otf2::definition::calling_context_property>(
        new_cctx, t_.to_otf2_string("ip"),
        otf2::attribute_value(t_.to_otf2_string(std::to_string(addr.value()))));

    return new_cctx;
}

otf2::definition::system_tree_node& ThreadHandle::system_tree_node()
{
    const std::lock_guard g(m_);

    if (is_process())
    {
        const auto& par_node = !parent_.has_value() ?
                                   t_.system_tree_root_node() :
                                   reg_.emplace(parent_.value().as_thread()).system_tree_node();

        const auto& iname = t_.to_otf2_string(canonical_name());
        return t_.registry().emplace<otf2::definition::system_tree_node>(
            ByThread(thread_), iname, t_.to_otf2_string("process"), par_node);
    }
    // Checked by is_process
    assert(process_.has_value());
    return reg_.emplace(process_->as_thread(), process_).system_tree_node();
}

otf2::definition::location_group& ThreadHandle::location_group()
{
    const std::lock_guard lock(m_);

    if (is_process())
    {
        const auto& iname = t_.to_otf2_string(canonical_name());
        return t_.registry().emplace<otf2::definition::location_group>(
            ByThread(thread_), iname,
            otf2::definition::location_group::location_group_type::process, system_tree_node());
    }

    // Checked by is_process
    assert(process_.has_value());
    return reg_.emplace(process_->as_thread(), process_).location_group();
}

otf2::definition::comm& ThreadHandle::comm()
{
    const std::lock_guard lock(m_);

    if (is_process())
    {
        const auto& iname = t_.to_otf2_string(canonical_name());
        return t_.registry().emplace<otf2::definition::comm>(
            ByThread(thread_), iname, comm_group(), otf2::definition::comm::comm_flag_type::none);
    }

    // Checked by is_process
    assert(process_.has_value());
    return reg_.emplace(process_->as_thread(), process_).comm();
}

otf2::definition::regions_group& ThreadHandle::regions_group()
{
    const std::lock_guard lock(m_);

    if (is_process())
    {
        const auto& iname = t_.to_otf2_string(canonical_name());
        return t_.registry().emplace<otf2::definition::regions_group>(
            ByThread(thread_), iname, otf2::common::paradigm_type::user,
            otf2::common::group_flag_type::none);
    }

    // Checked by is_process
    assert(process_.has_value());
    return reg_.emplace(process_->as_thread(), process_).regions_group();
}

otf2::definition::comm_group& ThreadHandle::comm_group()
{
    const std::lock_guard lock(m_);

    if (is_process())
    {
        const auto& iname = t_.to_otf2_string(canonical_name());
        return t_.registry().emplace<otf2::definition::comm_group>(
            ByThread(thread_), iname, otf2::common::paradigm_type::pthread,
            otf2::common::group_flag_type::none);
    }

    // Checked by is_process
    // NOLINTBEGIN(bugprone-unchecked-optional-access)
    return reg_.emplace(process_->as_thread(), process_).comm_group();
    // NOLINTEND(bugprone-unchecked-optional-access)
}

/* Thread centric definnitions */
otf2::definition::calling_context& ThreadHandle::calling_context()
{
    const std::lock_guard lock(m_);
    return t_.registry().emplace<otf2::definition::calling_context>(
        ByThread(thread_), region(), otf2::definition::source_code_location());
}

otf2::definition::region& ThreadHandle::region()
{
    const std::lock_guard lock(m_);
    if (t_.registry().has<otf2::definition::region>(ByThread(thread_)))
    {
        return t_.registry().get<otf2::definition::region>(ByThread(thread_));
    }

    const auto& iname = t_.to_otf2_string(canonical_name());
    auto& thread_region = t_.registry().emplace<otf2::definition::region>(
        ByThread(thread_), iname, iname, iname, otf2::common::role_type::function,
        otf2::common::paradigm_type::user, otf2::common::flags_type::none, iname, 0, 0);

    if (is_kernel_thread(thread_))
    {
        t_.kernel_regions_group().add_member(thread_region);
    }

    return thread_region;
}

void ThreadHandle::is_forked_from(Process parent)
{
    const std::lock_guard lock(m_);
    parent_ = parent;
    function_resolver_ = reg_.emplace(parent.as_thread()).get_function_resolver();
}

std::optional<ProcessFunctionMap>& ThreadHandle::get_function_resolver()
{
    const std::lock_guard g(m_);
    if (is_process())
    {
        return function_resolver_;
    }

    return reg_.emplace(process_->as_thread(), process_).get_function_resolver();
}

std::shared_ptr<ManualFunctionResolver>
ThreadHandle::get_gpu_resolver(const std::map<Address, std::string>& functions)
{
    const std::lock_guard g(m_);
    if (gpu_function_resolver_ == nullptr)
    {
        gpu_function_resolver_ = std::make_shared<ManualFunctionResolver>("gpu kernels", functions);
    }

    return gpu_function_resolver_;
}

std::string ThreadHandle::canonical_name() const
{
    if (is_process())
    {
        std::string name = name_.has_value() ? name_.value() : "<unknown process>";
        return name;
    }

    std::string name = "<unknown_thread>";
    if (name_.has_value())
    {
        name = name_.value();
    }
    else if (process_.has_value() &&
             reg_.emplace(process_->as_thread(), process_).name_.has_value())
    {
        name = reg_.emplace(process_->as_thread(), process_).name_.value();
    }

    return fmt::format("{} ({})", name, thread_.as_int());
}

ThreadHandle& ThreadRegistry::emplace(Thread thread, std::optional<Process> process,
                                      std::optional<std::string> name,
                                      std::optional<Process> parent)
{
    const std::lock_guard g(m_);
    if (threads_.count(thread) == 1)
    {
        threads_.at(thread).update(process, name, parent);
    }
    else
    {
        threads_.emplace(std::piecewise_construct, std::forward_as_tuple(thread),
                         std::forward_as_tuple(thread, process, name, parent, t_, *this));
    }

    return threads_.at(thread);
}

/* Called after measurement ends but before calling contexts are written out. */
/* Called from a serial context */
void ThreadRegistry::finalize()
{
    for (auto& t : threads_)
    {
        /* Create the correct region_groups */
        t.second.regions_group().add_member(t.second.region());

        const auto& iname = t_.to_otf2_string(t.second.canonical_name());
        if (t.second.is_process())
        {
            // Only update the name if it is set
            t.second.system_tree_node().name(iname);
            t.second.location_group().name(iname);
            t.second.comm_group().name(iname);
            t.second.comm().name(iname);

            t.second.regions_group().name(iname);
            auto parent = t.second.parent();
            if (parent.has_value())
            {
                t.second.system_tree_node().parent(
                    emplace(parent->as_thread(), parent).system_tree_node());
            }
        }
        auto& thread_region = t.second.region();
        thread_region.name(iname);
        thread_region.canonical_name(iname);
        thread_region.source_file(iname);
        thread_region.description(iname);

        if (t_.registry().has<otf2::definition::location>(
                BySampleWriter(std::make_pair<trace::SampleKind, std::variant<Cpu, Thread>>(
                    SampleKind::SAMPLE, t.first))))
        {
            t_.registry()
                .get<otf2::definition::location>(
                    BySampleWriter(std::make_pair<trace::SampleKind, std::variant<Cpu, Thread>>(
                        SampleKind::SAMPLE, t.first)))
                .name(iname);
        }

        // For every thread, emplace a MAPS calling_context_property, which is a
        // record of /proc/$PID/maps.
        // This allows software to later resolve the ips written in the trace.
        // Such as the assembler resolving in contrib.
        const auto& cctx = t.second.calling_context();
        auto process = t.second.process();
        if (process.has_value() &&
            emplace(process->as_thread(), process).get_function_resolver().has_value())
        {
            t_.registry().create<otf2::definition::calling_context_property>(
                cctx, t_.to_otf2_string("MAPS"),
                otf2::attribute_value(t_.to_otf2_string(emplace(process->as_thread(), process)
                                                            .get_function_resolver()
                                                            .value()
                                                            .to_string())));
        }
    }
}

} // namespace lo2s::trace
