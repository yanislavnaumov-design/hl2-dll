#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <gdiplus.h>
#include <string>
#include <vector>
#include <fstream>
#include <regex>
#include <cmath>
#include <random>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

using namespace Gdiplus;

static bool g_Running = false;
static HWND g_HudWnd = nullptr;
static HWND g_BtnToggle = nullptr;
static std::string g_MapName = "d1_trainstation_01";
static std::string g_NextMap = "d1_trainstation_02";
static int g_MechCount = 0;
static std::string g_Thought = "Click START AI to begin...";
static std::string g_Action = "Idle.";
static HBITMAP g_PreviewBmp = nullptr;

static const std::vector<std::string> CAMPAIGN = {
    "d1_trainstation_01","d1_trainstation_02","d1_trainstation_03","d1_trainstation_04","d1_trainstation_05","d1_trainstation_06",
    "d1_canals_01","d1_canals_01a","d1_canals_02","d1_canals_03","d1_canals_05","d1_canals_06","d1_canals_07","d1_canals_08",
    "d1_canals_09","d1_canals_10","d1_canals_11","d1_canals_12","d1_canals_13","d1_eli_01","d1_eli_02","d1_town_01","d1_town_01a","d1_town_02",
    "d2_coast_01","d2_coast_03","d2_coast_04","d2_coast_05","d2_coast_07","d2_coast_08","d2_coast_09","d2_coast_10","d2_coast_11","d2_coast_12",
    "d2_prison_01","d2_prison_02","d2_prison_03","d2_prison_04","d2_prison_05","d2_prison_06","d2_prison_07","d2_prison_08",
    "d3_c17_01","d3_c17_02","d3_c17_03","d3_c17_04","d3_c17_05","d3_c17_06a","d3_c17_06b","d3_c17_07","d3_c17_08","d3_c17_09",
    "d3_c17_10a","d3_c17_10b","d3_c17_11","d3_c17_12","d3_c17_12b","d3_c17_13","d3_citadel_01","d3_citadel_02","d3_citadel_03",
    "d3_citadel_04","d3_citadel_05","d3_breen_01"
};

std::string GetHL2Folder() {
    char exePath[MAX_PATH] = {0};
    GetModuleFileNameA(nullptr, exePath, MAX_PATH);
    std::string dir(exePath);
    size_t pos = dir.find_last_of("\\/");
    return (pos != std::string::npos ? dir.substr(0, pos) : ".") + "\\hl2";
}

