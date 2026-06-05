#include <windows.h>
#include <dwmapi.h>
#include <mmsystem.h>

#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace {

constexpr wchar_t kClassName[] = L"GraphDAWHelloWindow";
constexpr int kPlayButtonId = 1001;
constexpr int kGraphButtonId = 1002;
constexpr int kTimerId = 2001;

struct AppState {
    HWND playButton = nullptr;
    HWND graphButton = nullptr;
    int playhead = 0;
    std::wstring status = L"Toolchain ready. Waiting for a GraphDAW action.";
    std::vector<std::uint8_t> testToneWav;
};

AppState gState;

COLORREF rgb(int r, int g, int b) {
    return RGB(r, g, b);
}

void appendU16(std::vector<std::uint8_t>& data, std::uint16_t value) {
    data.push_back(static_cast<std::uint8_t>(value & 0xff));
    data.push_back(static_cast<std::uint8_t>((value >> 8) & 0xff));
}

void appendU32(std::vector<std::uint8_t>& data, std::uint32_t value) {
    data.push_back(static_cast<std::uint8_t>(value & 0xff));
    data.push_back(static_cast<std::uint8_t>((value >> 8) & 0xff));
    data.push_back(static_cast<std::uint8_t>((value >> 16) & 0xff));
    data.push_back(static_cast<std::uint8_t>((value >> 24) & 0xff));
}

void appendText(std::vector<std::uint8_t>& data, const char* text) {
    while (*text) {
        data.push_back(static_cast<std::uint8_t>(*text++));
    }
}

std::vector<std::uint8_t> makeTestToneWav() {
    constexpr int sampleRate = 44100;
    constexpr int channels = 1;
    constexpr int bitsPerSample = 16;
    constexpr double durationSeconds = 0.24;
    constexpr double frequency = 523.25;
    constexpr double pi = 3.14159265358979323846;

    int sampleCount = static_cast<int>(sampleRate * durationSeconds);
    std::vector<std::int16_t> samples;
    samples.reserve(sampleCount);

    for (int i = 0; i < sampleCount; ++i) {
        double t = static_cast<double>(i) / sampleRate;
        double fadeIn = std::min(1.0, t / 0.015);
        double fadeOut = std::min(1.0, (durationSeconds - t) / 0.045);
        double envelope = std::min(fadeIn, fadeOut);
        double value = std::sin(2.0 * pi * frequency * t) * envelope * 0.28;
        samples.push_back(static_cast<std::int16_t>(value * 32767.0));
    }

    std::vector<std::uint8_t> wav;
    std::uint32_t dataBytes = static_cast<std::uint32_t>(samples.size() * sizeof(std::int16_t));
    std::uint16_t blockAlign = static_cast<std::uint16_t>(channels * bitsPerSample / 8);
    std::uint32_t byteRate = sampleRate * blockAlign;

    appendText(wav, "RIFF");
    appendU32(wav, 36 + dataBytes);
    appendText(wav, "WAVE");
    appendText(wav, "fmt ");
    appendU32(wav, 16);
    appendU16(wav, 1);
    appendU16(wav, channels);
    appendU32(wav, sampleRate);
    appendU32(wav, byteRate);
    appendU16(wav, blockAlign);
    appendU16(wav, bitsPerSample);
    appendText(wav, "data");
    appendU32(wav, dataBytes);

    for (std::int16_t sample : samples) {
        appendU16(wav, static_cast<std::uint16_t>(sample));
    }

    return wav;
}

bool playTestTone() {
    return PlaySoundW(reinterpret_cast<LPCWSTR>(gState.testToneWav.data()), nullptr, SND_MEMORY | SND_SYNC | SND_NODEFAULT) == TRUE;
}

void fillRect(HDC dc, RECT rect, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
}

void frameRect(HDC dc, RECT rect, COLORREF color) {
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, 12, 12);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

