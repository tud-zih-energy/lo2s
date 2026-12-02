// SPDX-FileCopyrightText: 2026 (c) Technische Universität Dresden
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <lo2s/address.hpp>
#include <lo2s/function_resolver.hpp>
#include <lo2s/line_info.hpp>
#include <lo2s/util.hpp>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>

extern "C"
{
#include <elfutils/libdwfl.h>
}

namespace lo2s
{
class DwarfFunctionResolver : public FunctionResolver
{
public:
    DwarfFunctionResolver(const DwarfFunctionResolver&) = delete;
    DwarfFunctionResolver& operator=(const DwarfFunctionResolver&) = delete;

    DwarfFunctionResolver(DwarfFunctionResolver&& other) noexcept
    : cache_(std::move(other.cache_)), cb_(std::move(other.cb_)), dwfl_(other.dwfl_),
      mod_(other.mod_), name_(std::move(other.name_))
    {
        other.dwfl_ = nullptr;
        other.mod_ = nullptr;
    }

    DwarfFunctionResolver& operator=(DwarfFunctionResolver&& other) noexcept
    {
        cache_ = std::move(other.cache_);
        cb_ = std::move(other.cb_);
        dwfl_ = other.dwfl_;
        mod_ = other.mod_;

        other.dwfl_ = nullptr;
        other.mod_ = nullptr;

        return *this;
    }

    static std::optional<std::shared_ptr<FunctionResolver>> cache(const std::string& name)
    {
        static std::unordered_map<std::string, std::shared_ptr<DwarfFunctionResolver>> resolvers;
        static std::mutex mutex_;

        const std::lock_guard<std::mutex> guard(mutex_);

        if (resolvers.count(name) == 1)
        {
            return resolvers.at(name);
        }

        auto dr = DwarfFunctionResolver::create(name);

        if (dr.has_value())
        {
            return resolvers
                .emplace(std::piecewise_construct, std::forward_as_tuple(name),
                         std::forward_as_tuple(
                             std::make_shared<DwarfFunctionResolver>(std::move(dr.value()))))
                .first->second;
        }

        return std::nullopt;
    }

    ~DwarfFunctionResolver() override;

    LineInfo lookup_line_info(Address addr, uint64_t offset) override;

    std::string name() override
    {
        return name_;
    }

private:
    static std::optional<DwarfFunctionResolver> create(const std::string& name) noexcept;
    DwarfFunctionResolver() = default;

    enum class CachedType
    {
        DWARF,
        SYMBOL,
    };

    struct FunctionCache
    {
        LineInfo to_lineinfo(Address addr) const
        {
            switch (type)
            {
            case CachedType::DWARF:
            {
                int lineno = 0;
                auto* line = dwarf_getsrc_die(cudie, addr.value());
                dwarf_lineno(line, &lineno);
                return LineInfo::for_function(srcname, functionname, lineno, begin_function,
                                              end_function, modulename);
            }
            case CachedType::SYMBOL:
            {
                return LineInfo::for_function(modulename, functionname, 1, 1, 1, modulename);
            }
            }
            return LineInfo::for_unknown_function();
        }

        CachedType type;
        // Name of the source file (e.g. "foo.cpp")
        const char* srcname;
        // Name of the moduel (e.g. "foo.so")
        const char* modulename;
        Dwarf_Die* cudie;
        // Name of the function
        const char* functionname;
        // start and end line of the function, or one if this
        // could not be read.
        int begin_function;
        int end_function;
    };

    std::map<Range, FunctionCache> cache_;
    std::unique_ptr<Dwfl_Callbacks> cb_;

    Dwfl* dwfl_ = nullptr;
    Dwfl_Module* mod_ = nullptr;
    std::string name_;
};
} // namespace lo2s
