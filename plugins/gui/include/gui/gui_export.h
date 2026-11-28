#pragma once

// Data of the GUI DLL (global variables, static members, the meta objects of Qt) is not exported automatically on
// Windows, the plugins that extend the GUI read it. Mark such a class or variable with GUI_GLOBAL_API.
#ifdef _MSC_VER
#ifdef gui_EXPORTS
#define GUI_GLOBAL_API __declspec(dllexport)
#else
#define GUI_GLOBAL_API __declspec(dllimport)
#endif
#else
#define GUI_GLOBAL_API
#endif
