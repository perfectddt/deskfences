#pragma once

#include "fence_search.h"
#include "todo_tasks.h"

#include <windows.h>
#include <filesystem>

namespace plugins {
void OpenManager(HINSTANCE instance, HWND owner, const std::filesystem::path& layoutFile, SearchSource source);
todo::Settings ReadTodoSettings(const std::filesystem::path& layoutFile);
bool SaveTodoSettings(const std::filesystem::path& layoutFile, const todo::Settings& settings);
struct TodoData {
    todo::Settings settings;
    std::vector<todo::Item> items;
    bool org = false;
    bool missing = false;
    bool limited = false;
};
TodoData ReadTodoData(const std::filesystem::path& layoutFile);
void OpenTodoSettings(HINSTANCE instance, HWND owner, const std::filesystem::path& layoutFile);
}
