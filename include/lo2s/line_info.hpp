// SPDX-FileCopyrightText: 2016 (c) Technische Universität Dresden
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <ostream>
#include <string>
#include <tuple>
#include <utility>

namespace lo2s
{
struct Region
{
    std::string function;
    std::string file;
    unsigned int begin_function;
    unsigned int end_function;

    friend bool operator<(const Region& lhs, const Region& rhs)
    {
        if (lhs.begin_function == rhs.begin_function)
        {
            if (lhs.file == rhs.file)
            {
                return lhs.function < rhs.function;
            }

            return lhs.file < rhs.file;
        }
        return lhs.begin_function < rhs.begin_function;
    }
};

struct SourceCodeLocation
{
    std::string file;
    unsigned int line;

    friend bool operator<(const SourceCodeLocation& lhs, const SourceCodeLocation& rhs)
    {
        if (lhs.line == rhs.line)
        {
            return lhs.file < rhs.file;
        }

        return lhs.line < rhs.line;
    }
};

struct LineInfo
{
private:
    static constexpr unsigned int UNKNOWN_LINE = 0;

    LineInfo(std::string file, std::string function, unsigned int line, unsigned int begin_function,
             unsigned int end_function, std::string dso)
    : file(std::move(file)), function(std::move(function)), line(line),
      begin_function(begin_function), end_function(end_function), dso(std::move(dso))
    {
    }

public:
    SourceCodeLocation to_source_code_location() const

    {
        return { file, line };
    }

    Region to_region() const
    {
        return { function, file, begin_function, end_function };
    }

    static LineInfo for_function(const char* file, const char* function, unsigned int line,
                                 unsigned int begin_function, unsigned int end_function,
                                 const std::string& dso)
    {
        return { (file != nullptr) ? file : std::string("<unknown file>"),
                 (function != nullptr) ? function : std::string("<unknown function>"),
                 line,
                 begin_function,
                 end_function,
                 std::filesystem::path(dso).filename().string() };
    }

    static LineInfo for_unknown_function()
    {
        return { "<unknown file>", "<unknown function>", UNKNOWN_LINE,
                 UNKNOWN_LINE,     UNKNOWN_LINE,         "<unknown binary>" };
    }

    static LineInfo for_unknown_function_in_dso(const std::string& dso)
    {
        return { "<unknown file>", "<unknown function>",
                 UNKNOWN_LINE,     UNKNOWN_LINE,
                 UNKNOWN_LINE,     std::filesystem::path(dso).filename().string() };
    }

    static LineInfo for_binary(const std::string& binary)
    {
        return { binary, binary, UNKNOWN_LINE, UNKNOWN_LINE, UNKNOWN_LINE, binary };
    }

    std::string file;
    std::string function;
    unsigned int line;
    unsigned int begin_function;
    unsigned int end_function;
    std::string dso;

    // For std::map
    bool operator<(const LineInfo& other) const
    {
        return std::tie(file, function, line, begin_function, dso) <
               std::tie(other.file, other.function, other.line, other.begin_function, dso);
    }

    bool operator==(const LineInfo& other) const
    {
        return std::tie(file, function, line, begin_function, end_function, dso) ==
               std::tie(other.file, other.function, line, other.begin_function, other.end_function,
                        dso);
    }
};

inline std::ostream& operator<<(std::ostream& os, const LineInfo& info)
{
    return os << "line " << info.line << " in " << info.function << "(" << info.begin_function
              << ":" << info.end_function << ") @ " << info.file << " in " << info.dso;
}

} // namespace lo2s
