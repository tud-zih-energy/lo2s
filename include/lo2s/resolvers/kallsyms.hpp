// SPDX-FileCopyrightText: 2026 (c) Technische Universität Dresden
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <lo2s/address.hpp>
#include <lo2s/function_resolver.hpp>
#include <lo2s/line_info.hpp>

#include <map>
#include <memory>

#include <cstdint>

namespace lo2s
{
class Kallsyms : public FunctionResolver
{
public:
    Kallsyms();

    static std::shared_ptr<Kallsyms> cache()
    {
        const static std::shared_ptr<Kallsyms> k = std::make_shared<Kallsyms>();
        return k;
    }

    Address start() const
    {
        return start_;
    }

    LineInfo lookup_line_info(Address addr, uint64_t offset [[maybe_unused]] = 0) override
    {
        const auto it = kallsyms_.find(Range{ addr });
        if (it != kallsyms_.end())
        {
            return LineInfo::for_function("[kernel]", it->second.c_str(), 1, 1, 1, "[kernel]");
        }
        return LineInfo::for_binary("[kernel]");
    }

    std::string name() override
    {
        return name_;
    }

private:
    std::string name_;
    std::map<Range, std::string> kallsyms_;
    Address start_ = Address::max();
};
} // namespace lo2s
