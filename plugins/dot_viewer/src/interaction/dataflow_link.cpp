#include "dot_viewer/interaction/dataflow_link.h"

#include "hal_core/netlist/decorators/netlist_traversal_decorator.h"
#include "hal_core/netlist/gate.h"
#include "hal_core/netlist/gate_library/gate_type.h"
#include "hal_core/netlist/module.h"
#include "hal_core/netlist/netlist.h"

#include <regex>
#include <set>
#include <sstream>
#include <string>

namespace hal
{
    namespace dataflow_link
    {
        Graph parse(const std::string& text)
        {
            Graph graph;
            // a node:  12 [width=0.4 label="8 bit (id 12)"];      an edge:  12 -> 39;
            static const std::regex node_pattern(R"re(^\s*(\d+)\s*\[.*label="(\d+) bit \(id (\d+)\))re");
            static const std::regex edge_pattern(R"re(^\s*(\d+)\s*->\s*(\d+))re");

            std::istringstream lines(text);
            std::string line;
            std::smatch match;
            while (std::getline(lines, line))
            {
                if (std::regex_search(line, match, edge_pattern))
                {
                    graph.edges.emplace_back(static_cast<u32>(std::stoul(match[1])), static_cast<u32>(std::stoul(match[2])));
                }
                else if (std::regex_search(line, match, node_pattern))
                {
                    graph.groups.push_back({static_cast<u32>(std::stoul(match[1])), static_cast<u32>(std::stoul(match[2]))});
                }
            }
            return graph;
        }

        namespace
        {
            bool is_flip_flop(const Gate* gate)
            {
                return gate->get_type()->has_property(GateTypeProperty::ff);
            }

            /** The modules that can stand for a group: they consist of flip-flops only. Value: number of flip-flops. */
            std::map<u32, u32> candidate_modules(const Netlist* netlist)
            {
                std::map<u32, u32> candidates;
                for (const Module* module : netlist->get_modules())
                {
                    if (module->is_top_module())
                    {
                        continue;
                    }
                    const auto& gates = module->get_gates();
                    if (gates.empty() || !module->get_submodules().empty())
                    {
                        continue;
                    }
                    bool only_flip_flops = true;
                    for (const Gate* gate : gates)
                    {
                        if (!is_flip_flop(gate))
                        {
                            only_flip_flops = false;
                            break;
                        }
                    }
                    if (only_flip_flops)
                    {
                        candidates[module->get_id()] = static_cast<u32>(gates.size());
                    }
                }
                return candidates;
            }

            /**
             * The candidate modules a module leads to: a flip-flop of the module reaches a flip-flop of the other one
             * through combinational logic. This is what an edge of the dataflow graph stands for.
             */
            std::set<u32> successor_modules(const Netlist* netlist, const Module* module, const std::map<u32, u32>& candidates)
            {
                std::set<u32> successors;
                const NetlistTraversalDecorator traversal(*netlist);
                for (const Gate* gate : module->get_gates())
                {
                    const auto next = traversal.get_next_matching_gates(gate, true, is_flip_flop);
                    if (next.is_error())
                    {
                        continue;
                    }
                    for (const Gate* reached : next.get())
                    {
                        const u32 id = reached->get_module()->get_id();
                        if (candidates.find(id) != candidates.end())
                        {
                            successors.insert(id);
                        }
                    }
                }
                return successors;
            }
        }    // namespace

        std::map<u32, u32> link_modules(const Netlist* netlist, const Graph& graph)
        {
            std::map<u32, u32> links;    // group -> module
            if (netlist == nullptr || graph.groups.empty())
            {
                return links;
            }

            const std::map<u32, u32> candidates = candidate_modules(netlist);
            std::set<u32> used;

            std::map<u32, u32> size_of_group;
            for (const Group& group : graph.groups)
            {
                size_of_group[group.id] = group.size;
            }
            std::set<std::pair<u32, u32>> edges(graph.edges.begin(), graph.edges.end());

            // 1. by the name DANA gives its modules
            for (const Module* module : netlist->get_modules())
            {
                static const std::regex name_pattern(R"re(^DANA_module_(\d+)$)re");
                std::smatch match;
                const std::string name = module->get_name();
                if (!std::regex_match(name, match, name_pattern))
                {
                    continue;
                }
                const u32 group = static_cast<u32>(std::stoul(match[1]));
                const auto size_it = size_of_group.find(group);
                // the size has to fit: the graph may come from another run of DANA, with other numbers
                if (size_it != size_of_group.end() && module->get_gates().size() == size_it->second && links.find(group) == links.end())
                {
                    links[group] = module->get_id();
                    used.insert(module->get_id());
                }
            }

            // 2. by size and connections. The connections of a module are computed when they are asked for first.
            std::map<u32, std::set<u32>> successor_cache;
            const auto leads_to = [&](u32 from_module, u32 to_module) {
                auto it = successor_cache.find(from_module);
                if (it == successor_cache.end())
                {
                    it = successor_cache.emplace(from_module, successor_modules(netlist, netlist->get_module_by_id(from_module), candidates)).first;
                }
                return it->second.find(to_module) != it->second.end();
            };

            // whether a module is connected to the modules of the linked groups in the way the group is in the graph
            const auto fits = [&](u32 group, u32 module) {
                if ((edges.find({group, group}) != edges.end()) != leads_to(module, module))
                {
                    return false;
                }
                for (const auto& [other_group, other_module] : links)
                {
                    if ((edges.find({group, other_group}) != edges.end()) != leads_to(module, other_module))
                    {
                        return false;
                    }
                    if ((edges.find({other_group, group}) != edges.end()) != leads_to(other_module, module))
                    {
                        return false;
                    }
                }
                return true;
            };

            // every new link can tell apart groups that looked alike before, so repeat until nothing changes
            bool progress = true;
            while (progress)
            {
                progress = false;
                for (const Group& group : graph.groups)
                {
                    if (links.find(group.id) != links.end())
                    {
                        continue;
                    }
                    u32 found      = 0;
                    u32 qualifying = 0;
                    for (const auto& [module, size] : candidates)
                    {
                        if (size != group.size || used.find(module) != used.end() || !fits(group.id, module))
                        {
                            continue;
                        }
                        found = module;
                        if (++qualifying > 1)
                        {
                            break;
                        }
                    }
                    if (qualifying == 1)
                    {
                        links[group.id] = found;
                        used.insert(found);
                        progress = true;
                    }
                }
            }
            return links;
        }
    }    // namespace dataflow_link
}    // namespace hal
