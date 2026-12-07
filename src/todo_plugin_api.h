#pragma once

#include <windows.h>

#include <cstdint>

// Replacing DeskFences.Todo.dll updates the todo surface without reinstalling DeskFences.
// The host still owns the fence frame. Version 1 is the first writable Org surface.
inline constexpr int deskFencesTodoApi = 1;

struct DeskFencesTodoHost {
    int api;
    HWND fence;
    HWND parent;
    void* context;
    COLORREF body;
    COLORREF ink;
    COLORREF accent;
    HFONT font;
    int dpi;
    const wchar_t* layoutFile;
    void (*status)(void* context, const wchar_t* text);
    void (*changed)(void* context);
    // Posted to the fence window so a settings dialog can close without blocking the move.
    void (*defer)(void* context, UINT message);
    // Optional shared dialog styling. Older hosts may leave this null.
    INT_PTR (*dialog)(void* context, HINSTANCE instance, const DLGTEMPLATE* resource,
                      HWND owner, DLGPROC procedure, LPARAM data);
};

struct DeskFencesTodoPlugin {
    int api;
    HWND (*create)(const DeskFencesTodoHost* host, int x, int y, int width, int height);
    void (*resize)(HWND view, int x, int y, int width, int height);
    void (*theme)(HWND view, const DeskFencesTodoHost* host);
    void (*reload)(HWND view);
    void (*destroy)(HWND view);
};

extern "C" __declspec(dllexport) const DeskFencesTodoPlugin* DeskFencesTodoLoad();