void ScanMapAndVPK() {
    std::string hl2Dir = GetHL2Folder();
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA((hl2Dir + "\\SAVE\\*.sav").c_str(), &fd);
    FILETIME bestTime = {0, 0};
    std::string newestSav;
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (CompareFileTime(&fd.ftLastWriteTime, &bestTime) > 0) {
                bestTime = fd.ftLastWriteTime;
                newestSav = hl2Dir + "\\SAVE\\" + fd.cFileName;
            }
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);
    }

    if (!newestSav.empty()) {
        std::ifstream sf(newestSav, std::ios::binary);
        char head[512] = {0};
        sf.read(head, 512);
        std::string hdr(head, 512);
        std::smatch m;
        if (std::regex_search(hdr, m, std::regex("(d[123]_[a-z0-9_]+|ep[12]_[a-z0-9_]+)", std::regex::icase))) {
            g_MapName = m[1].str();
        }
    }

    std::ifstream vf(hl2Dir + "\\hl2_pak_dir.vpk", std::ios::binary);
    if (!vf) return;
    std::vector<uint8_t> buf((std::istreambuf_iterator<char>(vf)), std::istreambuf_iterator<char>());
    if (buf.size() < 28 || *reinterpret_cast<uint32_t*>(&buf[0]) != 0x55aa1234) return;

    uint32_t ver = *reinterpret_cast<uint32_t*>(&buf[4]);
    uint32_t treeSize = *reinterpret_cast<uint32_t*>(&buf[8]);
    size_t pos = (ver == 2) ? 28 : 12;
    size_t end = pos + treeSize;

    auto readStr = [&]() -> std::string {
        size_t z = pos;
        while (z < end && buf[z] != 0) z++;
        std::string s(reinterpret_cast<char*>(&buf[pos]), z - pos);
        pos = z + 1;
        return s;
    };

    while (pos < end) {
        std::string ext = readStr(); if (ext.empty()) break;
        while (pos < end) {
            std::string path = readStr(); if (path.empty()) break;
            while (pos < end) {
                std::string name = readStr(); if (name.empty()) break;
                uint16_t preload = *reinterpret_cast<uint16_t*>(&buf[pos + 4]);
                uint16_t archIdx = *reinterpret_cast<uint16_t*>(&buf[pos + 6]);
                uint32_t ofs = *reinterpret_cast<uint32_t*>(&buf[pos + 8]);
                uint32_t len = *reinterpret_cast<uint32_t*>(&buf[pos + 12]);
                pos += 18 + preload;

                if (ext == "bsp" && _stricmp(name.c_str(), g_MapName.c_str()) == 0 && archIdx != 0x7fff) {
                    char pakName[64];
                    sprintf_s(pakName, "\\hl2_pak_%03u.vpk", archIdx);
                    std::ifstream pf(hl2Dir + pakName, std::ios::binary);
                    if (!pf) return;
                    pf.seekg(ofs);
                    std::vector<char> bsp(len);
                    pf.read(bsp.data(), len);
                    int32_t entOfs = *reinterpret_cast<int32_t*>(&bsp[8]);
                    int32_t entLen = *reinterpret_cast<int32_t*>(&bsp[12]);
                    if (entOfs > 0 && entLen > 0 && (size_t)(entOfs + entLen) <= bsp.size()) {
                        std::string ents(bsp.data() + entOfs, entLen);
                        int mechs = 0;
                        std::sregex_iterator it(ents.begin(), ents.end(), std::regex("func_button|func_rot_button|func_door_rotating|prop_door_rotating|func_rotating"));
                        std::sregex_iterator endIt;
                        while (it != endIt) { ++mechs; ++it; }
                        g_MechCount = mechs;

                        for (size_t i = 0; i + 1 < CAMPAIGN.size(); i++) {
                            if (_stricmp(CAMPAIGN[i].c_str(), g_MapName.c_str()) == 0) {
                                g_NextMap = CAMPAIGN[i + 1];
                                break;
                            }
                        }
                    }
                    return;
                }
            }
        }
    }
}
void SendKey(WORD scanCode, bool down) {
    INPUT in = {0};
    in.type = INPUT_KEYBOARD;
    in.ki.wScan = scanCode;
    in.ki.dwFlags = KEYEVENTF_SCANCODE | (down ? 0 : KEYEVENTF_KEYUP);
    SendInput(1, &in, sizeof(INPUT));
}

void TurnMouse(int dx) {
    for (int i = 0; i < 10; i++) {
        INPUT in = {0};
        in.type = INPUT_MOUSE;
        in.mi.dx = dx / 10;
        in.mi.dwFlags = MOUSEEVENTF_MOVE;
        SendInput(1, &in, sizeof(INPUT));
        Sleep(15);
    }
}

LRESULT CALLBACK HudProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_COMMAND && (HWND)lp == g_BtnToggle) {
        g_Running = !g_Running;
        SetWindowTextA(g_BtnToggle, g_Running ? "STOP AI" : "START AI");
        if (!g_Running) { SendKey(0x11, false); }
        InvalidateRect(hwnd, nullptr, TRUE);
    } else if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc; GetClientRect(hwnd, &rc);
        HBRUSH bg = CreateSolidBrush(RGB(17, 17, 17));
        FillRect(hdc, &rc, bg); DeleteObject(bg);

        HPEN pen = CreatePen(PS_SOLID, 2, RGB(255, 154, 0));
        SelectObject(hdc, pen); SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, 1, 1, rc.right - 1, rc.bottom - 1);
        DeleteObject(pen);

        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(255, 154, 0));
        TextOutA(hdc, 12, 12, "LAMBDA AI (NATIVE DLL)", 22);

        if (g_PreviewBmp) {
            HDC memDC = CreateCompatibleDC(hdc);
            SelectObject(memDC, g_PreviewBmp);
            BitBlt(hdc, 12, 42, 256, 120, memDC, 0, 0, SRCCOPY);
            DeleteDC(memDC);
        }

        SetTextColor(hdc, RGB(0, 255, 136));
        std::string info = "MAP: " + g_MapName + " -> " + g_NextMap + " | MECHS: " + std::to_string(g_MechCount);
        TextOutA(hdc, 12, 170, info.c_str(), (int)info.size());

        SetTextColor(hdc, RGB(220, 220, 220));
        RECT tr = {12, 195, 278, 255};
        DrawTextA(hdc, g_Thought.c_str(), -1, &tr, DT_WORDBREAK);

        SetTextColor(hdc, RGB(255, 154, 0));
        TextOutA(hdc, 12, 265, g_Action.c_str(), (int)g_Action.size());
        EndPaint(hwnd, &ps);
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

