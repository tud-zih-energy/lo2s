// SPDX-FileCopyrightText: 2016 (c) Technische Universität Dresden
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <lo2s/address.hpp>
#include <lo2s/line_info.hpp>
#include <lo2s/perf/bio/block_device.hpp>
#include <lo2s/perf/counter/counter_collection.hpp>
#include <lo2s/perf/event_attr.hpp>
#include <lo2s/thread_fd_instance.hpp>
#include <lo2s/types/core.hpp>
#include <lo2s/types/cpu.hpp>
#include <lo2s/types/package.hpp>

#include <otf2xx/definition/calling_context.hpp>
#include <otf2xx/definition/comm.hpp>
#include <otf2xx/definition/io_handle.hpp>
#include <otf2xx/definition/io_regular_file.hpp>
#include <otf2xx/definition/location.hpp>
#include <otf2xx/definition/location_group.hpp>
#include <otf2xx/definition/metric_class.hpp>
#include <otf2xx/definition/metric_member.hpp>
#include <otf2xx/definition/region.hpp>
#include <otf2xx/definition/source_code_location.hpp>
#include <otf2xx/definition/string.hpp>
#include <otf2xx/definition/system_tree_node.hpp>
#include <otf2xx/registry.hpp>

#include <string>

#include <cstdint>

namespace lo2s::trace
{

enum class SampleKind
{
    OPENMP,
    GPU,
    SAMPLE,
    SYSCALL,
};
template <typename KeyType, typename tag>
struct SimpleKeyType
{
    using key_type = KeyType;
    key_type key;

    explicit SimpleKeyType(key_type key) : key(std::move(key))
    {
    }
};

// Can i haz strong typedef
struct ByCoreTag
{
};

using ByCore = SimpleKeyType<Core, ByCoreTag>;

struct ByPackageTag
{
};

using ByPackage = SimpleKeyType<Package, ByPackageTag>;

struct ByCpuTag
{
};

using ByCpu = SimpleKeyType<Cpu, ByCpuTag>;

struct ByThreadTag
{
};

using ByThread = SimpleKeyType<Thread, ByThreadTag>;

struct ByProcessTag
{
};

using ByProcess = SimpleKeyType<Process, ByProcessTag>;

struct ByBlockDeviceTag
{
};

using ByBlockDevice = SimpleKeyType<BlockDevice, ByBlockDeviceTag>;

struct ByStringTag
{
};

using ByString = SimpleKeyType<std::string, ByStringTag>;

struct BySyscallTag
{
};

using BySyscall = SimpleKeyType<int64_t, BySyscallTag>;

struct ByAddressTag
{
};

using ByAddress = SimpleKeyType<Address, ByAddressTag>;

struct BySyscallWriterTag
{
};

using BySyscallWriter = SimpleKeyType<std::variant<Cpu, Thread>, BySyscallWriterTag>;

struct BySampleWriterTag
{
};

using BySampleWriter =
    SimpleKeyType<std::pair<SampleKind, std::variant<Cpu, Thread>>, BySampleWriterTag>;

struct ByPosixIoWriterTag
{
};

using ByPosixIoWriter = SimpleKeyType<Thread, ByPosixIoWriterTag>;

struct ByMetricWriterTag
{
};

using ByMetricWriter = SimpleKeyType<std::variant<Cpu, Thread>, ByMetricWriterTag>;

struct ByRegionTag
{
};

using ByRegion = SimpleKeyType<Region, ByRegionTag>;

struct BySourceCodeLocationTag
{
};

using BySourceCodeLocation = SimpleKeyType<SourceCodeLocation, BySourceCodeLocationTag>;

struct BySamplingEventName
{
};

using BySamplingEvent = SimpleKeyType<perf::EventAttr, BySamplingEventName>;

struct ByCounterCollectionTag
{
};

using ByCounterCollection = SimpleKeyType<perf::counter::CounterCollection, ByCounterCollectionTag>;

struct ByThreadFdInstanceTag
{
};

using ByThreadFdInstance = SimpleKeyType<ThreadFdInstance, ByThreadFdInstanceTag>;

template <typename Definition>
struct Holder
{
    using type = typename otf2::get_default_holder<Definition>::type;
};

template <>
struct Holder<otf2::definition::system_tree_node>
{
    using type = otf2::lookup_definition_holder<otf2::definition::system_tree_node, ByCore,
                                                ByThread, ByBlockDevice, ByCpu, ByPackage>;
};

template <>
struct Holder<otf2::definition::regions_group>
{
    using type = otf2::lookup_definition_holder<otf2::definition::regions_group, ByThread, ByString,
                                                ByProcess>;
};

template <>
struct Holder<otf2::definition::metric_class>
{
    using type = otf2::lookup_definition_holder<otf2::definition::metric_class, ByString,
                                                ByCounterCollection>;
};

template <>
struct Holder<otf2::definition::metric_member>
{
    using type =
        otf2::lookup_definition_holder<otf2::definition::metric_member, ByString, BySamplingEvent>;
};

template <>
struct Holder<otf2::definition::io_handle>
{
    using type = otf2::lookup_definition_holder<otf2::definition::io_handle, ByThreadFdInstance,
                                                ByBlockDevice>;
};

template <>
struct Holder<otf2::definition::io_regular_file>
{
    using type =
        otf2::lookup_definition_holder<otf2::definition::io_regular_file, ByString, ByBlockDevice>;
};

template <>
struct Holder<otf2::definition::string>
{
    using type = otf2::lookup_definition_holder<otf2::definition::string, ByString>;
};

template <>
struct Holder<otf2::definition::location_group>
{
    using type = otf2::lookup_definition_holder<otf2::definition::location_group, ByProcess,
                                                ByThread, ByCpu, ByBlockDevice>;
};

template <>
struct Holder<otf2::definition::location>
{
    using type =
        otf2::lookup_definition_holder<otf2::definition::location, BySyscallWriter, BySampleWriter,
                                       ByMetricWriter, ByPosixIoWriter, ByBlockDevice>;
};

template <>
struct Holder<otf2::definition::region>
{
    using type =
        otf2::lookup_definition_holder<otf2::definition::region, ByThread, ByRegion, BySyscall>;
};

template <>
struct Holder<otf2::definition::calling_context>
{
    using type = otf2::lookup_definition_holder<otf2::definition::calling_context, ByThread,
                                                BySourceCodeLocation, BySyscall>;
};

template <>
struct Holder<otf2::definition::source_code_location>
{
    using type = otf2::lookup_definition_holder<otf2::definition::source_code_location,
                                                BySourceCodeLocation, BySyscall>;
};

template <>
struct Holder<otf2::definition::comm>
{
    using type = otf2::lookup_definition_holder<otf2::definition::comm, ByThread,
                                                ByThreadFdInstance, ByBlockDevice>;
};

template <>
struct Holder<otf2::definition::comm_group>
{
    using type = otf2::lookup_definition_holder<otf2::definition::comm_group, ByThread>;
};
} // namespace lo2s::trace
