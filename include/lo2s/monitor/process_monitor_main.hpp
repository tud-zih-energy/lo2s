// SPDX-FileCopyrightText: 2017 (c) Technische Universität Dresden
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <lo2s/monitor/abstract_process_monitor.hpp>
#include <lo2s/trace/fwd.hpp>
namespace lo2s::monitor
{
void process_monitor_main(trace::Trace& trace, AbstractProcessMonitor& monitor);
}