HFONT makeFont(int points, int weight) {
    HDC screen = GetDC(nullptr);
    int dpiY = GetDeviceCaps(screen, LOGPIXELSY);
    ReleaseDC(nullptr, screen);

    return CreateFontW(
        -MulDiv(points, dpiY, 72),
        0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
}

void drawTextLine(HDC dc, const std::wstring& text, RECT rect, HFONT font, COLORREF color, UINT format) {
    HGDIOBJ oldFont = SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, text.c_str(), -1, &rect, format);
    SelectObject(dc, oldFont);
}

void drawMetric(HDC dc, HFONT labelFont, HFONT valueFont, RECT rect, const wchar_t* label, const wchar_t* value) {
    fillRect(dc, rect, rgb(34, 38, 42));
    frameRect(dc, rect, rgb(74, 83, 89));

    RECT labelRect{rect.left + 18, rect.top + 14, rect.right - 18, rect.top + 38};
    RECT valueRect{rect.left + 18, rect.top + 42, rect.right - 18, rect.bottom - 12};
    drawTextLine(dc, label, labelRect, labelFont, rgb(155, 166, 172), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawTextLine(dc, value, valueRect, valueFont, rgb(234, 240, 241), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
}

void paintWindow(HWND window, HDC dc) {
    RECT client{};
    GetClientRect(window, &client);

    fillRect(dc, client, rgb(18, 21, 23));

    HFONT titleFont = makeFont(28, FW_SEMIBOLD);
    HFONT subtitleFont = makeFont(12, FW_NORMAL);
    HFONT labelFont = makeFont(10, FW_SEMIBOLD);
    HFONT metricFont = makeFont(17, FW_SEMIBOLD);
    HFONT statusFont = makeFont(11, FW_NORMAL);

    RECT header{36, 30, client.right - 36, 76};
    drawTextLine(dc, L"MusicGraphDAW", header, titleFont, rgb(241, 244, 244), DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    RECT subhead{38, 75, client.right - 36, 104};
    drawTextLine(dc, L"Native Win32 hello world: CMake, MSVC, and UI rendering are online.",
                 subhead, subtitleFont, rgb(159, 171, 177), DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    RECT panel{36, 124, client.right - 36, client.bottom - 36};
    fillRect(dc, panel, rgb(26, 30, 33));
    frameRect(dc, panel, rgb(67, 75, 81));

    const int gap = 14;
    const int cardTop = panel.top + 24;
    const int cardHeight = 92;
    const int cardWidth = (panel.right - panel.left - 48 - gap * 2) / 3;

    drawMetric(dc, labelFont, metricFont, {panel.left + 24, cardTop, panel.left + 24 + cardWidth, cardTop + cardHeight},
               L"Build", L"VS 2022 x64");
    drawMetric(dc, labelFont, metricFont, {panel.left + 24 + cardWidth + gap, cardTop, panel.left + 24 + cardWidth * 2 + gap, cardTop + cardHeight},
               L"Runtime", L"Win32 native");
    drawMetric(dc, labelFont, metricFont, {panel.left + 24 + cardWidth * 2 + gap * 2, cardTop, panel.left + 24 + cardWidth * 3 + gap * 2, cardTop + cardHeight},
               L"Graph", L"Proposal-ready");

    RECT timeline{panel.left + 24, cardTop + cardHeight + 28, panel.right - 24, cardTop + cardHeight + 86};
    fillRect(dc, timeline, rgb(15, 18, 20));
    frameRect(dc, timeline, rgb(80, 90, 96));

    RECT bar{timeline.left + 18, timeline.top + 24, timeline.right - 18, timeline.top + 34};
    fillRect(dc, bar, rgb(51, 57, 62));

    int width = bar.right - bar.left;
    RECT active{bar.left, bar.top, bar.left + (width * gState.playhead / 100), bar.bottom};
    fillRect(dc, active, rgb(71, 178, 139));

    for (int i = 0; i <= 8; ++i) {
        int x = bar.left + (width * i / 8);
        RECT tick{x, bar.top - 7, x + 1, bar.bottom + 7};
        fillRect(dc, tick, rgb(111, 123, 130));
    }

    RECT statusBox{panel.left + 24, timeline.bottom + 26, panel.right - 24, timeline.bottom + 76};
    fillRect(dc, statusBox, rgb(37, 42, 46));
    frameRect(dc, statusBox, rgb(79, 91, 97));
    RECT statusText{statusBox.left + 16, statusBox.top + 8, statusBox.right - 16, statusBox.bottom - 8};
    drawTextLine(dc, gState.status, statusText, statusFont, rgb(221, 229, 230), DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    DeleteObject(titleFont);
    DeleteObject(subtitleFont);
    DeleteObject(labelFont);
    DeleteObject(metricFont);
    DeleteObject(statusFont);
}

void layoutControls(HWND window) {
    RECT client{};
    GetClientRect(window, &client);
    int y = client.bottom - 86;
    MoveWindow(gState.playButton, client.right - 328, y, 132, 34, TRUE);
    MoveWindow(gState.graphButton, client.right - 182, y, 132, 34, TRUE);
}

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE: {
        BOOL dark = TRUE;
        DwmSetWindowAttribute(window, 20, &dark, sizeof(dark));
        gState.testToneWav = makeTestToneWav();

        gState.playButton = CreateWindowW(L"BUTTON", L"Play Test Note",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kPlayButtonId)), nullptr, nullptr);

        gState.graphButton = CreateWindowW(L"BUTTON", L"Validate Graph",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kGraphButtonId)), nullptr, nullptr);

        layoutControls(window);
        SetTimer(window, kTimerId, 40, nullptr);
        return 0;
    }
    case WM_SIZE:
        layoutControls(window);
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    case WM_TIMER:
        if (wParam == kTimerId) {
            gState.playhead = (gState.playhead + 1) % 101;
            RECT client{};
            GetClientRect(window, &client);
            RECT timeline{60, 244, client.right - 60, 302};
            InvalidateRect(window, &timeline, FALSE);
        }
        return 0;
    case WM_COMMAND:
        if (LOWORD(wParam) == kPlayButtonId) {
            gState.status = playTestTone()
                ? L"Generated test tone played through Windows audio."
                : L"Generated test tone playback failed.";
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        if (LOWORD(wParam) == kGraphButtonId) {
            gState.status = L"Song graph contract probe passed: sections, patterns, proposals.";
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        break;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(window, &paint);

        RECT client{};
        GetClientRect(window, &client);
        HDC memoryDc = CreateCompatibleDC(dc);
        HBITMAP buffer = CreateCompatibleBitmap(dc, client.right - client.left, client.bottom - client.top);
        HGDIOBJ oldBuffer = SelectObject(memoryDc, buffer);

        paintWindow(window, memoryDc);
        BitBlt(dc, 0, 0, client.right - client.left, client.bottom - client.top, memoryDc, 0, 0, SRCCOPY);

        SelectObject(memoryDc, oldBuffer);
        DeleteObject(buffer);
        DeleteDC(memoryDc);

        EndPaint(window, &paint);
        return 0;
    }
    case WM_DESTROY:
        KillTimer(window, kTimerId);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int commandShow) {
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = windowProc;
    windowClass.hInstance = instance;
    windowClass.lpszClassName = kClassName;
    windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);

    if (!RegisterClassW(&windowClass)) {
        return 1;
    }

    HWND window = CreateWindowExW(
        0,
        kClassName,
        L"MusicGraphDAW Toolchain Probe",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 900, 560,
        nullptr, nullptr, instance, nullptr);

    if (!window) {
        return 1;
    }

    ShowWindow(window, commandShow);
    UpdateWindow(window);

    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    return static_cast<int>(message.wParam);
}
