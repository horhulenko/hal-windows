#pragma once

// Classes and static data of the simulator controller that other plugins (waveform viewer, logic evaluator) use are
// exported explicitly, Windows does not export data and the meta objects of Qt automatically.
#ifdef _MSC_VER
#ifdef netlist_simulator_controller_EXPORTS
#define NSC_API __declspec(dllexport)
#else
#define NSC_API __declspec(dllimport)
#endif
#else
#define NSC_API
#endif