DWORD WINAPI MainThread(LPVOID) {
    GdiplusStartupInput gsi; ULONG_PTR tok; GdiplusStartup(&tok, &gsi, nullptr);

    WNDCLASSA wc = {0};
    wc.lpfnWndProc = HudProc;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = "LambdaAIHudClass";
    RegisterClassA(&wc);

    g_HudWnd = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, "LambdaAIHudClass", "LAMBDA AI",
        WS_POPUP | WS_VISIBLE, 20, 50, 290, 295, nullptr, nullptr, wc.hInstance, nullptr);
    g_BtnToggle = CreateWindowA("BUTTON", "START AI", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        195, 8, 82, 24, g_HudWnd, nullptr, wc.hInstance, nullptr);

    std::mt19937 rng(GetTickCount());

    while (true) {
        MSG msg;
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }

        ScanMapAndVPK();
        HWND gameWnd = FindWindowA("Valve001", nullptr);
        if (gameWnd) {
            RECT gr; GetClientRect(gameWnd, &gr);
            int gw = gr.right - gr.left, gh = gr.bottom - gr.top;
            if (gw > 100 && gh > 100) {
                HDC gdc = GetDC(gameWnd);
                HDC mdc = CreateCompatibleDC(gdc);
                if (g_PreviewBmp) DeleteObject(g_PreviewBmp);
                g_PreviewBmp = CreateCompatibleBitmap(gdc, 256, 120);
                SelectObject(mdc, g_PreviewBmp);
                SetStretchBltMode(mdc, HALFTONE);
                StretchBlt(mdc, 0, 0, 256, 120, gdc, 0, 0, gw, gh, SRCCOPY);

                if (g_Running) {
                    double sum = 0, sq = 0; int count = 0;
                    for (int y = 30; y < 90; y += 4) {
                        for (int x = 64; x < 192; x += 4) {
                            COLORREF c = GetPixel(mdc, x, y);
                            double lum = (GetRValue(c) + GetGValue(c) + GetBValue(c)) / 3.0;
                            sum += lum; sq += lum * lum; count++;
                        }
                    }
                    double mean = sum / count;
                    double var = (sq / count) - (mean * mean);

                    if (mean < 18.0) {
                        g_Thought = "Dark cutscene void detected—waiting cleanly...";
                        g_Action = "STANDBY (CUTSCENE)";
                        SendKey(0x11, false);
                    } else if (var < 260.0) {
                        int dir = (rng() % 2 == 0) ? 1 : -1;
                        g_Thought = "Wall blocked! Turning 90 deg toward " + g_NextMap + "...";
                        g_Action = dir > 0 ? "Nav: TURN RIGHT 90" : "Nav: TURN LEFT 90";
                        SendKey(0x11, false);
                        TurnMouse(dir * 450);
                    } else {
                        g_Thought = "Path clear! Advancing toward " + g_NextMap + " exit & checking mechanisms...";
                        g_Action = "Nav: ADVANCE + USE (E)";
                        SendKey(0x11, true);
                        if (rng() % 4 == 0) { SendKey(0x12, true); Sleep(60); SendKey(0x12, false); }
                    }
                }
                DeleteDC(mdc);
                ReleaseDC(gameWnd, gdc);
            }
        }
        InvalidateRect(g_HudWnd, nullptr, FALSE);
        Sleep(250);
    }
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hMod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hMod);
        CreateThread(nullptr, 0, MainThread, nullptr, 0, nullptr);
    }
    return TRUE;
}
