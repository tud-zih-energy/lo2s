// SPDX-FileCopyrightText: 2026 (c) Technische Universität Dresden
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <lo2s/address.hpp>
#include <lo2s/function_resolver.hpp>
#include <lo2s/line_info.hpp>

#include <map>
#include <string>

namespace lo2s
{
class ManualFunctionResolver : public FunctionResolver
{
public:
    ManualFunctionResolver(std::string name, const std::map<Address, std::string>& functions)
    : name_(std::move(name)), functions_(functions)
    {
    }

    LineInfo lookup_line_info(Address address, uint64_t offset [[maybe_unused]] = 0) override
    {
        if (functions_.count(address))
        {
            return LineInfo::for_function("", functions_.at(address).c_str(), 1, 1, 1, name_);
        }

        return LineInfo::for_unknown_function();
    }

    std::string name() override
    {
        return name_;
    }

protected:
    std::string name_;
    std::map<Address, std::string> functions_;
};

} // namespace lo2s
