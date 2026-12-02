// SPDX-FileCopyrightText: 2016 (c) Technische Universität Dresden
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <lo2s/address.hpp>
#include <lo2s/dwarf_resolve.hpp>
#include <lo2s/function_resolver.hpp>
#include <lo2s/log.hpp>
#include <lo2s/resolvers/kallsyms.hpp>
#include <lo2s/resolvers/perf_map.hpp>
#include <lo2s/types/process.hpp>

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <tuple>
#include <utility>

#include <cassert>
#include <cstdint>

#include <fmt/format.h>

namespace lo2s
{

// Mapping of memory ranges to "class T" objects
//
// Used for recording various information for the different executable files mapped into a program
template <class T>
class MemoryMap
{
public:
    MemoryMap() = default;

    MemoryMap(const MemoryMap&) = default;
    MemoryMap& operator=(const MemoryMap&) = default;
    MemoryMap(const MemoryMap&&) = delete;
    MemoryMap& operator=(const MemoryMap&&) = delete;

    ~MemoryMap() = default;

    void emplace(Mapping new_mapping, const std::string& filename)
    {
        if (known_non_executable(filename))
        {
            return;
        }

        auto dr = DwarfFunctionResolver::cache(filename);

        if (dr.has_value())
        {
            emplace(new_mapping, dr.value());
        }
        else
        {
            emplace(new_mapping, BinaryFunctionResolver::cache(filename));
        }
    }
    void emplace(Mapping new_mapping, std::shared_ptr<T> to_emplace)
    {
        if (to_emplace == nullptr)
        {
            throw std::runtime_error("Can not be null!");
        }
        /*
         * Mappings should not overlap in the final data structure.
         * However, a `new_mapping` can overlap with existing mappings in three ways:
         *  1. One or multiple existing mapping(s) is/are completely inside the new mapping
         *  2. The new mapping is completely inside an existing mapping
         *  2. There new mapping overlaps partially with existing mappings.
         */

        /*
         * 1. Check for existing mappings that are inside the new mapping
         *
         * If they exist, delete them
         */
        for (auto it = map_.begin(); it != map_.end();)
        {
            if (it->first.in(new_mapping))
            {
                Log::debug() << fmt::format("{}", it->first.range) << " in "
                             << fmt::format("{}", new_mapping.range) << "deleting!";

                it = map_.erase(it);
            }
            else
            {
                it++;
            }
        }

        /* 2. Check if the new_mapping is completely in an existing mapping
         *
         */
        const auto inside_it = std::find_if(map_.begin(), map_.end(), [&new_mapping](auto& elem) {
            return new_mapping.in(elem.first);
        });

        if (inside_it != map_.end())
        {
            // If this is the case:
            Log::debug() << fmt::format("{}", new_mapping.range) << " completely in "
                         << fmt::format("{}", inside_it->first.range) << ", splitting!";

            // 1. Save the value of the existing mapping
            const Mapping existing_mapping = inside_it->first;
            std::shared_ptr<T> content = inside_it->second;

            // 2. Delete existing mapping
            map_.erase(inside_it);

            // 3. emplace [existing.start, new_mapping.start] -> existing value
            const Mapping first_old_mapping(existing_mapping.range.start, new_mapping.range.start,
                                            existing_mapping.pgoff);
            [[maybe_unused]] auto r = map_.emplace(first_old_mapping, content);
            assert(r.second);

            //  4. emplace [new_mapping.start, new_mapping.end] -> new value
            r = map_.emplace(new_mapping, to_emplace);
            assert(r.second);

            //  5. emplace [new_mapping.end, existing_mapping.end] -> existing value
            const Mapping second_old_mapping(new_mapping.range.end, existing_mapping.range.end,
                                             existing_mapping.pgoff);
            r = map_.emplace(second_old_mapping, content);
            assert(r.second);

            return;
        }

        // 4. Check for partial overlaps, truncating the beginning/ending of existing mappings
        // 4.1 Partial overlaps at the start of the new mapping
        const auto start_entry = map_.find(Mapping(new_mapping.range.start));
        if (start_entry != map_.end())
        {
            Mapping existing_mapping = start_entry->first;
            std::shared_ptr<T> content = start_entry->second;

            map_.erase(start_entry);

            Log::debug() << "moving map entry end from " << existing_mapping.range.end << " to "
                         << new_mapping.range.start;

            existing_mapping.range.end = existing_mapping.range.start;

            [[maybe_unused]] const auto r = map_.emplace(existing_mapping, content);
            assert(r.second);
        }

        // 4.2 Partial overlaps at the end of the mapping
        const auto end_entry = map_.find(Mapping(new_mapping.range.end));
        if (end_entry != map_.end())
        {
            Mapping existing_mapping = end_entry->first;
            std::shared_ptr<T> content = end_entry->second;

            map_.erase(end_entry);

            Log::debug() << "moving map entry start from " << existing_mapping.range.start << " to "
                         << new_mapping.range.end;
            existing_mapping.range.start = new_mapping.range.end;

            [[maybe_unused]] const auto r = map_.emplace(existing_mapping, content);
            assert(r.second);
        }

        map_.emplace(std::piecewise_construct, std::forward_as_tuple(new_mapping),
                     std::forward_as_tuple(to_emplace));
    }

    typename std::map<Mapping, std::shared_ptr<T>>::iterator find(const Address& addr)
    {
        return map_.find(Mapping(addr));
    }

    typename std::map<Mapping, std::shared_ptr<T>>::const_iterator find(const Address& addr) const
    {
        return map_.find(Mapping(addr));
    }

    bool has(const Address& addr) const
    {
        return map_.count(Mapping(addr)) != 0;
    }

    typename std::map<Mapping, std::shared_ptr<T>>::iterator end()
    {
        return map_.end();
    }

    typename std::map<Mapping, std::shared_ptr<T>>::const_iterator end() const
    {
        return map_.end();
    }

    std::string to_string() const
    {
        std::string res;
        for (const auto& map : map_)
        {
            // If your tool depends on the exact number of digits for any of these numbers: sorry,
            // not sorry.
            res += fmt::format("{} 00:00 0 {}\n", map.first.to_string(), map.second->name());
        }

        return res;
    }

protected:
    std::map<Mapping, std::shared_ptr<T>> map_;
};

// Specialization of MemoryMap for FunctionResolvers.
// This takes care of emplacing the Kallsyms resolver for kernel symbols
class ProcessFunctionMap : public MemoryMap<FunctionResolver>
{
public:
    explicit ProcessFunctionMap(Process process)
    {
        const auto kall = Kallsyms::cache();
        emplace(Mapping(Kallsyms::cache()->start(), Address::max(), Address(0)), kall);
        const auto perf_map = PerfMap::cache(process);

        if (perf_map->has_perf_map())
        {
            emplace(perf_map->mapping(), perf_map);
        }
    }

    void print()
    {
        for (const auto& res : map_)
        {
            Log::trace() << res.first.to_string() << " " << res.second->name();
        }
    }
};

} // namespace lo2s
