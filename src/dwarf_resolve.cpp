// SPDX-FileCopyrightText: 2025 (c) Technische Universität Dresden
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <lo2s/dwarf_resolve.hpp>

#include <lo2s/address.hpp>
#include <lo2s/config.hpp>
#include <lo2s/config/dwarf_config.hpp>
#include <lo2s/function_resolver.hpp>
#include <lo2s/indicator.hpp>
#include <lo2s/line_info.hpp>
#include <lo2s/log.hpp>

#include <nitro/log/severity.hpp>

#include <memory>
#include <optional>
#include <string>

#include <climits>
#include <cstdint>

#include <elfutils/libdw.h>
#include <elfutils/libdwfl.h>
#include <gelf.h>
#include <unistd.h>

#ifdef HAVE_DEBUGINFOD
extern "C"
{
#include <elfutils/debuginfod.h>
}
#endif

namespace lo2s
{
namespace
{
struct getfuncs_arg
{
    Dwarf_Addr addr;
    Dwarf_Die* cudie;
    const char* name;
    int lowest_line;
    int highest_line;
    std::set<Range> ranges;
};

/*
 * libelf provides a dwarf_getfuncs() function, which calls a callback for every
 * function type Dwarf Debugging Information Entry (DIE) found in a Compilation Unit (CU)
 * DIE.
 *
 * Our implementation of that callback simply checks if the address we are looking up is found in
 * that function DIE, if yes, recording the name of the function DIE and aborting the search.
 */
int find_containing_func_for_addr(Dwarf_Die* d, void* arg)
{
    auto* args = reinterpret_cast<struct getfuncs_arg*>(arg);
    args->name = nullptr;

    if (dwarf_haspc(d, args->addr))
    {

        int lowest_line = INT_MAX;
        int highest_line = INT_MIN;

        std::set<Range> ranges;

        /* We found the correct function for the PC.
         * We want to coalesce all occurences of a function into one, so find out the PC range of
         * that function.
         *
         * Note that the PC range can (and will be in practice) non-contiguous for optimization
         * reasons.
         *
         * dwarf_ranges gives us all of the ranges
         */
        ptrdiff_t offset = 0;
        Dwarf_Addr basep = 0;
        Dwarf_Addr endp = 0;
        Dwarf_Addr startp = 0;

        while ((offset = dwarf_ranges(d, offset, &basep, &startp, &endp)) > 0)
        {
            ranges.emplace(Address(startp), Address(endp));
        }
        /*
         * We want our OTF2 regions to display the correct line range for a function.
         *
         * 1. Get the list of all defined source lines of the compile unit (CU) DIE.
         * Lines are associated with CU, so getting lines for a function directly does not
         * work.
         */
        size_t size = 0;
        if (dwfl_getsrclines(args->cudie, &size) == 0)
        {
            for (size_t i = 0; i < size; i++)
            {
                auto* dline = dwfl_onesrcline(args->cudie, i);
                int line = 0;
                int col = 0;
                Dwarf_Addr addr = 0;
                dwfl_lineinfo(dline, &addr, &line, &col, nullptr, nullptr);

                /*
                 * For every line in the DWARF information, check if it is in the range of
                 * PCs for that function. If it is and its line number is smaller than the
                 * currently known lowest line of the function or highest line of the
                 * function, update it.
                 *
                 * Is this correct? Most certainly not. I don't think that DWARF per-se
                 * guarantees any kind of continuity or what not.
                 *
                 * But if provides acceptable results, in that in tests it matches the
                 * actual lines of the function.
                 *
                 * Also in practice lines seem to be always ordered smallest PC (and line)
                 * to highest PC and line, but I do not want to tempt fate for a miniscule
                 * optimization.
                 */
                for (const auto& range : ranges)
                {
                    if (Range(Address(addr)).in(range))
                    {
                        lowest_line = std::min(line, lowest_line);
                        highest_line = std::max(line, highest_line);
                    }
                }
            }
        }

        if (ranges.empty() || ranges.count(Range(Address(args->addr))) == 0)
        {
            ranges.emplace(Address(args->addr));
        }

        args->lowest_line = lowest_line == INT_MAX ? 1 : lowest_line;
        args->highest_line = highest_line < lowest_line ? lowest_line : highest_line;
        args->ranges = std::move(ranges);
        args->name = dwarf_diename(d);

        return DWARF_CB_ABORT;
    }

    return DWARF_CB_OK;
}

std::unique_ptr<Indicator> bar;

/*
 * Debuginfod reports the progress of the currently downloading debug information to this function.
 * Use this info to display a nice progress bar if stderr is a tty
 */
#ifdef HAVE_DEBUGINFOD
int progress_fn([[maybe_unused]] debuginfod_client* c, long a, long b) // NOLINT
{
    if (b != 0 && logging::get_min_severity_level() <= nitro::log::severity_level::info)
    {
        bar->submit_status(a, b);
    }
    return 0;
}
#endif

/*
 * Function which is called when libdwfl needs to lookup the associated debug information file for
 * an object file. In our case, this is simply a wrapper around the standard
 * dwfl_standard_find_debuginfo function, which records some additional information to be used in th
 * progress_fn() callback.
 */
int standard_find_debuginfo_wrapper(Dwfl_Module* mod, void** userdata, const char* modname,
                                    Dwarf_Addr base, const char* file_name,
                                    const char* debuglink_file, GElf_Word debuglink_crc,
                                    char** debuginfo_file_name)
{
    if (logging::get_min_severity_level() <= nitro::log::severity_level::info &&
        isatty(STDERR_FILENO))
    {
        bar = std::make_unique<Indicator>();

        Log::info() << "Looking up debuginfo for: " << file_name;
    }

    int const res =
        dwfl_standard_find_debuginfo(mod, userdata, modname, base, file_name, debuglink_file,
                                     debuglink_crc, debuginfo_file_name);

    return res;
}

/*
 * If DWARF support is completely disabled, use this cb for debug information lookup. This always
 * reports that no DWARF file could be found.
 */
int dwfl_dummy_find_debuginfo(Dwfl_Module* /*unused*/, void** /*unused*/, const char* /*unused*/,
                              GElf_Addr /*unused*/, const char* /*unused*/, const char* /*unused*/,
                              GElf_Word /*unused*/, char** /*unused*/)
{
    return -1;
}
} // namespace

/*
 * Non-throw constructor
 */
std::optional<DwarfFunctionResolver> DwarfFunctionResolver::create(const std::string& name) noexcept
{
    DwarfFunctionResolver dr;

    dr.cb_ = std::make_unique<Dwfl_Callbacks>();
    if (config().dwarf.usage == DwarfUsage::NONE)
    {
        dr.cb_->find_debuginfo = dwfl_dummy_find_debuginfo;
    }
    else
    {
        dr.cb_->find_debuginfo = standard_find_debuginfo_wrapper;
    }

    dr.cb_->debuginfo_path = nullptr;
    dr.cb_->find_elf = dwfl_linux_proc_find_elf;
    dr.cb_->section_address = dwfl_offline_section_address;

    dr.dwfl_ = dwfl_begin(dr.cb_.get());

    if (dr.dwfl_ == nullptr)
    {
        Log::error() << "Could not open dwfl session: " << dwfl_errmsg(dwfl_errno());
        return std::nullopt;
    }

#ifdef HAVE_DEBUGINFOD
    debuginfod_client* debug_c = dwfl_get_debuginfod_client(dr.dwfl_);

    if (logging::get_min_severity_level() <= nitro::log::severity_level::info &&
        isatty(STDERR_FILENO) && debug_c != nullptr)
    {
        debuginfod_set_progressfn(debug_c, progress_fn);
    }

    if (logging::get_min_severity_level() <= nitro::log::severity_level::trace &&
        debug_c != nullptr)
    {
        // This displays quite a lot of additional information from debuginfod, so gate it
        // behind log level trace
        debuginfod_set_verbose_fd(debug_c, STDERR_FILENO);
    }
#endif

    dwfl_report_begin(dr.dwfl_);

    // Open the object file in the current dwfl session
    dr.mod_ = dwfl_report_elf(dr.dwfl_, name.c_str(), name.c_str(), -1, 0, false);
    if (dr.mod_ == nullptr)
    {
        return std::nullopt;
    }
    dwfl_report_end(dr.dwfl_, nullptr, nullptr);

    return dr;
}

DwarfFunctionResolver::~DwarfFunctionResolver()
{
    dwfl_end(dwfl_);
}

LineInfo DwarfFunctionResolver::lookup_line_info(Address addr, uint64_t offset)
{
    if (cache_.count(Range(addr)))
    {
        return cache_.at(Range(addr)).to_lineinfo(addr);
    }

    // Get the name of the current module (e.g. "libfoo.so")
    const char* module_name =
        dwfl_module_info(mod_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);

    // if #relocations == 0, then we are dealing with a static binary and all
    // addresses are already absolute.
    // Otherwise, we need to adjust the address.
    if (dwfl_module_relocations(mod_) != 0)
    {
        addr = Address(addr.value() - offset);
        Log::trace() << "Dynamic object, adjusting address to: " << addr;
    }

    if (config().dwarf.usage != DwarfUsage::NONE)
    {
        Log::trace() << "Trying to resolve " << addr << " in " << module_name << " using DWARF";

        /*
         * On the top level DWARF debug information consists of DIE entries for
         * the different compilation units (CU). Iterate over the lot of them and check
         * if they contain the instruction pointer we are searching for
         */
        Dwarf_Die* cudie = nullptr;
        Dwarf_Addr bias = 0;
        while ((cudie = dwfl_module_nextcu(mod_, cudie, &bias)) != nullptr)
        {
            if (dwarf_haspc(cudie, addr.value()))
            {

                struct getfuncs_arg arg;
                arg.addr = addr.value();
                arg.name = "";
                arg.cudie = cudie;

                // Iterate over all function DIEs in the Compilation Unit DIE, trying to find the
                // one that contains addr.
                dwarf_getfuncs(cudie, find_containing_func_for_addr, &arg, 0);

                if (arg.name != nullptr)
                {
                    Log::trace() << "Resolved with DWARF" << addr << " in " << module_name << " as "
                                 << arg.name;

                    Dwarf_Line* line = dwarf_getsrc_die(cudie, addr.value());
                    const char* srcname = dwarf_linesrc(line, nullptr, nullptr);

                    for (const auto& range : arg.ranges)
                    {
                        cache_.emplace(range, FunctionCache{
                                                  CachedType::DWARF,
                                                  srcname,
                                                  module_name,
                                                  cudie,
                                                  arg.name,
                                                  arg.lowest_line,
                                                  arg.highest_line,
                                              });
                    }

                    return cache_.at(Range(addr)).to_lineinfo(addr);
                }
            }
        }
    }

    // Fall back  to symbol table if we had no luck with the DWARF information
    for (int i = 0; i < dwfl_module_getsymtab(mod_); i++)
    {
        GElf_Sym sym;           // ELF Symbol data structure
        GElf_Addr sym_addr = 0; // Starting address of the symbol
        Dwarf_Addr bias = 0;    // Needs to subtracted from the sym_addr to get the real sym_addr in
                                // memory at runtime.

        const char* name =
            dwfl_module_getsym_info(mod_, i, &sym, &sym_addr, nullptr, nullptr, &bias);

        if (addr.value() >= sym_addr && addr.value() < (sym_addr + sym.st_size))
        {
            Log::trace() << "Resolved " << addr << " in " << module_name
                         << " with symtab to: " << name;

            return cache_
                .emplace(Range(Address(sym_addr - bias), Address(sym_addr + sym.st_size - bias)),
                         FunctionCache{
                             CachedType::SYMBOL,
                             module_name,
                             module_name,
                             nullptr,
                             name,
                             1,
                             1,
                         })
                .first->second.to_lineinfo(addr);
        }
    }

    Log::trace() << "No symbol found for: " << addr << " in " << module_name;
    return LineInfo::for_binary(module_name);
}
} // namespace lo2s
