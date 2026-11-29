// MIT License
//
// Copyright (c) 2019 Ruhr University Bochum, Chair for Embedded Security. All Rights reserved.
// Copyright (c) 2019 Marc Fyrbiak, Sebastian Wallat, Max Hoffmann ("ORIGINAL AUTHORS"). All rights reserved.
// Copyright (c) 2021 Max Planck Institute for Security and Privacy. All Rights reserved.
// Copyright (c) 2021 Jörn Langheinrich, Julian Speith, Nils Albartus, René Walendy, Simon Klix ("ORIGINAL AUTHORS"). All Rights reserved.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

/**
 * @file dataflow_link.h
 * @brief Finds the modules that the nodes of a dataflow graph stand for.
 *
 * A dataflow graph written by DANA names its groups by a number only. The module DANA creates for a group is called
 * DANA_module_<number>, which links the two as long as nobody renames the module. This file re-establishes the link
 * from the netlist alone, so that a graph can be opened again later without running DANA once more: a node and a
 * module belong together if they have the same number of flip-flops and the same connections to the nodes and
 * modules that are linked already.
 */

#pragma once

#include "hal_core/defines.h"

#include <filesystem>
#include <map>
#include <utility>
#include <vector>

namespace hal
{
    class Netlist;

    namespace dataflow_link
    {
        /** A node of the dataflow graph: the number of its group and the number of flip-flops in it. */
        struct Group
        {
            u32 id;
            u32 size;
        };

        /** The graph as far as the linking needs it. An edge leads from the first group to the second. */
        struct Graph
        {
            std::vector<Group> groups;
            std::vector<std::pair<u32, u32>> edges;
        };

        /**
         * Reads the groups and edges from the text of a DOT file written by the dataflow plugin.
         *
         * @param[in] text - The content of the file.
         * @returns The graph, empty if the text does not look like a dataflow graph.
         */
        Graph parse(const std::string& text);

        /**
         * Finds the module of each group.
         *
         * A group is linked to the module DANA_module_<id> if it exists and has the size of the group. The remaining
         * groups are linked by size and connections: a module qualifies for a group if it consists of exactly as many
         * flip-flops as the group and is connected to the modules of the already linked neighbors in the same way as
         * the group is connected to them in the graph. A group is only linked if exactly one module qualifies, so a
         * link is never a guess.
         *
         * @param[in] netlist - The netlist.
         * @param[in] graph - The dataflow graph.
         * @returns The ID of the module for each group that could be linked, by the ID of the group.
         */
        std::map<u32, u32> link_modules(const Netlist* netlist, const Graph& graph);
    }    // namespace dataflow_link
}    // namespace hal
