// SPDX-FileCopyrightText: 2024 (c) Technische Universität Dresden
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <lo2s/address.hpp>
#include <lo2s/line_info.hpp>
#include <lo2s/util.hpp>

#include <memory>
#include <mutex>
#include <string>
#include <tuple>
#include <utility>

namespace lo2s
{
class FunctionResolver
{
public:
    FunctionResolver() = default;
    FunctionResolver(const FunctionResolver&) = delete;
    FunctionResolver& operator=(const FunctionResolver&) = delete;
    FunctionResolver& operator=(FunctionResolver&&) = delete;
    FunctionResolver(FunctionResolver&&) = default;
    virtual LineInfo lookup_line_info(Address addr [[maybe_unused]],
                                      uint64_t offset [[maybe_unused]] = 0) = 0;

    virtual std::string name() = 0;

    virtual ~FunctionResolver() = default;
};

class BinaryFunctionResolver : public FunctionResolver
{
public:
    static std::shared_ptr<BinaryFunctionResolver> cache(const std::string& name)
    {
        static std::map<std::string, std::shared_ptr<BinaryFunctionResolver>> resolvers;
        static std::mutex mutex_;

        const std::lock_guard g(mutex_);

        if (resolvers.count(name) == 1)
        {
            return resolvers.at(name);
        }

        return resolvers
            .emplace(std::piecewise_construct, std::forward_as_tuple(name),
                     std::forward_as_tuple(
                         std::make_shared<BinaryFunctionResolver>(BinaryFunctionResolver(name))))
            .first->second;
    }

    LineInfo lookup_line_info(Address addr [[maybe_unused]],
                              uint64_t offset [[maybe_unused]] = 0) override
    {
        return LineInfo::for_binary(name_);
    }

    std::string name() override
    {
        return name_;
    }

    ~BinaryFunctionResolver() override = default;
    BinaryFunctionResolver(const BinaryFunctionResolver&) = delete;
    BinaryFunctionResolver& operator=(const BinaryFunctionResolver&) = delete;
    BinaryFunctionResolver& operator=(BinaryFunctionResolver&&) = delete;
    BinaryFunctionResolver(BinaryFunctionResolver&&) = default;

private:
    explicit BinaryFunctionResolver(std::string name) : name_(std::move(name))
    {
    }
    std::string name_;
};
} // namespace lo2s
