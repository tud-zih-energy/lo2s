// SPDX-FileCopyrightText: 2026 (c) Technische Universität Dresden
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include <lo2s/trace/handle.hpp>

#include <lo2s/log.hpp>
#include <lo2s/topology.hpp>
#include <lo2s/trace/reg_keys.hpp>
#include <lo2s/trace/trace.hpp>
#include <lo2s/types/core.hpp>
#include <lo2s/types/cpu.hpp>
#include <lo2s/types/package.hpp>
#include <lo2s/types/process.hpp>
#include <lo2s/types/thread.hpp>

#include <otf2xx/common.hpp>
#include <otf2xx/definition/region.hpp>
#include <otf2xx/definition/system_tree_node.hpp>
#include <otf2xx/definition/system_tree_node_domain.hpp>

#include <mutex>
#include <shared_mutex>
#include <string>

#include <fmt/format.h>

namespace lo2s::trace
{

CpuHandle::CpuHandle(Cpu cpu, trace::Trace& t)
: cpu_(cpu), core_(Core::invalid()), package_(Package::invalid()), t_(t),
  m_(LockMap<Cpu>::instance().get(cpu))
{
    if (t_.registry().has<otf2::definition::system_tree_node>(ByCpu(cpu_)))
    {
        return;
    }

    const auto& topo = Topology::instance();
    core_ = topo.core_of(cpu);
    package_ = topo.package_of(cpu);

    auto core_hd = t_.core_handle(core_);

    const std::unique_lock lock(m_);
    Log::debug() << "Registering cpu " << cpu.as_int() << "@" << package_.as_int() << ":"
                 << core_.core_as_int();

    const auto& name = t_.to_otf2_string(fmt::format("{}", cpu.as_int()));
    const auto& cpu_node = t_.registry().create<otf2::definition::system_tree_node>(
        ByCpu(cpu), name, t_.to_otf2_string("cpu"), core_hd.system_tree_node());
    t_.registry().create<otf2::definition::system_tree_node_domain>(
        cpu_node, otf2::common::system_tree_node_domain::pu);

    // We need to a different name for the location_group than the system tree node,
    // because a system_tree_node gets attached its class_name in Vampir.
    const auto& lg_name = t.to_otf2_string(fmt::format("{}", cpu));
    t_.registry().create<otf2::definition::location_group>(
        ByCpu(cpu_), lg_name, otf2::definition::location_group::location_group_type::process,
        cpu_node);
}

PackageHandle::PackageHandle(Package pkg, Trace& t)
: pkg_(pkg), t_(t), m_(LockMap<Package>::instance().get(pkg))
{
    if (t_.registry().has<otf2::definition::system_tree_node>(ByPackage(pkg_)))
    {
        return;
    }

    const std::unique_lock lock(m_);

    const otf2::definition::system_tree_node& package_node =
        t_.registry().emplace<otf2::definition::system_tree_node>(
            ByPackage(pkg_), t_.to_otf2_string(std::to_string(pkg_.as_int())),
            t_.to_otf2_string("package"), t_.system_tree_root_node());

    t_.registry().create<otf2::definition::system_tree_node_domain>(
        package_node, otf2::common::system_tree_node_domain::socket);
}

CoreHandle::CoreHandle(Core core, Trace& t)
: core_(core), package_(Package(core_.package_as_int())), t_(t),
  m_(LockMap<Core>::instance().get(core))
{
    if (t_.registry().has<otf2::definition::system_tree_node>(ByCore(core)))
    {
        return;
    }

    const auto package = Package(core_.package_as_int());
    auto package_hd = t_.package_handle(package);

    const std::unique_lock lock(LockMap<Core>::instance().get(core));

    const otf2::definition::system_tree_node& core_node =
        t_.registry().emplace<otf2::definition::system_tree_node>(
            ByCore(core),
            t_.to_otf2_string(fmt::format("{}:{}", package.as_int(), core.core_as_int())),
            t_.to_otf2_string("core"), package_hd.system_tree_node());

    t_.registry().create<otf2::definition::system_tree_node_domain>(
        core_node, otf2::common::system_tree_node_domain::core);
}

otf2::definition::system_tree_node& CoreHandle::system_tree_node()
{
    const std::shared_lock lock(m_);
    return t_.registry().get<otf2::definition::system_tree_node>(ByCore(core_));
}

otf2::definition::system_tree_node& CpuHandle::system_tree_node()
{
    const std::shared_lock lock(m_);
    return t_.registry().get<otf2::definition::system_tree_node>(ByCpu(cpu_));
}

otf2::definition::location_group& CpuHandle::location_group()
{
    const std::shared_lock lock(m_);
    return t_.registry().get<otf2::definition::location_group>(ByCpu(cpu_));
}

otf2::definition::system_tree_node& PackageHandle::system_tree_node()
{
    const std::shared_lock lock(m_);
    return t_.registry().get<otf2::definition::system_tree_node>(ByPackage(pkg_));
}
} // namespace lo2s::trace
