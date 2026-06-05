#include "domain/musicgraph.hpp"
#include "engine/instrument_backend.hpp"

#include <windows.h>
#include <dwmapi.h>
#include <mmsystem.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <exception>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr wchar_t kWindowClass[] = L"MusicGraphDAWWindow";
constexpr int kMidiListId = 101;
constexpr int kPlayToneButtonId = 102;
constexpr int kValidateGraphButtonId = 103;
constexpr int kRecordNoteButtonId = 104;
constexpr int kAcceptProposalButtonId = 105;
constexpr int kSaveProjectButtonId = 106;
constexpr int kAuditionProposalButtonId = 107;
constexpr int kPartialAcceptProposalButtonId = 108;
constexpr int kRejectProposalButtonId = 109;
constexpr int kAddSectionButtonId = 110;
constexpr int kTightenLoopButtonId = 111;
constexpr int kLoadProjectButtonId = 112;
constexpr int kUndoButtonId = 113;
constexpr int kRedoButtonId = 114;
constexpr int kPlayLoopButtonId = 115;
constexpr int kEditNoteButtonId = 116;
constexpr int kDeleteNoteButtonId = 117;
constexpr int kLoadProposalButtonId = 118;
constexpr int kExportContextButtonId = 119;
constexpr int kEditProposalButtonId = 120;
constexpr int kSelectSectionButtonId = 121;
constexpr int kProposalPromptEditId = 122;
constexpr int kSelectTrackButtonId = 123;
constexpr int kSelectCatalogItemButtonId = 124;
constexpr int kSelectGridButtonId = 125;
constexpr int kSelectProposalNoteButtonId = 126;
constexpr int kPromoteClipButtonId = 127;
constexpr int kExportMidiButtonId = 128;
constexpr int kCreateTakeLaneButtonId = 129;
constexpr int kAudioOutputListId = 130;
constexpr int kImportProjectGraphButtonId = 131;
constexpr int kSelectInstrumentButtonId = 132;
constexpr int kSelectCommittedNoteButtonId = 133;
constexpr int kTimerId = 201;
constexpr UINT kMidiDataMessage = WM_APP + 1;
constexpr double kCheckpointBeatsPerMinute = 120.0;
constexpr double kDefaultCheckpointGridSize = 0.25;
constexpr wchar_t kDefaultProposalPrompt[] = L"write a bassline for the current section in the style of MMX";
constexpr char kProposalPromptPath[] = "proposal.prompt.txt";

struct ActiveMidiNote {
    int pitch = 60;
    int velocity = 100;
    double rawNoteOnBeat = 0.0;
    std::string rawNoteOnEventId;
    bool fromLoopTransport = false;
};

struct PendingMonitorNote {
    musicgraph::QuantizedMonitorNote note;
};

enum class BuiltinPreviewWaveform {
    Sine,
    Square,
};

struct AppState {
    HWND midiList = nullptr;
    HWND audioOutputList = nullptr;
    HWND playToneButton = nullptr;
    HWND playLoopButton = nullptr;
    HWND validateGraphButton = nullptr;
    HWND recordNoteButton = nullptr;
    HWND addSectionButton = nullptr;
    HWND tightenLoopButton = nullptr;
    HWND auditionProposalButton = nullptr;
    HWND acceptProposalButton = nullptr;
    HWND partialAcceptProposalButton = nullptr;
    HWND rejectProposalButton = nullptr;
    HWND saveProjectButton = nullptr;
    HWND loadProjectButton = nullptr;
    HWND undoButton = nullptr;
    HWND redoButton = nullptr;
    HWND editNoteButton = nullptr;
    HWND deleteNoteButton = nullptr;
    HWND loadProposalButton = nullptr;
    HWND exportContextButton = nullptr;
    HWND editProposalButton = nullptr;
    HWND selectSectionButton = nullptr;
    HWND selectTrackButton = nullptr;
    HWND selectCatalogItemButton = nullptr;
    HWND selectGridButton = nullptr;
    HWND selectProposalNoteButton = nullptr;
    HWND promoteClipButton = nullptr;
    HWND exportMidiButton = nullptr;
    HWND createTakeLaneButton = nullptr;
    HWND importProjectGraphButton = nullptr;
    HWND selectInstrumentButton = nullptr;
    HWND selectCommittedNoteButton = nullptr;
    HWND proposalPromptEdit = nullptr;
    WNDPROC originalPromptEditProc = nullptr;
    std::wstring status = L"MusicGraphDAW validation checkpoint";
    musicgraph::ProjectState project;
    musicgraph::ProjectHistory history;
    musicgraph::CatalogPreview catalog;
    musicgraph::InstrumentCatalogPreview instrumentCatalog;
    musicgraph::LoopTransport loopTransport;
    HMIDIIN midiInput = nullptr;
    bool midiInputOpen = false;
    bool catalogLoaded = false;
    bool instrumentCatalogLoaded = false;
    bool loopTransportActive = false;
    std::map<int, ActiveMidiNote> activeMidiNotes;
    std::vector<PendingMonitorNote> pendingMonitorNotes;
    std::string currentSectionId = "section:a";
    std::string currentTrackId = "track:bass";
    std::string proposalPrompt = "write a bassline for the current section in the style of MMX";
    std::string selectedCommittedNoteId;
    std::string selectedProposalId;
    std::size_t catalogBrowseIndex = 0;
    std::size_t selectedProposalNoteIndex = 0;
    double currentGridSize = kDefaultCheckpointGridSize;
    int playhead = 0;
};

AppState gState;

COLORREF rgb(int r, int g, int b) {
    return RGB(r, g, b);
}

void appendText(std::vector<std::uint8_t>& data, const char* text) {
    while (*text) {
        data.push_back(static_cast<std::uint8_t>(*text++));
    }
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

double oscillatorSample(BuiltinPreviewWaveform waveform, double phase) {
    switch (waveform) {
    case BuiltinPreviewWaveform::Square:
        return std::sin(phase) >= 0.0 ? 1.0 : -1.0;
    case BuiltinPreviewWaveform::Sine:
    default:
        return std::sin(phase);
    }
}

std::vector<std::uint8_t> makeToneWav(double frequency = 440.0, double durationSeconds = 0.28,
    BuiltinPreviewWaveform waveform = BuiltinPreviewWaveform::Sine) {
    constexpr int sampleRate = 44100;
    constexpr int bitsPerSample = 16;
    constexpr int channels = 1;
    constexpr double pi = 3.14159265358979323846;

    int sampleCount = static_cast<int>(sampleRate * durationSeconds);
    std::vector<std::int16_t> samples;
    samples.reserve(sampleCount);

    for (int i = 0; i < sampleCount; ++i) {
        double t = static_cast<double>(i) / sampleRate;
        double fadeIn = std::min(1.0, t / 0.015);
        double fadeOut = std::min(1.0, (durationSeconds - t) / 0.04);
        double envelope = std::min(fadeIn, fadeOut);
        double sample = oscillatorSample(waveform, 2.0 * pi * frequency * t) * envelope * 0.20;
        samples.push_back(static_cast<std::int16_t>(sample * 32767.0));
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

std::vector<std::int16_t> makeToneSamples(double frequency = 440.0, double durationSeconds = 0.28,
    BuiltinPreviewWaveform waveform = BuiltinPreviewWaveform::Sine) {
    constexpr int sampleRate = 44100;
    constexpr double pi = 3.14159265358979323846;

    int sampleCount = static_cast<int>(sampleRate * durationSeconds);
    std::vector<std::int16_t> samples;
    samples.reserve(sampleCount);

    for (int i = 0; i < sampleCount; ++i) {
        double t = static_cast<double>(i) / sampleRate;
        double fadeIn = std::min(1.0, t / 0.015);
        double fadeOut = std::min(1.0, (durationSeconds - t) / 0.04);
        double envelope = std::min(fadeIn, fadeOut);
        double sample = oscillatorSample(waveform, 2.0 * pi * frequency * t) * envelope * 0.20;
        samples.push_back(static_cast<std::int16_t>(sample * 32767.0));
    }
    return samples;
}

HFONT makeFont(int points, int weight) {
    HDC screen = GetDC(nullptr);
    int dpiY = GetDeviceCaps(screen, LOGPIXELSY);
    ReleaseDC(nullptr, screen);

    return CreateFontW(-MulDiv(points, dpiY, 72), 0, 0, 0, weight, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
}

void fillRect(HDC dc, RECT rect, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
}

void drawTextLine(HDC dc, HFONT font, const std::wstring& text, RECT rect, COLORREF color, UINT format) {
    HGDIOBJ oldFont = SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, text.c_str(), -1, &rect, format);
    SelectObject(dc, oldFont);
}

void drawPanel(HDC dc, RECT rect) {
    fillRect(dc, rect, rgb(28, 32, 36));
    HPEN pen = CreatePen(PS_SOLID, 1, rgb(78, 88, 96));
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, 12, 12);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

std::wstring widen(const std::string& value) {
    return std::wstring(value.begin(), value.end());
}

std::string narrowUtf8(const std::wstring& value) {
    if (value.empty()) {
        return {};
    }
    int bytes = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()),
        nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) {
        return {};
    }
    std::string result(static_cast<std::size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()),
        result.data(), bytes, nullptr, nullptr);
    return result;
}

std::string promptTextFromEdit() {
    int length = GetWindowTextLengthW(gState.proposalPromptEdit);
    std::vector<wchar_t> buffer(static_cast<std::size_t>(std::max(0, length)) + 1, L'\0');
    GetWindowTextW(gState.proposalPromptEdit, buffer.data(), static_cast<int>(buffer.size()));
    std::wstring text(buffer.data());
    return narrowUtf8(text);
}

void updateProposalPromptFromEdit() {
    if (gState.proposalPromptEdit) {
        gState.proposalPrompt = promptTextFromEdit();
    }
}

LRESULT CALLBACK promptEditProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    LRESULT result = gState.originalPromptEditProc
        ? CallWindowProcW(gState.originalPromptEditProc, window, message, wParam, lParam)
        : DefWindowProcW(window, message, wParam, lParam);
    switch (message) {
    case WM_SETTEXT:
    case WM_CHAR:
    case WM_KEYUP:
    case WM_PASTE:
    case WM_CUT:
    case WM_CLEAR:
        updateProposalPromptFromEdit();
        break;
    default:
        break;
    }
    return result;
}

std::string readTextFile(const char* path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return {};
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

std::string trimPromptText(std::string text) {
    if (text.size() >= 3
        && static_cast<unsigned char>(text[0]) == 0xef
        && static_cast<unsigned char>(text[1]) == 0xbb
        && static_cast<unsigned char>(text[2]) == 0xbf) {
        text.erase(0, 3);
    }
    auto isSpace = [](unsigned char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };
    while (!text.empty() && isSpace(static_cast<unsigned char>(text.front()))) {
        text.erase(text.begin());
    }
    while (!text.empty() && isSpace(static_cast<unsigned char>(text.back()))) {
        text.pop_back();
    }
    return text;
}

std::string proposalPromptOverride() {
    return trimPromptText(readTextFile(kProposalPromptPath));
}

std::string topFacetText(const std::vector<musicgraph::CatalogFacetCount>& facets, std::size_t limit) {
    std::ostringstream text;
    for (std::size_t i = 0; i < facets.size() && i < limit; ++i) {
        if (i > 0) {
            text << ", ";
        }
        text << facets[i].name << ":" << facets[i].count;
    }
    return text.str();
}

std::string topCatalogSongLabels(const std::vector<musicgraph::CatalogSongPreview>& songs, std::size_t limit) {
    std::ostringstream text;
    for (std::size_t i = 0; i < songs.size() && i < limit; ++i) {
        if (i > 0) {
            text << "; ";
        }
        text << (songs[i].label.empty() ? songs[i].songId : songs[i].label);
    }
    return text.str();
}

std::string currentSectionPurpose() {
    auto section = std::find_if(gState.project.sections.begin(), gState.project.sections.end(), [](const musicgraph::Section& candidate) {
        return candidate.id == gState.currentSectionId;
    });
    return section == gState.project.sections.end() ? std::string{} : section->purpose;
}

std::string currentTrackRole() {
    auto track = std::find_if(gState.project.tracks.begin(), gState.project.tracks.end(), [](const musicgraph::InstrumentRoleTrack& candidate) {
        return candidate.id == gState.currentTrackId;
    });
    return track == gState.project.tracks.end() ? std::string{} : track->role;
}

std::string instrumentSlotForTrack(const std::string& trackId) {
    auto track = std::find_if(gState.project.tracks.begin(), gState.project.tracks.end(), [&](const musicgraph::InstrumentRoleTrack& candidate) {
        return candidate.id == trackId;
    });
    return track == gState.project.tracks.end() ? std::string{} : track->instrumentSlotId;
}

BuiltinPreviewWaveform waveformForInstrumentSlot(const std::string& instrumentSlotId) {
    return instrumentSlotId == "instrument:builtin:square"
        ? BuiltinPreviewWaveform::Square
        : BuiltinPreviewWaveform::Sine;
}

BuiltinPreviewWaveform waveformForTrack(const std::string& trackId) {
    return waveformForInstrumentSlot(instrumentSlotForTrack(trackId));
}

std::wstring waveformName(BuiltinPreviewWaveform waveform) {
    return waveform == BuiltinPreviewWaveform::Square ? L"square" : L"sine";
}

musicgraph::engine::InstrumentBackendResolution currentPreviewResolutionForTrack(const std::string& trackId) {
    if (gState.instrumentCatalogLoaded) {
        return musicgraph::engine::resolveTrackInstrumentForBackend(
            gState.project,
            trackId,
            gState.instrumentCatalog,
            musicgraph::engine::AudioBackendKind::Win32Preview);
    }
    musicgraph::InstrumentCatalogPreview emptyCatalog;
    return musicgraph::engine::resolveTrackInstrumentForBackend(
        gState.project,
        trackId,
        emptyCatalog,
        musicgraph::engine::AudioBackendKind::Win32Preview);
}

const char* renderModeText(musicgraph::engine::InstrumentRenderMode mode) {
    switch (mode) {
    case musicgraph::engine::InstrumentRenderMode::BuiltinPreview:
        return "built-in";
    case musicgraph::engine::InstrumentRenderMode::Vst3Plugin:
        return "VST3";
    case musicgraph::engine::InstrumentRenderMode::SoundFont:
        return "SF2";
    case musicgraph::engine::InstrumentRenderMode::PreviewFallback:
        return "preview fallback";
    case musicgraph::engine::InstrumentRenderMode::Unavailable:
    default:
        return "unavailable";
    }
}

std::wstring previewDescriptionForTrack(const std::string& trackId) {
    auto resolution = currentPreviewResolutionForTrack(trackId);
    std::ostringstream text;
    text << renderModeText(resolution.renderMode);
    if (!resolution.detail.empty()) {
        text << " - " << resolution.detail;
    }
    return widen(text.str());
}

musicgraph::engine::InstrumentBackendSummary currentPreviewBackendSummary() {
    if (gState.instrumentCatalogLoaded) {
        return musicgraph::engine::summarizeProjectInstrumentsForBackend(
            gState.project,
            gState.instrumentCatalog,
            musicgraph::engine::AudioBackendKind::Win32Preview);
    }
    musicgraph::InstrumentCatalogPreview emptyCatalog;
    return musicgraph::engine::summarizeProjectInstrumentsForBackend(
        gState.project,
        emptyCatalog,
        musicgraph::engine::AudioBackendKind::Win32Preview);
}

musicgraph::Clip* currentTrackClip() {
    auto clip = std::find_if(gState.project.clips.begin(), gState.project.clips.end(), [](const musicgraph::Clip& candidate) {
        return candidate.sectionId == gState.currentSectionId && candidate.trackId == gState.currentTrackId;
    });
    return clip == gState.project.clips.end() ? nullptr : &*clip;
}

std::vector<musicgraph::NoteEvent*> currentTrackNotes() {
    std::vector<musicgraph::NoteEvent*> notes;
    for (auto& clip : gState.project.clips) {
        if (clip.sectionId != gState.currentSectionId || clip.trackId != gState.currentTrackId) {
            continue;
        }
        for (auto& note : clip.notes) {
            notes.push_back(&note);
        }
    }
    std::sort(notes.begin(), notes.end(), [](const musicgraph::NoteEvent* left, const musicgraph::NoteEvent* right) {
        if (left->startBeat != right->startBeat) {
            return left->startBeat < right->startBeat;
        }
        if (left->pitch != right->pitch) {
            return left->pitch < right->pitch;
        }
        return left->id < right->id;
    });
    return notes;
}

void clearCommittedNoteSelection() {
    gState.selectedCommittedNoteId.clear();
}

musicgraph::NoteEvent* selectedCommittedNote() {
    if (gState.selectedCommittedNoteId.empty()) {
        return nullptr;
    }
    auto notes = currentTrackNotes();
    auto note = std::find_if(notes.begin(), notes.end(), [](const musicgraph::NoteEvent* candidate) {
        return candidate->id == gState.selectedCommittedNoteId;
    });
    return note == notes.end() ? nullptr : *note;
}

musicgraph::NoteEvent* ensureCommittedNoteSelection() {
    auto notes = currentTrackNotes();
    if (notes.empty()) {
        clearCommittedNoteSelection();
        return nullptr;
    }
    if (auto* note = selectedCommittedNote()) {
        return note;
    }
    gState.selectedCommittedNoteId = notes.front()->id;
    return notes.front();
}

std::wstring committedNoteSelectionText() {
    auto notes = currentTrackNotes();
    if (notes.empty()) {
        return L"none";
    }
    auto selected = std::find_if(notes.begin(), notes.end(), [](const musicgraph::NoteEvent* candidate) {
        return candidate->id == gState.selectedCommittedNoteId;
    });
    if (selected == notes.end()) {
        return L"none/" + std::to_wstring(notes.size());
    }
    std::size_t index = static_cast<std::size_t>(selected - notes.begin());
    return std::to_wstring(index + 1) + L"/" + std::to_wstring(notes.size());
}

std::string joinStrings(const std::vector<std::string>& values, const char* delimiter) {
    std::ostringstream text;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i > 0) {
            text << delimiter;
        }
        text << values[i];
    }
    return text.str();
}

std::string gridLabel(double gridSize) {
    if (std::abs(gridSize - 1.0) < 0.000001) {
        return "1/4";
    }
    if (std::abs(gridSize - 0.5) < 0.000001) {
        return "1/8";
    }
    if (std::abs(gridSize - 0.25) < 0.000001) {
        return "1/16";
    }
    if (std::abs(gridSize - 0.125) < 0.000001) {
        return "1/32";
    }
    std::ostringstream text;
    text << gridSize << " beat";
    return text.str();
}

bool roleAssetMatches(const musicgraph::CatalogSectionPreview& section, const std::string& role) {
    if (role.empty()) {
        return true;
    }
    return std::any_of(section.roleAssetLabels.begin(), section.roleAssetLabels.end(), [&](const std::string& label) {
        return label == role || label.find(role) != std::string::npos;
    });
}

struct CatalogBrowserItem {
    const musicgraph::CatalogSongPreview* song = nullptr;
    const musicgraph::CatalogSectionPreview* section = nullptr;
};

std::vector<CatalogBrowserItem> catalogBrowserItems() {
    std::vector<CatalogBrowserItem> relevant;
    std::vector<CatalogBrowserItem> fallback;
    if (!gState.catalogLoaded) {
        return relevant;
    }

    const std::string purpose = currentSectionPurpose();
    const std::string role = currentTrackRole();
    for (const auto& song : gState.catalog.songs) {
        for (const auto& section : song.sectionPlans) {
            CatalogBrowserItem item{&song, &section};
            fallback.push_back(item);
            bool purposeMatches = purpose.empty() || section.sectionPurpose == purpose;
            if (purposeMatches && roleAssetMatches(section, role)) {
                relevant.push_back(item);
            }
        }
    }
    return relevant.empty() ? fallback : relevant;
}

void loadCatalogPreview() {
    std::string payload = readTextFile("catalog.json");
    std::string source = "catalog.json";
    if (payload.empty()) {
        payload = readTextFile("heuristic_exports/index.json");
        source = "heuristic_exports/index.json";
    }
    if (payload.empty()) {
        gState.catalogLoaded = false;
        return;
    }

    try {
        gState.catalog = musicgraph::parseCatalogPreviewJson(payload);
        if (gState.catalog.source.empty()) {
            gState.catalog.source = source;
        }
        gState.catalogLoaded = true;
        gState.catalogBrowseIndex = 0;
    } catch (const std::exception&) {
        gState.catalogLoaded = false;
        gState.catalogBrowseIndex = 0;
    }
}

void loadInstrumentCatalogPreview() {
    std::string payload = readTextFile("instrument-catalog.json");
    if (payload.empty()) {
        gState.instrumentCatalogLoaded = false;
        return;
    }

    try {
        gState.instrumentCatalog = musicgraph::parseInstrumentCatalogJson(payload);
        gState.instrumentCatalogLoaded = true;
    } catch (const std::exception&) {
        gState.instrumentCatalogLoaded = false;
    }
}

std::wstring catalogSummaryText() {
    if (!gState.catalogLoaded) {
        return L"catalog: not loaded; generate catalog.json or run from repo root to inspect heuristic_exports/index.json";
    }

    const auto& summary = gState.catalog.summary;
    std::ostringstream text;
    text << "catalog: " << summary.songs << " songs";
    if (summary.sections > 0) {
        text << " / " << summary.sections << " sections";
    }
    text << " / " << summary.patterns << " patterns / " << summary.relationships << " relationships / "
         << summary.collections << " collections";

    std::string purposes = topFacetText(gState.catalog.sectionPurposes, 2);
    if (!purposes.empty()) {
        text << " | purposes " << purposes;
    }
    std::string relationships = topFacetText(gState.catalog.relationshipTypes, 2);
    if (!relationships.empty()) {
        text << " | edges " << relationships;
    }
    std::string songs = topCatalogSongLabels(gState.catalog.songs, 2);
    if (!songs.empty()) {
        text << " | songs " << songs;
    }
    return widen(text.str());
}

std::wstring instrumentCatalogSummaryText() {
    if (!gState.instrumentCatalogLoaded) {
        auto backend = currentPreviewBackendSummary();
        return std::wstring(L"instruments: built-in preview only; run scan_instruments.py to create instrument-catalog.json")
            + L" | backend audible " + std::to_wstring(backend.audibleTracks) + L"/" + std::to_wstring(backend.totalTracks)
            + L" | backend " + previewDescriptionForTrack(gState.currentTrackId);
    }

    const auto& summary = gState.instrumentCatalog.summary;
    std::ostringstream text;
    text << "instruments: " << summary.total << " total"
         << " / built-in " << summary.builtin
         << " / VST3 " << summary.vst3
         << " / SF2 " << summary.sf2;
    int sf2PresetTotal = 0;
    for (const auto& instrument : gState.instrumentCatalog.instruments) {
        sf2PresetTotal += instrument.sf2PresetCount;
    }
    if (sf2PresetTotal > 0) {
        text << " / SF2 presets " << sf2PresetTotal;
    }
    auto backend = currentPreviewBackendSummary();
    text << " | backend audible " << backend.audibleTracks << "/" << backend.totalTracks;
    if (backend.fallbackTracks > 0) {
        text << " fallback " << backend.fallbackTracks;
    }
    if (backend.unavailableTracks > 0) {
        text << " unavailable " << backend.unavailableTracks;
    }
    if (!gState.project.tracks.empty()) {
        auto track = std::find_if(gState.project.tracks.begin(), gState.project.tracks.end(), [](const musicgraph::InstrumentRoleTrack& candidate) {
            return candidate.id == gState.currentTrackId;
        });
        if (track != gState.project.tracks.end()) {
            text << " | selected slot " << track->instrumentSlotId;
            auto resolution = currentPreviewResolutionForTrack(track->id);
            text << " | backend " << renderModeText(resolution.renderMode);
            if (!resolution.detail.empty()) {
                text << " - " << resolution.detail;
            }
        }
    }
    if (!gState.instrumentCatalog.instruments.empty()) {
        const auto& first = gState.instrumentCatalog.instruments.front();
        text << " | first " << first.kind << ":" << first.name;
        if (first.kind == "sf2" && first.sf2PresetCount > 0 && !first.sf2Presets.empty()) {
            text << " presets " << first.sf2PresetCount << " first " << first.sf2Presets.front().name;
        }
    }
    return widen(text.str());
}

std::wstring catalogDetailText() {
    if (!gState.catalogLoaded) {
        return L"catalog detail: no imported song/section plans loaded";
    }
    auto items = catalogBrowserItems();
    if (items.empty()) {
        return L"catalog detail: no section plans available in loaded catalog";
    }
    std::size_t index = gState.catalogBrowseIndex % items.size();
    const auto& item = items[index];
    const auto* song = item.song;
    const auto* section = item.section;
    std::ostringstream text;
    text << "catalog detail " << (index + 1) << "/" << items.size() << ": "
         << (song->label.empty() ? song->songId : song->label)
         << " -> " << (section->name.empty() ? section->id : section->name);
    if (!section->sectionPurpose.empty()) {
        text << " purpose " << section->sectionPurpose;
    }
    if (!section->sectionSkeletonId.empty()) {
        text << " skeleton " << section->sectionSkeletonId;
    }
    if (!section->roleAssetLabels.empty()) {
        text << " roles " << joinStrings(section->roleAssetLabels, ",");
    }
    if (!song->patternDetails.empty()) {
        const auto& pattern = song->patternDetails.front();
        text << " | patterns " << song->patternDetails.size();
        if (!pattern.primitiveType.empty()) {
            text << " first " << pattern.primitiveType;
        }
        if (pattern.harmonicNoteCount > 0) {
            text << " pc " << pattern.strongestPitchClass << "/" << pattern.bassPitchClass;
        }
    }
    if (!song->patternInstanceDetails.empty()) {
        text << " | instances " << song->patternInstanceDetails.size();
    }
    if (!song->relationshipEdges.empty()) {
        const auto& edge = song->relationshipEdges.front();
        text << " | edges " << song->relationshipEdges.size();
        if (!edge.edgeType.empty()) {
            text << " first " << edge.edgeType;
        }
    }
    if (!song->sourceSettingsRefs.empty()) {
        const auto& source = song->sourceSettingsRefs.front();
        text << " | source " << source.settingsPath;
        if (source.patternCount > 0) {
            text << " (" << source.patternCount << " patterns)";
        }
    }
    return widen(text.str());
}

bool proposalActionable(const musicgraph::Proposal& proposal) {
    return proposal.status == musicgraph::ProposalStatus::Pending
        || proposal.status == musicgraph::ProposalStatus::Auditioned;
}

bool proposalTargetsCurrentTrack(const musicgraph::Proposal& proposal) {
    return proposal.sectionId == gState.currentSectionId
        && proposal.trackId == gState.currentTrackId;
}

std::size_t committedNoteCount() {
    std::size_t count = 0;
    for (const auto& clip : gState.project.clips) {
        count += clip.notes.size();
    }
    return count;
}

std::size_t currentTrackCommittedNoteCount() {
    std::size_t count = 0;
    for (const auto& clip : gState.project.clips) {
        if (clip.sectionId != gState.currentSectionId || clip.trackId != gState.currentTrackId) {
            continue;
        }
        count += clip.notes.size();
    }
    return count;
}

std::size_t pendingProposalCount() {
    return static_cast<std::size_t>(std::count_if(gState.project.proposals.begin(), gState.project.proposals.end(),
        [](const musicgraph::Proposal& proposal) {
            return proposalActionable(proposal) && proposalTargetsCurrentTrack(proposal);
        }));
}

std::string currentProposalId() {
    for (auto proposal = gState.project.proposals.rbegin(); proposal != gState.project.proposals.rend(); ++proposal) {
        if (proposalActionable(*proposal) && proposalTargetsCurrentTrack(*proposal)) {
            return proposal->id;
        }
    }
    return {};
}

musicgraph::Proposal* currentProposal() {
    std::string proposalId = currentProposalId();
    if (proposalId.empty()) {
        return nullptr;
    }
    auto proposal = std::find_if(gState.project.proposals.begin(), gState.project.proposals.end(),
        [&](const musicgraph::Proposal& candidate) {
            return candidate.id == proposalId;
        });
    return proposal == gState.project.proposals.end() ? nullptr : &*proposal;
}

std::size_t normalizedProposalNoteIndex(const musicgraph::Proposal& proposal) {
    if (proposal.notes.empty()) {
        return 0;
    }
    if (gState.selectedProposalId != proposal.id || gState.selectedProposalNoteIndex >= proposal.notes.size()) {
        return 0;
    }
    return gState.selectedProposalNoteIndex;
}

std::size_t ensureProposalNoteSelection(const musicgraph::Proposal& proposal) {
    std::size_t index = normalizedProposalNoteIndex(proposal);
    gState.selectedProposalId = proposal.id;
    gState.selectedProposalNoteIndex = index;
    return index;
}

void clearProposalNoteSelection() {
    gState.selectedProposalId.clear();
    gState.selectedProposalNoteIndex = 0;
}

std::wstring proposalSelectionText() {
    auto proposal = currentProposal();
    if (!proposal || proposal->notes.empty()) {
        return L"none";
    }
    std::size_t index = normalizedProposalNoteIndex(*proposal);
    return std::to_wstring(index + 1) + L"/" + std::to_wstring(proposal->notes.size());
}

std::wstring projectGraphInspectionLine(const musicgraph::ProjectGraphInspection& inspection) {
    return L"project graph: sections "
        + std::to_wstring(inspection.sectionCount)
        + L" / skeletons "
        + std::to_wstring(inspection.subsectionSkeletonCount)
        + L" / tracks "
        + std::to_wstring(inspection.trackCount)
        + L" / clips "
        + std::to_wstring(inspection.clipCount)
        + L" / notes "
        + std::to_wstring(inspection.noteCount)
        + L" / canonical "
        + std::to_wstring(inspection.canonicalPatternCount)
        + L" / instances "
        + std::to_wstring(inspection.patternInstanceCount)
        + L" / proposals "
        + std::to_wstring(inspection.proposalCount);
}

std::wstring currentGraphInspectionLine(const musicgraph::ProjectGraphInspection& inspection) {
    return L"current section: "
        + widen(inspection.currentSectionId)
        + L" "
        + widen(inspection.currentSectionPurpose)
        + L" | skeletons "
        + std::to_wstring(inspection.currentSectionSkeletonCount)
        + L" / tracks "
        + std::to_wstring(inspection.currentSectionTrackCount)
        + L" / clips "
        + std::to_wstring(inspection.currentSectionClipCount)
        + L" / notes "
        + std::to_wstring(inspection.currentSectionNoteCount)
        + L" / instances "
        + std::to_wstring(inspection.currentSectionPatternInstanceCount)
        + L" | track "
        + widen(inspection.currentTrackRole.empty() ? inspection.currentTrackId : inspection.currentTrackRole)
        + L" notes "
        + std::to_wstring(inspection.currentTrackNoteCount)
        + L" | selected note "
        + committedNoteSelectionText()
        + L" instances "
        + std::to_wstring(inspection.currentTrackPatternInstanceCount);
}

std::wstring lineageInspectionLine(const musicgraph::ProjectGraphInspection& inspection) {
    return L"lineage: rep "
        + std::to_wstring(inspection.repetitionEdgeCount)
        + L" / var "
        + std::to_wstring(inspection.variationEdgeCount)
        + L" / rhythm "
        + std::to_wstring(inspection.rhythmicVariationEdgeCount)
        + L" / simpl "
        + std::to_wstring(inspection.simplificationEdgeCount)
        + L" / imported "
        + std::to_wstring(inspection.importedFromEdgeCount)
        + L" / proposal provenance "
        + std::to_wstring(inspection.proposalProvenanceEdgeCount);
}

const musicgraph::Section* currentSection() {
    auto section = std::find_if(gState.project.sections.begin(), gState.project.sections.end(), [](const musicgraph::Section& candidate) {
        return candidate.id == gState.currentSectionId;
    });
    if (section == gState.project.sections.end()) {
        return nullptr;
    }
    return &*section;
}

void updatePlayheadFromTransport() {
    const auto* section = currentSection();
    if (!section || section->loop.endBeat <= section->loop.startBeat) {
        gState.playhead = 0;
        return;
    }
    double loopLength = section->loop.endBeat - section->loop.startBeat;
    double progress = (gState.loopTransport.cursorBeat - section->loop.startBeat) / loopLength;
    gState.playhead = std::clamp(static_cast<int>(std::round(progress * 100.0)), 0, 100);
}

bool sectionExists(const std::string& sectionId) {
    return std::any_of(gState.project.sections.begin(), gState.project.sections.end(), [&](const musicgraph::Section& section) {
        return section.id == sectionId;
    });
}

bool trackExists(const std::string& trackId) {
    return std::any_of(gState.project.tracks.begin(), gState.project.tracks.end(), [&](const musicgraph::InstrumentRoleTrack& track) {
        return track.id == trackId;
    });
}

std::string idSuffix(const std::string& id) {
    auto delimiter = id.find_last_of(':');
    return delimiter == std::string::npos ? id : id.substr(delimiter + 1);
}

bool trackExistsInSection(const std::string& sectionId, const std::string& trackId) {
    return std::any_of(gState.project.tracks.begin(), gState.project.tracks.end(), [&](const musicgraph::InstrumentRoleTrack& track) {
        return track.sectionId == sectionId && track.id == trackId;
    });
}

void validateProposalImportForCurrentSelection(const musicgraph::Proposal& proposal) {
    musicgraph::validatePendingProposalImport(
        gState.project,
        proposal,
        gState.currentSectionId,
        gState.currentTrackId,
        currentTrackRole());
}

std::vector<std::string> trackIdsForSection(const std::string& sectionId) {
    std::vector<std::string> trackIds;
    for (const auto& track : gState.project.tracks) {
        if (track.sectionId == sectionId) {
            trackIds.push_back(track.id);
        }
    }
    return trackIds;
}

std::string defaultTrackForSection(const std::string& sectionId) {
    auto bassTrack = std::find_if(gState.project.tracks.begin(), gState.project.tracks.end(), [&](const musicgraph::InstrumentRoleTrack& track) {
        return track.sectionId == sectionId && track.role == "bass";
    });
    if (bassTrack != gState.project.tracks.end()) {
        return bassTrack->id;
    }
    auto anyTrack = std::find_if(gState.project.tracks.begin(), gState.project.tracks.end(), [&](const musicgraph::InstrumentRoleTrack& track) {
        return track.sectionId == sectionId;
    });
    return anyTrack == gState.project.tracks.end() ? std::string{} : anyTrack->id;
}

void setCurrentSection(const std::string& sectionId) {
    if (!sectionExists(sectionId)) {
        return;
    }
    std::string trackId = defaultTrackForSection(sectionId);
    if (trackId.empty()) {
        return;
    }
    gState.currentSectionId = sectionId;
    gState.currentTrackId = trackId;
    gState.catalogBrowseIndex = 0;
    gState.loopTransportActive = false;
    gState.pendingMonitorNotes.clear();
    clearCommittedNoteSelection();
    clearProposalNoteSelection();
}

void repairCurrentSelection() {
    if (sectionExists(gState.currentSectionId) && trackExistsInSection(gState.currentSectionId, gState.currentTrackId)) {
        return;
    }
    if (!gState.project.sections.empty()) {
        setCurrentSection(gState.project.sections.front().id);
    }
}

void seedPendingProposal() {
    if (!gState.project.proposals.empty()) {
        return;
    }

    musicgraph::Proposal proposal;
    proposal.id = "proposal:checkpoint-bassline";
    proposal.sectionId = "section:a";
    proposal.instrumentRole = "bass";
    proposal.trackId = "track:bass";
    proposal.notes.push_back({"", 43, 88, 1.0, 0.5, "pending_proposal", {"catalog:mmx"}, {}});
    proposal.notes.push_back({"", 45, 82, 1.75, 0.5, "pending_proposal", {"catalog:mmx"}, {}});
    musicgraph::addPendingProposal(gState.project, proposal);
}

void populateMidiDevices(HWND list) {
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    UINT count = midiInGetNumDevs();

    if (count == 0) {
        LRESULT row = SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"No MIDI input devices found"));
        SendMessageW(list, LB_SETITEMDATA, static_cast<WPARAM>(row), static_cast<LPARAM>(-1));
        SendMessageW(list, LB_SETCURSEL, 0, 0);
        return;
    }

    for (UINT i = 0; i < count; ++i) {
        MIDIINCAPSW caps{};
        if (midiInGetDevCapsW(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR) {
            LRESULT row = SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(caps.szPname));
            SendMessageW(list, LB_SETITEMDATA, static_cast<WPARAM>(row), static_cast<LPARAM>(i));
        }
    }
    SendMessageW(list, LB_SETCURSEL, 0, 0);
}

void populateAudioOutputDevices(HWND list) {
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    LRESULT defaultRow = SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Default Windows audio output"));
    SendMessageW(list, LB_SETITEMDATA, static_cast<WPARAM>(defaultRow), static_cast<LPARAM>(-2));

    UINT count = waveOutGetNumDevs();
    for (UINT i = 0; i < count; ++i) {
        WAVEOUTCAPSW caps{};
        if (waveOutGetDevCapsW(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR) {
            LRESULT row = SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(caps.szPname));
            SendMessageW(list, LB_SETITEMDATA, static_cast<WPARAM>(row), static_cast<LPARAM>(i));
        }
    }
    SendMessageW(list, LB_SETCURSEL, 0, 0);
}

void closeMidiInput() {
    if (!gState.midiInputOpen || gState.midiInput == nullptr) {
        return;
    }

    midiInStop(gState.midiInput);
    midiInReset(gState.midiInput);
    midiInClose(gState.midiInput);
    gState.midiInput = nullptr;
    gState.midiInputOpen = false;
    gState.activeMidiNotes.clear();
}

double midiTimestampToBeat(DWORD timestampMs) {
    double beatsPerMs = kCheckpointBeatsPerMinute / 60000.0;
    return static_cast<double>(timestampMs) * beatsPerMs;
}

double currentRecordingBeat(DWORD timestampMs) {
    if (gState.loopTransportActive) {
        return gState.loopTransport.absoluteBeat;
    }
    double beat = midiTimestampToBeat(timestampMs);
    if (const auto* section = currentSection()) {
        beat += section->loop.startBeat;
    }
    return beat;
}

bool selectedMidiDeviceId(UINT& deviceId) {
    LRESULT selected = SendMessageW(gState.midiList, LB_GETCURSEL, 0, 0);
    if (selected == LB_ERR) {
        return false;
    }
    LRESULT itemData = SendMessageW(gState.midiList, LB_GETITEMDATA, static_cast<WPARAM>(selected), 0);
    if (itemData == LB_ERR || itemData < 0) {
        return false;
    }
    deviceId = static_cast<UINT>(itemData);
    return true;
}

bool selectedAudioOutputDeviceId(UINT& deviceId) {
    LRESULT selected = SendMessageW(gState.audioOutputList, LB_GETCURSEL, 0, 0);
    if (selected == LB_ERR) {
        return false;
    }
    LRESULT itemData = SendMessageW(gState.audioOutputList, LB_GETITEMDATA, static_cast<WPARAM>(selected), 0);
    if (itemData == LB_ERR) {
        return false;
    }
    if (itemData == -2) {
        deviceId = WAVE_MAPPER;
        return true;
    }
    if (itemData < 0) {
        return false;
    }
    deviceId = static_cast<UINT>(itemData);
    return true;
}

void CALLBACK midiInputCallback(HMIDIIN, UINT message, DWORD_PTR instance, DWORD_PTR param1, DWORD_PTR param2) {
    if (message != MIM_DATA) {
        return;
    }

    HWND window = reinterpret_cast<HWND>(instance);
    if (window != nullptr) {
        PostMessageW(window, kMidiDataMessage, static_cast<WPARAM>(param2), static_cast<LPARAM>(param1));
    }
}

void armSelectedMidiInput(HWND window) {
    UINT deviceId = 0;
    if (!selectedMidiDeviceId(deviceId)) {
        gState.status = L"No MIDI input device selected; simulated checkpoint note recorded instead.";
        try {
            musicgraph::captureUndoState(gState.history, gState.project);
            const auto* section = currentSection();
            if (!section) {
                throw std::runtime_error("current section not found");
            }
            musicgraph::NoteEvent note;
            if (gState.loopTransportActive) {
                note = musicgraph::recordLoopTransportMidiNote(
                    gState.project,
                    gState.loopTransport,
                    40,
                    92,
                    gState.loopTransport.absoluteBeat + 0.01,
                    gState.loopTransport.absoluteBeat + 0.37);
            } else {
                note = musicgraph::recordQuantizedMidiNote(gState.project, gState.currentSectionId, gState.currentTrackId,
                    40, 92, section->loop.startBeat + 1.01, section->loop.startBeat + 1.37, gState.currentGridSize);
            }
            gState.selectedCommittedNoteId = note.id;
            gState.status += L" Beat " + std::to_wstring(note.startBeat) + L".";
        } catch (const std::exception& error) {
            gState.status = L"Record failed: " + widen(error.what());
        }
        InvalidateRect(window, nullptr, FALSE);
        return;
    }

    closeMidiInput();
    MMRESULT opened = midiInOpen(&gState.midiInput, deviceId,
        reinterpret_cast<DWORD_PTR>(midiInputCallback), reinterpret_cast<DWORD_PTR>(window), CALLBACK_FUNCTION);
    if (opened != MMSYSERR_NOERROR) {
        gState.midiInput = nullptr;
        gState.midiInputOpen = false;
        gState.status = L"Could not open selected MIDI input device.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }

    gState.midiInputOpen = true;
    MMRESULT started = midiInStart(gState.midiInput);
    if (started != MMSYSERR_NOERROR) {
        closeMidiInput();
        gState.status = L"Could not start selected MIDI input device.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }

    gState.status = L"MIDI input armed. Play a note; note-off commits to grid " + widen(gridLabel(gState.currentGridSize)) + L".";
    InvalidateRect(window, nullptr, FALSE);
}

void layout(HWND window) {
    RECT client{};
    GetClientRect(window, &client);
    int clientWidth = static_cast<int>(client.right - client.left);
    int clientHeight = static_cast<int>(client.bottom - client.top);
    MoveWindow(gState.proposalPromptEdit, 44, 148, clientWidth - 88, 26, TRUE);
    int availableListWidth = std::max(240, clientWidth - 88);
    int listWidth = std::max(120, (availableListWidth - 12) / 2);
    int audioListWidth = std::max(120, availableListWidth - listWidth - 12);
    MoveWindow(gState.midiList, 44, 200, listWidth, 54, TRUE);
    MoveWindow(gState.audioOutputList, 56 + listWidth, 200, audioListWidth, 54, TRUE);
    int topRow = clientHeight - 120;
    int bottomRow = clientHeight - 78;
    constexpr int width = 72;
    constexpr int gap = 4;
    auto x = [&](int index) { return 44 + index * (width + gap); };
    MoveWindow(gState.playToneButton, x(0), topRow, width, 34, TRUE);
    MoveWindow(gState.playLoopButton, x(1), topRow, width, 34, TRUE);
    MoveWindow(gState.recordNoteButton, x(2), topRow, width, 34, TRUE);
    MoveWindow(gState.addSectionButton, x(3), topRow, width, 34, TRUE);
    MoveWindow(gState.tightenLoopButton, x(4), topRow, width, 34, TRUE);
    MoveWindow(gState.editNoteButton, x(5), topRow, width, 34, TRUE);
    MoveWindow(gState.deleteNoteButton, x(6), topRow, width, 34, TRUE);
    MoveWindow(gState.loadProposalButton, x(7), topRow, width, 34, TRUE);
    MoveWindow(gState.editProposalButton, x(8), topRow, width, 34, TRUE);
    MoveWindow(gState.auditionProposalButton, x(9), topRow, width, 34, TRUE);
    MoveWindow(gState.selectGridButton, x(10), topRow, width, 34, TRUE);
    MoveWindow(gState.selectProposalNoteButton, x(11), topRow, width, 34, TRUE);
    MoveWindow(gState.exportMidiButton, x(12), topRow, width, 34, TRUE);
    MoveWindow(gState.createTakeLaneButton, x(13), topRow, width, 34, TRUE);
    MoveWindow(gState.selectInstrumentButton, x(14), topRow, width, 34, TRUE);
    MoveWindow(gState.partialAcceptProposalButton, x(0), bottomRow, width, 34, TRUE);
    MoveWindow(gState.acceptProposalButton, x(1), bottomRow, width, 34, TRUE);
    MoveWindow(gState.rejectProposalButton, x(2), bottomRow, width, 34, TRUE);
    MoveWindow(gState.validateGraphButton, x(3), bottomRow, width, 34, TRUE);
    MoveWindow(gState.saveProjectButton, x(4), bottomRow, width, 34, TRUE);
    MoveWindow(gState.loadProjectButton, x(5), bottomRow, width, 34, TRUE);
    MoveWindow(gState.undoButton, x(6), bottomRow, width, 34, TRUE);
    MoveWindow(gState.redoButton, x(7), bottomRow, width, 34, TRUE);
    MoveWindow(gState.exportContextButton, x(8), bottomRow, width, 34, TRUE);
    MoveWindow(gState.selectSectionButton, x(9), bottomRow, width, 34, TRUE);
    MoveWindow(gState.selectTrackButton, x(10), bottomRow, width, 34, TRUE);
    MoveWindow(gState.selectCatalogItemButton, x(11), bottomRow, width, 34, TRUE);
    MoveWindow(gState.promoteClipButton, x(12), bottomRow, width, 34, TRUE);
    MoveWindow(gState.importProjectGraphButton, x(13), bottomRow, width, 34, TRUE);
    MoveWindow(gState.selectCommittedNoteButton, x(14), bottomRow, width, 34, TRUE);
}

void paint(HWND window, HDC dc) {
    RECT client{};
    GetClientRect(window, &client);
    fillRect(dc, client, rgb(17, 20, 23));

    HFONT titleFont = makeFont(24, FW_SEMIBOLD);
    HFONT bodyFont = makeFont(11, FW_NORMAL);
    HFONT labelFont = makeFont(10, FW_SEMIBOLD);

    RECT title{40, 28, client.right - 40, 64};
    drawTextLine(dc, titleFont, L"MusicGraphDAW", title, rgb(240, 244, 244), DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    RECT subtitle{42, 66, client.right - 42, 98};
    drawTextLine(dc, bodyFont, L"Native validation checkpoint: physical MIDI capture, loop section, proposal acceptance, project persistence.", subtitle, rgb(166, 178, 184), DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    RECT panel{32, 118, client.right - 32, client.bottom - 32};
    drawPanel(dc, panel);

    RECT promptLabel{44, 126, client.right - 44, 146};
    drawTextLine(dc, labelFont, L"Codex proposal prompt", promptLabel, rgb(203, 213, 218), DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    RECT midiLabel{44, 178, client.right - 44, 198};
    RECT audioLabel{client.right / 2 + 6, 178, client.right - 44, 198};
    midiLabel.right = client.right / 2 - 6;
    drawTextLine(dc, labelFont, L"MIDI input devices", midiLabel, rgb(203, 213, 218), DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    drawTextLine(dc, labelFont, L"Audio output devices", audioLabel, rgb(203, 213, 218), DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    RECT graphRect{44, 270, client.right - 44, 408};
    drawPanel(dc, graphRect);
    auto inspection = musicgraph::inspectProjectGraph(gState.project, gState.currentSectionId, gState.currentTrackId);
    RECT graphText{graphRect.left + 16, graphRect.top + 10, graphRect.right - 16, graphRect.top + 38};
    std::wstring graphSummary = L"selection: complete_song -> ordered sections -> "
        + widen(gState.currentSectionId)
        + L" / "
        + widen(gState.currentTrackId)
        + L" | track notes: "
        + std::to_wstring(currentTrackCommittedNoteCount())
        + L" / total notes: "
        + std::to_wstring(committedNoteCount())
        + L" | sections: "
        + std::to_wstring(gState.project.sections.size())
        + L" | patterns: "
        + std::to_wstring(gState.project.canonicalPatterns.size())
        + L" | pending proposals: "
        + std::to_wstring(pendingProposalCount())
        + L" | grid: "
        + widen(gridLabel(gState.currentGridSize))
        + L" | proposal note: "
        + proposalSelectionText();
    drawTextLine(dc, bodyFont, graphSummary, graphText, rgb(220, 228, 229), DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    RECT projectGraphText{graphRect.left + 16, graphRect.top + 38, graphRect.right - 16, graphRect.top + 64};
    drawTextLine(dc, bodyFont, projectGraphInspectionLine(inspection), projectGraphText, rgb(186, 221, 215), DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    RECT currentGraphText{graphRect.left + 16, graphRect.top + 64, graphRect.right - 16, graphRect.top + 90};
    drawTextLine(dc, bodyFont, currentGraphInspectionLine(inspection), currentGraphText, rgb(210, 219, 222), DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    RECT lineageGraphText{graphRect.left + 16, graphRect.top + 90, graphRect.right - 16, graphRect.top + 116};
    drawTextLine(dc, bodyFont, lineageInspectionLine(inspection), lineageGraphText, rgb(236, 211, 118), DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    RECT catalogText{graphRect.left + 16, graphRect.top + 116, graphRect.right - 16, graphRect.top + 138};
    drawTextLine(dc, bodyFont, catalogSummaryText(), catalogText, rgb(185, 202, 205), DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    RECT instrumentText{graphRect.left + 16, graphRect.top + 138, graphRect.right - 16, graphRect.top + 160};
    drawTextLine(dc, bodyFont, instrumentCatalogSummaryText(), instrumentText, rgb(190, 213, 238), DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    RECT catalogDetail{graphRect.left + 16, graphRect.top + 160, graphRect.right - 16, graphRect.bottom - 8};
    drawTextLine(dc, bodyFont, catalogDetailText(), catalogDetail, rgb(236, 211, 118), DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

    RECT timeline{44, 420, client.right - 44, 468};
    drawPanel(dc, timeline);
    RECT rail{timeline.left + 18, timeline.top + 22, timeline.right - 18, timeline.top + 32};
    fillRect(dc, rail, rgb(68, 76, 82));
    int width = rail.right - rail.left;
    RECT active{rail.left, rail.top, rail.left + (width * gState.playhead / 100), rail.bottom};
    fillRect(dc, active, rgb(75, 184, 143));
    const auto* selectedSection = currentSection();
    double selectedLoopStart = selectedSection ? selectedSection->loop.startBeat : 0.0;
    double selectedLoopLength = selectedSection ? std::max(0.25, selectedSection->loop.endBeat - selectedSection->loop.startBeat) : 4.0;
    for (const auto& clip : gState.project.clips) {
        if (clip.sectionId != gState.currentSectionId || clip.trackId != gState.currentTrackId) {
            continue;
        }
        for (const auto& note : clip.notes) {
            int left = rail.left + static_cast<int>(((note.startBeat - selectedLoopStart) / selectedLoopLength) * width);
            int right = rail.left + static_cast<int>(((note.startBeat + note.durationBeats - selectedLoopStart) / selectedLoopLength) * width);
            bool selected = note.id == gState.selectedCommittedNoteId;
            RECT noteRect{left, selected ? timeline.top + 10 : timeline.top + 12, std::max(left + 3, right), selected ? timeline.top + 22 : timeline.top + 20};
            fillRect(dc, noteRect, selected ? rgb(105, 218, 246) : rgb(79, 191, 142));
        }
    }
    for (const auto& proposal : gState.project.proposals) {
        if (!proposalActionable(proposal) || !proposalTargetsCurrentTrack(proposal)) {
            continue;
        }
        std::size_t selectedProposalNote = normalizedProposalNoteIndex(proposal);
        for (std::size_t noteIndex = 0; noteIndex < proposal.notes.size(); ++noteIndex) {
            const auto& note = proposal.notes[noteIndex];
            int left = rail.left + static_cast<int>(((note.startBeat - selectedLoopStart) / selectedLoopLength) * width);
            int right = rail.left + static_cast<int>(((note.startBeat + note.durationBeats - selectedLoopStart) / selectedLoopLength) * width);
            RECT noteRect{left, timeline.top + 34, std::max(left + 3, right), timeline.top + 42};
            COLORREF color = proposal.id == gState.selectedProposalId && noteIndex == selectedProposalNote
                ? rgb(255, 236, 123)
                : rgb(232, 204, 74);
            fillRect(dc, noteRect, color);
        }
    }

    RECT status{44, 472, client.right - 44, 496};
    drawTextLine(dc, bodyFont, gState.status, status, rgb(216, 225, 226), DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    DeleteObject(titleFont);
    DeleteObject(bodyFont);
    DeleteObject(labelFont);
}

double midiPitchToFrequency(int pitch) {
    return 440.0 * std::pow(2.0, (static_cast<double>(pitch) - 69.0) / 12.0);
}

bool playToneFrequency(double frequency, double durationSeconds, BuiltinPreviewWaveform waveform) {
    constexpr int sampleRate = 44100;
    auto samples = makeToneSamples(frequency, durationSeconds, waveform);
    if (samples.empty()) {
        return false;
    }

    UINT deviceId = WAVE_MAPPER;
    selectedAudioOutputDeviceId(deviceId);

    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 1;
    format.nSamplesPerSec = sampleRate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = static_cast<WORD>(format.nChannels * format.wBitsPerSample / 8);
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;

    HWAVEOUT output = nullptr;
    if (waveOutOpen(&output, deviceId, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        return false;
    }

    WAVEHDR header{};
    header.lpData = reinterpret_cast<LPSTR>(samples.data());
    header.dwBufferLength = static_cast<DWORD>(samples.size() * sizeof(std::int16_t));
    if (waveOutPrepareHeader(output, &header, sizeof(header)) != MMSYSERR_NOERROR) {
        waveOutClose(output);
        return false;
    }
    if (waveOutWrite(output, &header, sizeof(header)) != MMSYSERR_NOERROR) {
        waveOutUnprepareHeader(output, &header, sizeof(header));
        waveOutClose(output);
        return false;
    }

    while ((header.dwFlags & WHDR_DONE) == 0) {
        Sleep(5);
    }
    waveOutUnprepareHeader(output, &header, sizeof(header));
    waveOutClose(output);
    return true;
}

bool playTone() {
    return playToneFrequency(440.0, 0.28, waveformForTrack(gState.currentTrackId));
}

void playScheduledNotes(const std::vector<musicgraph::ScheduledNote>& notes, double maxDurationSeconds) {
    for (const auto& note : notes) {
        double durationSeconds = std::clamp(note.durationBeats * 60.0 / kCheckpointBeatsPerMinute, 0.06, maxDurationSeconds);
        playToneFrequency(midiPitchToFrequency(note.pitch), durationSeconds, waveformForTrack(note.trackId));
    }
}

void playScheduledLoop(HWND window) {
    try {
    if (gState.loopTransportActive) {
        gState.loopTransportActive = false;
        gState.pendingMonitorNotes.clear();
        gState.status = L"Stopped selected section loop transport.";
        InvalidateRect(window, nullptr, FALSE);
        return;
        }

        gState.loopTransport = musicgraph::createLoopTransport(
            gState.project,
            gState.currentSectionId,
            gState.currentTrackId,
            gState.currentGridSize);
        gState.loopTransportActive = true;
        updatePlayheadFromTransport();
        gState.status = L"Started loop transport for " + widen(gState.currentSectionId) + L" / "
            + widen(gState.currentTrackId) + L" at grid " + widen(gridLabel(gState.currentGridSize)) + L" with overdub enabled.";
    } catch (const std::exception& error) {
        gState.loopTransportActive = false;
        gState.pendingMonitorNotes.clear();
        gState.status = L"Loop transport failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void tickLoopTransport(HWND window) {
    try {
        constexpr double timerIntervalMs = 50.0;
        double elapsedBeats = timerIntervalMs * kCheckpointBeatsPerMinute / 60000.0;
        auto advance = musicgraph::advanceLoopTransport(gState.project, gState.loopTransport, elapsedBeats);
        updatePlayheadFromTransport();
        playScheduledNotes(advance.scheduledNotes, 0.16);
        auto dueEnd = std::remove_if(gState.pendingMonitorNotes.begin(), gState.pendingMonitorNotes.end(),
            [&](const PendingMonitorNote& pending) {
                if (pending.note.trackId != gState.loopTransport.trackId) {
                    return true;
                }
                if (pending.note.scheduledAbsoluteBeat > gState.loopTransport.absoluteBeat + musicgraph::kBeatEpsilon) {
                    return false;
                }
                playToneFrequency(midiPitchToFrequency(pending.note.pitch), 0.08, waveformForTrack(pending.note.trackId));
                return true;
            });
        gState.pendingMonitorNotes.erase(dueEnd, gState.pendingMonitorNotes.end());
        if (!advance.scheduledNotes.empty() || advance.wrapped) {
            gState.status = L"Looping " + widen(gState.loopTransport.sectionId) + L" / "
                + widen(gState.loopTransport.trackId) + L" at beat " + std::to_wstring(advance.currentBeat)
                + L"; scheduled " + std::to_wstring(advance.scheduledNotes.size()) + L" note(s).";
        }
    } catch (const std::exception& error) {
        gState.loopTransportActive = false;
        gState.pendingMonitorNotes.clear();
        gState.status = L"Loop transport stopped: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void validateGraph(HWND window) {
    auto issues = musicgraph::validateProjectState(gState.project);
    gState.status = issues.empty()
        ? L"Project graph valid: complete_song root, loop section, role track, proposal provenance."
        : L"Project graph failed validation: " + widen(issues.front().message);
    InvalidateRect(window, nullptr, FALSE);
}

void recordCheckpointNote(HWND window) {
    armSelectedMidiInput(window);
}

void addCheckpointSection(HWND window) {
    try {
        musicgraph::captureUndoState(gState.history, gState.project);
        if (!sectionExists("section:b")) {
            musicgraph::addSectionToProject(gState.project, {"section:b", "Part B", "return", {4.0, 8.0}});
            musicgraph::addRoleTrackToSection(gState.project, "section:b", "skeleton:b:loop", "loop",
                {"track:bass:b", "section:b", "bass", "instrument:builtin:sine"},
                {"clip:bass:b", "section:b", "track:bass:b", {}});
        }
        setCurrentSection("section:b");
        gState.status = L"Added/selected section:b with its own bass role track and loop [4,8).";
    } catch (const std::exception& error) {
        gState.status = L"Add section failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void tightenCheckpointLoop(HWND window) {
    try {
        musicgraph::captureUndoState(gState.history, gState.project);
        const auto* section = currentSection();
        if (!section) {
            throw std::runtime_error("current section not found");
        }
        musicgraph::updateSectionLoop(gState.project, gState.currentSectionId, {section->loop.startBeat, section->loop.startBeat + 2.0});
        gState.status = L"Updated " + widen(gState.currentSectionId) + L" loop bounds to a two-beat range.";
    } catch (const std::exception& error) {
        gState.status = L"Update loop failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void handleMidiData(HWND window, DWORD packedMessage, DWORD timestampMs) {
    int status = static_cast<int>(packedMessage & 0xff);
    int messageType = status & 0xf0;
    int pitch = static_cast<int>((packedMessage >> 8) & 0xff);
    int velocity = static_cast<int>((packedMessage >> 16) & 0xff);
    double beat = currentRecordingBeat(timestampMs);

    if (messageType == 0x90 && velocity > 0) {
        try {
            musicgraph::captureUndoState(gState.history, gState.project);
            auto rawEvent = musicgraph::captureRawPerformanceEvent(gState.project, "note_on", beat, pitch, velocity);
            gState.activeMidiNotes[pitch] = ActiveMidiNote{pitch, velocity, beat, rawEvent.id, gState.loopTransportActive};
            if (gState.loopTransportActive) {
                auto monitor = musicgraph::scheduleQuantizedMonitorNote(gState.project, gState.loopTransport, pitch, velocity, beat);
                gState.pendingMonitorNotes.push_back({monitor});
            }
            gState.status = gState.loopTransportActive
                ? L"Raw MIDI overdub note-on captured; monitor scheduled at beat "
                    + std::to_wstring(gState.pendingMonitorNotes.back().note.scheduledBeat) + L"."
                : L"Raw MIDI note-on captured immediately: pitch " + std::to_wstring(pitch) + L".";
        } catch (const std::exception& error) {
            gState.status = L"MIDI note-on capture failed: " + widen(error.what());
        }
        InvalidateRect(window, nullptr, FALSE);
        return;
    }

    bool isNoteOff = messageType == 0x80 || (messageType == 0x90 && velocity == 0);
    if (!isNoteOff) {
        return;
    }

    auto active = gState.activeMidiNotes.find(pitch);
    if (active == gState.activeMidiNotes.end()) {
        return;
    }

    try {
        musicgraph::captureUndoState(gState.history, gState.project);
        auto rawOffEvent = musicgraph::captureRawPerformanceEvent(gState.project, "note_off", beat, active->second.pitch, 0);
        musicgraph::NoteEvent note;
        if (active->second.fromLoopTransport && gState.loopTransportActive) {
            note = musicgraph::recordQuantizedMidiNoteFromRawEvents(
                gState.project,
                gState.loopTransport.sectionId,
                gState.loopTransport.trackId,
                active->second.pitch,
                active->second.velocity,
                active->second.rawNoteOnEventId,
                rawOffEvent.id,
                gState.loopTransport.gridSize);
            gState.status = L"MIDI overdub committed at beat " + std::to_wstring(note.startBeat)
                + L" on " + widen(gState.currentTrackId) + L".";
        } else {
            note = musicgraph::recordQuantizedMidiNoteFromRawEvents(
                gState.project,
                gState.currentSectionId,
                gState.currentTrackId,
                active->second.pitch,
                active->second.velocity,
                active->second.rawNoteOnEventId,
                rawOffEvent.id,
                gState.currentGridSize);
            gState.status = L"MIDI note committed at beat " + std::to_wstring(note.startBeat)
                + L" on grid " + widen(gridLabel(gState.currentGridSize)) + L" with raw-event provenance.";
        }
        gState.selectedCommittedNoteId = note.id;
        gState.activeMidiNotes.erase(active);
    } catch (const std::exception& error) {
        gState.status = L"MIDI record failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void selectNextCommittedNote(HWND window) {
    auto notes = currentTrackNotes();
    if (notes.empty()) {
        clearCommittedNoteSelection();
        gState.status = L"No committed notes on the selected role track.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }

    auto current = std::find_if(notes.begin(), notes.end(), [](const musicgraph::NoteEvent* candidate) {
        return candidate->id == gState.selectedCommittedNoteId;
    });
    if (current == notes.end() || ++current == notes.end()) {
        current = notes.begin();
    }
    gState.selectedCommittedNoteId = (*current)->id;
    gState.status = L"Selected committed note " + committedNoteSelectionText()
        + L" pitch " + std::to_wstring((*current)->pitch)
        + L" at beat " + std::to_wstring((*current)->startBeat) + L".";
    InvalidateRect(window, nullptr, FALSE);
}

void editSelectedCommittedNote(HWND window) {
    auto note = ensureCommittedNoteSelection();
    if (!note) {
        gState.status = L"No committed note to edit.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }
    std::string noteId = note->id;
    int semitones = note->pitch <= 115 ? 12 : -12;

    try {
        musicgraph::captureUndoState(gState.history, gState.project);
        musicgraph::transposeNoteEvents(gState.project, {noteId}, semitones);
        gState.selectedCommittedNoteId = noteId;
        gState.status = L"Transposed selected committed note " + committedNoteSelectionText() + L" by one octave.";
    } catch (const std::exception& error) {
        gState.status = L"Edit note failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void deleteSelectedCommittedNote(HWND window) {
    auto note = ensureCommittedNoteSelection();
    if (!note) {
        gState.status = L"No committed note to delete.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }
    std::string noteId = note->id;

    try {
        musicgraph::captureUndoState(gState.history, gState.project);
        musicgraph::deleteNoteEvents(gState.project, {noteId});
        clearCommittedNoteSelection();
        ensureCommittedNoteSelection();
        gState.status = L"Deleted selected committed note. Selected note " + committedNoteSelectionText() + L".";
    } catch (const std::exception& error) {
        gState.status = L"Delete note failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void moveSelectedCommittedNote(HWND window, double deltaBeats) {
    auto note = ensureCommittedNoteSelection();
    if (!note) {
        gState.status = L"No committed note to move.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }
    std::string noteId = note->id;
    try {
        musicgraph::captureUndoState(gState.history, gState.project);
        musicgraph::moveNoteEvents(gState.project, {noteId}, deltaBeats);
        gState.selectedCommittedNoteId = noteId;
        gState.status = L"Moved selected committed note " + committedNoteSelectionText()
            + L" by " + widen(std::to_string(deltaBeats)) + L" beat(s).";
    } catch (const std::exception& error) {
        gState.status = L"Move note failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void resizeSelectedCommittedNote(HWND window, double deltaBeats) {
    auto note = ensureCommittedNoteSelection();
    if (!note) {
        gState.status = L"No committed note to resize.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }
    std::string noteId = note->id;
    try {
        musicgraph::captureUndoState(gState.history, gState.project);
        musicgraph::resizeNoteEvents(gState.project, {noteId}, deltaBeats);
        gState.selectedCommittedNoteId = noteId;
        gState.status = L"Resized selected committed note " + committedNoteSelectionText()
            + L" by " + widen(std::to_string(deltaBeats)) + L" beat(s).";
    } catch (const std::exception& error) {
        gState.status = L"Resize note failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void transposeSelectedCommittedNote(HWND window, int semitones) {
    auto note = ensureCommittedNoteSelection();
    if (!note) {
        gState.status = L"No committed note to transpose.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }
    std::string noteId = note->id;
    try {
        musicgraph::captureUndoState(gState.history, gState.project);
        musicgraph::transposeNoteEvents(gState.project, {noteId}, semitones);
        gState.selectedCommittedNoteId = noteId;
        gState.status = L"Transposed selected committed note " + committedNoteSelectionText()
            + L" by " + std::to_wstring(semitones) + L" semitone(s).";
    } catch (const std::exception& error) {
        gState.status = L"Transpose note failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void acceptCheckpointProposal(HWND window) {
    std::string proposalId = currentProposalId();
    if (proposalId.empty()) {
        gState.status = L"No pending or auditioned proposal to accept.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }
    try {
        musicgraph::captureUndoState(gState.history, gState.project);
        auto accepted = musicgraph::acceptProposalIntoProject(gState.project, proposalId);
        if (!accepted.committedNotes.empty()) {
            gState.selectedCommittedNoteId = accepted.committedNotes.front().id;
        }
        clearProposalNoteSelection();
        gState.status = L"Accepted proposal into target track: " + std::to_wstring(accepted.committedNotes.size()) + L" committed note(s).";
    } catch (const std::exception& error) {
        gState.status = L"Accept proposal failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void auditionCheckpointProposal(HWND window) {
    std::string proposalId = currentProposalId();
    if (proposalId.empty()) {
        gState.status = L"No pending proposal to audition.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }
    try {
        musicgraph::captureUndoState(gState.history, gState.project);
        musicgraph::auditionProposal(gState.project, proposalId);
        auto scheduled = musicgraph::scheduledProposalNotesForLoopWindow(gState.project, proposalId, 0.0, 0.0);
        playScheduledNotes(scheduled, 0.28);
        gState.status = L"Auditioned proposal through built-in tone preview: "
            + std::to_wstring(scheduled.size()) + L" yellow note(s), still uncommitted.";
    } catch (const std::exception& error) {
        gState.status = L"Audition proposal failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void partialAcceptCheckpointProposal(HWND window) {
    auto proposal = currentProposal();
    if (!proposal) {
        gState.status = L"No pending or auditioned proposal to partially accept.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }
    try {
        std::size_t selectedNote = ensureProposalNoteSelection(*proposal);
        musicgraph::captureUndoState(gState.history, gState.project);
        auto accepted = musicgraph::acceptProposalNotesIntoProject(gState.project, proposal->id, {selectedNote});
        if (!accepted.committedNotes.empty()) {
            gState.selectedCommittedNoteId = accepted.committedNotes.front().id;
        }
        clearProposalNoteSelection();
        gState.status = L"Partially accepted proposal note " + std::to_wstring(selectedNote + 1)
            + L": " + std::to_wstring(accepted.committedNotes.size()) + L" committed note.";
    } catch (const std::exception& error) {
        gState.status = L"Partial accept failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void editCheckpointProposal(HWND window) {
    auto proposal = currentProposal();
    if (!proposal) {
        gState.status = L"No pending or auditioned proposal to edit.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }
    if (proposal->notes.empty()) {
        gState.status = L"Active proposal has no notes to edit.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }

    try {
        std::vector<musicgraph::NoteEvent> editedNotes = proposal->notes;
        std::size_t selectedNote = ensureProposalNoteSelection(*proposal);
        auto& note = editedNotes[selectedNote];
        note.pitch = note.pitch <= 115 ? note.pitch + 12 : note.pitch - 12;
        note.source = "edited_proposal";
        musicgraph::captureUndoState(gState.history, gState.project);
        musicgraph::replaceProposalNotes(gState.project, proposal->id, editedNotes);
        gState.status = L"Edited active proposal note " + std::to_wstring(selectedNote + 1) + L" pitch. Yellow notes remain pending.";
    } catch (const std::exception& error) {
        gState.status = L"Edit proposal failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void rejectCheckpointProposal(HWND window) {
    std::string proposalId = currentProposalId();
    if (proposalId.empty()) {
        gState.status = L"No pending or auditioned proposal to reject.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }
    try {
        musicgraph::captureUndoState(gState.history, gState.project);
        musicgraph::rejectProposal(gState.project, proposalId);
        clearProposalNoteSelection();
        gState.status = L"Rejected pending proposal. No notes were committed.";
    } catch (const std::exception& error) {
        gState.status = L"Reject proposal failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void loadPendingProposal(HWND window) {
    try {
        std::ifstream file("proposal.pending.json", std::ios::binary);
        if (!file) {
            throw std::runtime_error("could not read proposal.pending.json");
        }
        std::ostringstream buffer;
        buffer << file.rdbuf();
        auto proposal = musicgraph::parseProposalJson(buffer.str());
        validateProposalImportForCurrentSelection(proposal);
        musicgraph::captureUndoState(gState.history, gState.project);
        musicgraph::addPendingProposal(gState.project, proposal);
        gState.status = L"Loaded pending proposal from proposal.pending.json: " + widen(proposal.id) + L".";
    } catch (const std::exception& error) {
        gState.status = L"Load proposal failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void exportProposalContext(HWND window) {
    try {
        updateProposalPromptFromEdit();
        std::string promptOverride = proposalPromptOverride();
        bool usedPromptFile = !promptOverride.empty();
        if (usedPromptFile) {
            gState.proposalPrompt = promptOverride;
        }
        std::string payload = gState.catalogLoaded
            ? musicgraph::serializeProposalContextJson(
                gState.project,
                gState.proposalPrompt,
                gState.currentSectionId,
                gState.currentTrackId,
                gState.catalog)
            : musicgraph::serializeProposalContextJson(
                gState.project,
                gState.proposalPrompt,
                gState.currentSectionId,
                gState.currentTrackId);
        std::ofstream file("proposal-context.json", std::ios::binary);
        file << payload;
        if (!file) {
            throw std::runtime_error("could not write proposal-context.json");
        }
        gState.status = usedPromptFile
            ? L"Exported current section context with proposal.prompt.txt to proposal-context.json."
            : L"Exported current section context and prompt to proposal-context.json.";
    } catch (const std::exception& error) {
        gState.status = L"Export context failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void selectNextSection(HWND window) {
    if (gState.project.sections.empty()) {
        gState.status = L"No sections available.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }
    auto current = std::find_if(gState.project.sections.begin(), gState.project.sections.end(), [](const musicgraph::Section& section) {
        return section.id == gState.currentSectionId;
    });
    if (current == gState.project.sections.end() || ++current == gState.project.sections.end()) {
        current = gState.project.sections.begin();
    }
    setCurrentSection(current->id);
    gState.status = L"Selected current section " + widen(gState.currentSectionId) + L" and track " + widen(gState.currentTrackId) + L".";
    InvalidateRect(window, nullptr, FALSE);
}

void selectNextTrack(HWND window) {
    try {
        if (!sectionExists(gState.currentSectionId)) {
            throw std::runtime_error("current section not found");
        }

        std::string suffix = idSuffix(gState.currentSectionId);
        std::string leadTrackId = "track:lead:" + suffix;
        if (!trackExistsInSection(gState.currentSectionId, leadTrackId)) {
            musicgraph::captureUndoState(gState.history, gState.project);
            musicgraph::addRoleTrackToSection(gState.project, gState.currentSectionId, "skeleton:" + suffix + ":lead", "response",
                {leadTrackId, gState.currentSectionId, "lead", "instrument:builtin:sine"},
                {"clip:lead:" + suffix, gState.currentSectionId, leadTrackId, {}});
            gState.currentTrackId = leadTrackId;
            gState.catalogBrowseIndex = 0;
            gState.loopTransportActive = false;
            gState.pendingMonitorNotes.clear();
            clearCommittedNoteSelection();
            clearProposalNoteSelection();
            gState.status = L"Added/selected lead role track " + widen(gState.currentTrackId) + L" in " + widen(gState.currentSectionId) + L".";
            InvalidateRect(window, nullptr, FALSE);
            return;
        }

        auto trackIds = trackIdsForSection(gState.currentSectionId);
        if (trackIds.empty()) {
            throw std::runtime_error("current section has no tracks");
        }
        auto current = std::find(trackIds.begin(), trackIds.end(), gState.currentTrackId);
        if (current == trackIds.end() || ++current == trackIds.end()) {
            current = trackIds.begin();
        }
        gState.currentTrackId = *current;
        gState.catalogBrowseIndex = 0;
        gState.loopTransportActive = false;
        gState.pendingMonitorNotes.clear();
        clearCommittedNoteSelection();
        clearProposalNoteSelection();
        gState.status = L"Selected current track " + widen(gState.currentTrackId) + L" in " + widen(gState.currentSectionId) + L".";
    } catch (const std::exception& error) {
        gState.status = L"Select track failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void selectNextInstrument(HWND window) {
    try {
        auto track = std::find_if(gState.project.tracks.begin(), gState.project.tracks.end(), [](const musicgraph::InstrumentRoleTrack& candidate) {
            return candidate.id == gState.currentTrackId;
        });
        if (track == gState.project.tracks.end()) {
            throw std::runtime_error("current track not found");
        }

        std::vector<std::string> instrumentIds;
        if (gState.instrumentCatalogLoaded) {
            for (const auto& instrument : gState.instrumentCatalog.instruments) {
                if (instrument.available) {
                    instrumentIds.push_back(instrument.id);
                }
            }
        }
        const bool usingCatalogInstrument = !instrumentIds.empty();
        if (instrumentIds.empty()) {
            instrumentIds = {"instrument:builtin:sine", "instrument:builtin:square"};
        }

        auto current = std::find(instrumentIds.begin(), instrumentIds.end(), track->instrumentSlotId);
        if (current == instrumentIds.end() || ++current == instrumentIds.end()) {
            current = instrumentIds.begin();
        }

        musicgraph::captureUndoState(gState.history, gState.project);
        if (usingCatalogInstrument) {
            musicgraph::assignTrackInstrumentSlot(gState.project, gState.currentTrackId, *current, gState.instrumentCatalog);
        } else {
            musicgraph::assignTrackInstrumentSlot(gState.project, gState.currentTrackId, *current);
        }
        gState.status = L"Assigned " + widen(gState.currentTrackId) + L" to " + widen(*current)
            + L" (" + previewDescriptionForTrack(gState.currentTrackId) + L").";
    } catch (const std::exception& error) {
        gState.status = L"Select instrument failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void selectNextCatalogItem(HWND window) {
    auto items = catalogBrowserItems();
    if (items.empty()) {
        gState.status = L"No catalog section plans available to browse.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }
    gState.catalogBrowseIndex = (gState.catalogBrowseIndex + 1) % items.size();
    const auto& item = items[gState.catalogBrowseIndex];
    gState.status = L"Selected catalog section "
        + widen(item.song->label.empty() ? item.song->songId : item.song->label)
        + L" / "
        + widen(item.section->name.empty() ? item.section->id : item.section->name)
        + L".";
    InvalidateRect(window, nullptr, FALSE);
}

void selectNextGrid(HWND window) {
    const std::vector<double> gridSizes{1.0, 0.5, 0.25, 0.125};
    auto current = std::find_if(gridSizes.begin(), gridSizes.end(), [](double gridSize) {
        return std::abs(gridSize - gState.currentGridSize) < 0.000001;
    });
    if (current == gridSizes.end() || ++current == gridSizes.end()) {
        current = gridSizes.begin();
    }
    gState.currentGridSize = *current;
    if (gState.loopTransportActive) {
        gState.loopTransport.gridSize = gState.currentGridSize;
        gState.pendingMonitorNotes.clear();
    }
    gState.status = L"Selected quantize grid " + widen(gridLabel(gState.currentGridSize)) + L".";
    InvalidateRect(window, nullptr, FALSE);
}

void selectNextProposalNote(HWND window) {
    auto proposal = currentProposal();
    if (!proposal || proposal->notes.empty()) {
        clearProposalNoteSelection();
        gState.status = L"No pending or auditioned proposal note to select.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }
    std::size_t index = ensureProposalNoteSelection(*proposal);
    gState.selectedProposalNoteIndex = (index + 1) % proposal->notes.size();
    const auto& note = proposal->notes[gState.selectedProposalNoteIndex];
    gState.status = L"Selected proposal note "
        + std::to_wstring(gState.selectedProposalNoteIndex + 1)
        + L"/" + std::to_wstring(proposal->notes.size())
        + L": pitch " + std::to_wstring(note.pitch)
        + L" at beat " + std::to_wstring(note.startBeat) + L".";
    InvalidateRect(window, nullptr, FALSE);
}

void promoteCurrentClipToPattern(HWND window) {
    auto clip = currentTrackClip();
    if (!clip) {
        gState.status = L"No current track clip to promote.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }
    if (clip->notes.empty()) {
        gState.status = L"Current track clip has no notes to promote.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }

    try {
        std::string role = currentTrackRole();
        if (role.empty()) {
            role = "role";
        }
        std::size_t nextIndex = gState.project.canonicalPatterns.size() + 1;
        std::string canonicalId = "pattern:user:" + role + ":" + std::to_string(nextIndex);
        std::string instanceId = "pattern-instance:user:" + role + ":" + std::to_string(nextIndex);
        std::string patternName = "User " + role + " idea " + std::to_string(nextIndex);
        musicgraph::captureUndoState(gState.history, gState.project);
        auto instance = musicgraph::promoteClipNotesToCanonicalPattern(
            gState.project,
            clip->id,
            canonicalId,
            instanceId,
            patternName);
        gState.status = L"Promoted current clip to "
            + widen(canonicalId)
            + L" with instance "
            + widen(instance.id)
            + L".";
    } catch (const std::exception& error) {
        gState.status = L"Promote clip failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void createTakeLaneForCurrentClip(HWND window) {
    auto clip = currentTrackClip();
    if (!clip) {
        gState.status = L"No current track clip for a take lane.";
        InvalidateRect(window, nullptr, FALSE);
        return;
    }

    try {
        std::size_t nextIndex = clip->takeLanes.size() + 1;
        std::string takeLaneId = clip->id + ":take:" + std::to_string(nextIndex);
        std::string takeLaneName = "Take " + std::to_string(nextIndex);
        musicgraph::captureUndoState(gState.history, gState.project);
        auto takeLane = musicgraph::createTakeLaneFromClip(gState.project, clip->id, takeLaneId, takeLaneName);
        gState.status = L"Created active take lane "
            + widen(takeLane.id)
            + L" with "
            + std::to_wstring(takeLane.notes.size())
            + L" notes.";
    } catch (const std::exception& error) {
        gState.status = L"Take lane failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void saveCheckpointProject(HWND window) {
    try {
        std::string payload = musicgraph::serializeProjectState(gState.project);
        std::ofstream file("MusicGraphDAW.checkpoint.mgd", std::ios::binary);
        file << payload;
        if (!file) {
            throw std::runtime_error("could not write MusicGraphDAW.checkpoint.mgd");
        }
        gState.status = L"Saved versioned checkpoint project to MusicGraphDAW.checkpoint.mgd.";
    } catch (const std::exception& error) {
        gState.status = L"Save failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void loadCheckpointProject(HWND window) {
    try {
        std::ifstream file("MusicGraphDAW.checkpoint.mgd", std::ios::binary);
        if (!file) {
            throw std::runtime_error("could not read MusicGraphDAW.checkpoint.mgd");
        }
        std::ostringstream buffer;
        buffer << file.rdbuf();
        auto loaded = musicgraph::parseProjectState(buffer.str());
        auto issues = musicgraph::validateProjectState(loaded);
        if (!issues.empty()) {
            throw std::runtime_error("loaded project failed validation: " + issues.front().message);
        }
        gState.project = std::move(loaded);
        gState.history = {};
        repairCurrentSelection();
        gState.loopTransportActive = false;
        gState.pendingMonitorNotes.clear();
        clearCommittedNoteSelection();
        clearProposalNoteSelection();
        gState.status = L"Loaded versioned checkpoint project from MusicGraphDAW.checkpoint.mgd.";
    } catch (const std::exception& error) {
        gState.status = L"Load failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void importProjectGraph(HWND window) {
    try {
        const char* candidates[] = {
            "import.project.json",
            "launch_octopus.project.json",
            "migrated_projects/mmx_flame_mammoth_stage.project.json",
        };
        std::string payload;
        const char* loadedPath = nullptr;
        for (const char* candidate : candidates) {
            payload = readTextFile(candidate);
            if (!payload.empty()) {
                loadedPath = candidate;
                break;
            }
        }
        if (payload.empty() || !loadedPath) {
            throw std::runtime_error("could not read import.project.json, launch_octopus.project.json, or migrated_projects/mmx_flame_mammoth_stage.project.json");
        }
        auto loaded = musicgraph::parseProjectGraphJson(payload);
        auto issues = musicgraph::validateProjectState(loaded);
        if (!issues.empty()) {
            throw std::runtime_error("imported project graph failed validation: " + issues.front().message);
        }
        gState.project = std::move(loaded);
        gState.history = {};
        repairCurrentSelection();
        gState.loopTransportActive = false;
        gState.pendingMonitorNotes.clear();
        clearCommittedNoteSelection();
        clearProposalNoteSelection();
        gState.status = L"Imported project graph "
            + widen(loadedPath)
            + L": "
            + std::to_wstring(gState.project.sections.size())
            + L" section(s), "
            + std::to_wstring(gState.project.tracks.size())
            + L" role track(s), "
            + std::to_wstring(gState.project.clips.size())
            + L" clip(s).";
    } catch (const std::exception& error) {
        gState.status = L"Import graph failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void exportCheckpointMidi(HWND window) {
    try {
        auto midi = musicgraph::exportProjectToMidiFile(gState.project);
        std::ofstream file("MusicGraphDAW.export.mid", std::ios::binary);
        file.write(reinterpret_cast<const char*>(midi.data()), static_cast<std::streamsize>(midi.size()));
        if (!file) {
            throw std::runtime_error("could not write MusicGraphDAW.export.mid");
        }
        gState.status = L"Exported committed notes to MusicGraphDAW.export.mid.";
    } catch (const std::exception& error) {
        gState.status = L"MIDI export failed: " + widen(error.what());
    }
    InvalidateRect(window, nullptr, FALSE);
}

void undoCheckpointAction(HWND window) {
    if (musicgraph::undoProjectState(gState.project, gState.history)) {
        repairCurrentSelection();
        gState.loopTransportActive = false;
        gState.pendingMonitorNotes.clear();
        clearCommittedNoteSelection();
        clearProposalNoteSelection();
        gState.status = L"Undid last checkpoint command.";
    } else {
        gState.status = L"Nothing to undo.";
    }
    InvalidateRect(window, nullptr, FALSE);
}

void redoCheckpointAction(HWND window) {
    if (musicgraph::redoProjectState(gState.project, gState.history)) {
        repairCurrentSelection();
        gState.loopTransportActive = false;
        gState.pendingMonitorNotes.clear();
        clearCommittedNoteSelection();
        clearProposalNoteSelection();
        gState.status = L"Redid checkpoint command.";
    } else {
        gState.status = L"Nothing to redo.";
    }
    InvalidateRect(window, nullptr, FALSE);
}

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE: {
        BOOL dark = TRUE;
        DwmSetWindowAttribute(window, 20, &dark, sizeof(dark));
        gState.project = musicgraph::createCheckpointProject();
        seedPendingProposal();
        loadCatalogPreview();
        loadInstrumentCatalogPreview();

        gState.proposalPromptEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", kDefaultProposalPrompt,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
            0, 0, 100, 24, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kProposalPromptEditId)), nullptr, nullptr);
        if (gState.proposalPromptEdit) {
            gState.originalPromptEditProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
                gState.proposalPromptEdit,
                GWLP_WNDPROC,
                reinterpret_cast<LONG_PTR>(promptEditProc)));
        }
        gState.midiList = CreateWindowW(L"LISTBOX", nullptr, WS_CHILD | WS_VISIBLE | WS_BORDER | LBS_NOTIFY,
            0, 0, 100, 80, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kMidiListId)), nullptr, nullptr);
        gState.audioOutputList = CreateWindowW(L"LISTBOX", nullptr, WS_CHILD | WS_VISIBLE | WS_BORDER | LBS_NOTIFY,
            0, 0, 100, 80, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAudioOutputListId)), nullptr, nullptr);
        gState.playToneButton = CreateWindowW(L"BUTTON", L"Tone", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 140, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kPlayToneButtonId)), nullptr, nullptr);
        gState.playLoopButton = CreateWindowW(L"BUTTON", L"Loop", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kPlayLoopButtonId)), nullptr, nullptr);
        gState.recordNoteButton = CreateWindowW(L"BUTTON", L"MIDI", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kRecordNoteButtonId)), nullptr, nullptr);
        gState.addSectionButton = CreateWindowW(L"BUTTON", L"Add Sec", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddSectionButtonId)), nullptr, nullptr);
        gState.tightenLoopButton = CreateWindowW(L"BUTTON", L"SetLoop", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kTightenLoopButtonId)), nullptr, nullptr);
        gState.auditionProposalButton = CreateWindowW(L"BUTTON", L"Audition", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAuditionProposalButtonId)), nullptr, nullptr);
        gState.partialAcceptProposalButton = CreateWindowW(L"BUTTON", L"Partial", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kPartialAcceptProposalButtonId)), nullptr, nullptr);
        gState.acceptProposalButton = CreateWindowW(L"BUTTON", L"Accept", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAcceptProposalButtonId)), nullptr, nullptr);
        gState.rejectProposalButton = CreateWindowW(L"BUTTON", L"Reject", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kRejectProposalButtonId)), nullptr, nullptr);
        gState.validateGraphButton = CreateWindowW(L"BUTTON", L"Validate", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 150, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kValidateGraphButtonId)), nullptr, nullptr);
        gState.saveProjectButton = CreateWindowW(L"BUTTON", L"Save", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kSaveProjectButtonId)), nullptr, nullptr);
        gState.loadProjectButton = CreateWindowW(L"BUTTON", L"Load", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kLoadProjectButtonId)), nullptr, nullptr);
        gState.undoButton = CreateWindowW(L"BUTTON", L"Undo", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kUndoButtonId)), nullptr, nullptr);
        gState.redoButton = CreateWindowW(L"BUTTON", L"Redo", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kRedoButtonId)), nullptr, nullptr);
        gState.editNoteButton = CreateWindowW(L"BUTTON", L"Edit", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditNoteButtonId)), nullptr, nullptr);
        gState.deleteNoteButton = CreateWindowW(L"BUTTON", L"Del", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kDeleteNoteButtonId)), nullptr, nullptr);
        gState.loadProposalButton = CreateWindowW(L"BUTTON", L"LoadP", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kLoadProposalButtonId)), nullptr, nullptr);
        gState.exportContextButton = CreateWindowW(L"BUTTON", L"ExpCtx", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kExportContextButtonId)), nullptr, nullptr);
        gState.editProposalButton = CreateWindowW(L"BUTTON", L"EditP", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditProposalButtonId)), nullptr, nullptr);
        gState.selectSectionButton = CreateWindowW(L"BUTTON", L"Section", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kSelectSectionButtonId)), nullptr, nullptr);
        gState.selectTrackButton = CreateWindowW(L"BUTTON", L"Track", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kSelectTrackButtonId)), nullptr, nullptr);
        gState.selectCatalogItemButton = CreateWindowW(L"BUTTON", L"Cat", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kSelectCatalogItemButtonId)), nullptr, nullptr);
        gState.selectGridButton = CreateWindowW(L"BUTTON", L"Grid", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kSelectGridButtonId)), nullptr, nullptr);
        gState.selectProposalNoteButton = CreateWindowW(L"BUTTON", L"PNote", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kSelectProposalNoteButtonId)), nullptr, nullptr);
        gState.promoteClipButton = CreateWindowW(L"BUTTON", L"Promote", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kPromoteClipButtonId)), nullptr, nullptr);
        gState.exportMidiButton = CreateWindowW(L"BUTTON", L"ExpMID", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kExportMidiButtonId)), nullptr, nullptr);
        gState.createTakeLaneButton = CreateWindowW(L"BUTTON", L"Take", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCreateTakeLaneButtonId)), nullptr, nullptr);
        gState.importProjectGraphButton = CreateWindowW(L"BUTTON", L"ImportG", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kImportProjectGraphButtonId)), nullptr, nullptr);
        gState.selectInstrumentButton = CreateWindowW(L"BUTTON", L"Inst", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kSelectInstrumentButtonId)), nullptr, nullptr);
        gState.selectCommittedNoteButton = CreateWindowW(L"BUTTON", L"Note", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 132, 34, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kSelectCommittedNoteButtonId)), nullptr, nullptr);

        populateMidiDevices(gState.midiList);
        populateAudioOutputDevices(gState.audioOutputList);
        layout(window);
        SetTimer(window, kTimerId, 50, nullptr);
        return 0;
    }
    case WM_SIZE:
        layout(window);
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    case WM_TIMER:
        if (wParam == kTimerId) {
            if (gState.loopTransportActive) {
                tickLoopTransport(window);
            } else {
                gState.playhead = (gState.playhead + 1) % 101;
                InvalidateRect(window, nullptr, FALSE);
            }
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_KEYDOWN:
        if (wParam == VK_LEFT) {
            moveSelectedCommittedNote(window, -gState.currentGridSize);
            return 0;
        }
        if (wParam == VK_RIGHT) {
            moveSelectedCommittedNote(window, gState.currentGridSize);
            return 0;
        }
        if (wParam == VK_UP) {
            transposeSelectedCommittedNote(window, 1);
            return 0;
        }
        if (wParam == VK_DOWN) {
            transposeSelectedCommittedNote(window, -1);
            return 0;
        }
        if (wParam == VK_ADD || wParam == VK_OEM_PLUS) {
            resizeSelectedCommittedNote(window, gState.currentGridSize);
            return 0;
        }
        if (wParam == VK_SUBTRACT || wParam == VK_OEM_MINUS) {
            resizeSelectedCommittedNote(window, -gState.currentGridSize);
            return 0;
        }
        if (wParam == VK_DELETE) {
            deleteSelectedCommittedNote(window);
            return 0;
        }
        if (wParam == VK_TAB) {
            selectNextCommittedNote(window);
            return 0;
        }
        break;
    case WM_COMMAND:
        if (LOWORD(wParam) == kProposalPromptEditId && HIWORD(wParam) == EN_CHANGE) {
            updateProposalPromptFromEdit();
            return 0;
        }
        if (LOWORD(wParam) == kPlayToneButtonId) {
            gState.status = playTone()
                ? L"Generated " + waveformName(waveformForTrack(gState.currentTrackId)) + L" tone played through selected Windows audio output."
                : L"Generated tone playback failed.";
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        if (LOWORD(wParam) == kPlayLoopButtonId) {
            playScheduledLoop(window);
            return 0;
        }
        if (LOWORD(wParam) == kRecordNoteButtonId) {
            recordCheckpointNote(window);
            return 0;
        }
        if (LOWORD(wParam) == kAddSectionButtonId) {
            addCheckpointSection(window);
            return 0;
        }
        if (LOWORD(wParam) == kTightenLoopButtonId) {
            tightenCheckpointLoop(window);
            return 0;
        }
        if (LOWORD(wParam) == kAcceptProposalButtonId) {
            acceptCheckpointProposal(window);
            return 0;
        }
        if (LOWORD(wParam) == kAuditionProposalButtonId) {
            auditionCheckpointProposal(window);
            return 0;
        }
        if (LOWORD(wParam) == kPartialAcceptProposalButtonId) {
            partialAcceptCheckpointProposal(window);
            return 0;
        }
        if (LOWORD(wParam) == kRejectProposalButtonId) {
            rejectCheckpointProposal(window);
            return 0;
        }
        if (LOWORD(wParam) == kEditProposalButtonId) {
            editCheckpointProposal(window);
            return 0;
        }
        if (LOWORD(wParam) == kValidateGraphButtonId) {
            validateGraph(window);
            return 0;
        }
        if (LOWORD(wParam) == kSaveProjectButtonId) {
            saveCheckpointProject(window);
            return 0;
        }
        if (LOWORD(wParam) == kLoadProjectButtonId) {
            loadCheckpointProject(window);
            return 0;
        }
        if (LOWORD(wParam) == kUndoButtonId) {
            undoCheckpointAction(window);
            return 0;
        }
        if (LOWORD(wParam) == kRedoButtonId) {
            redoCheckpointAction(window);
            return 0;
        }
        if (LOWORD(wParam) == kEditNoteButtonId) {
            editSelectedCommittedNote(window);
            return 0;
        }
        if (LOWORD(wParam) == kDeleteNoteButtonId) {
            deleteSelectedCommittedNote(window);
            return 0;
        }
        if (LOWORD(wParam) == kLoadProposalButtonId) {
            loadPendingProposal(window);
            return 0;
        }
        if (LOWORD(wParam) == kExportContextButtonId) {
            exportProposalContext(window);
            return 0;
        }
        if (LOWORD(wParam) == kExportMidiButtonId) {
            exportCheckpointMidi(window);
            return 0;
        }
        if (LOWORD(wParam) == kCreateTakeLaneButtonId) {
            createTakeLaneForCurrentClip(window);
            return 0;
        }
        if (LOWORD(wParam) == kSelectSectionButtonId) {
            selectNextSection(window);
            return 0;
        }
        if (LOWORD(wParam) == kSelectTrackButtonId) {
            selectNextTrack(window);
            return 0;
        }
        if (LOWORD(wParam) == kSelectInstrumentButtonId) {
            selectNextInstrument(window);
            return 0;
        }
        if (LOWORD(wParam) == kSelectCommittedNoteButtonId) {
            selectNextCommittedNote(window);
            return 0;
        }
        if (LOWORD(wParam) == kSelectCatalogItemButtonId) {
            selectNextCatalogItem(window);
            return 0;
        }
        if (LOWORD(wParam) == kSelectGridButtonId) {
            selectNextGrid(window);
            return 0;
        }
        if (LOWORD(wParam) == kSelectProposalNoteButtonId) {
            selectNextProposalNote(window);
            return 0;
        }
        if (LOWORD(wParam) == kPromoteClipButtonId) {
            promoteCurrentClipToPattern(window);
            return 0;
        }
        if (LOWORD(wParam) == kImportProjectGraphButtonId) {
            importProjectGraph(window);
            return 0;
        }
        break;
    case kMidiDataMessage:
        handleMidiData(window, static_cast<DWORD>(lParam), static_cast<DWORD>(wParam));
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT paintStruct{};
        HDC dc = BeginPaint(window, &paintStruct);
        RECT client{};
        GetClientRect(window, &client);
        HDC bufferDc = CreateCompatibleDC(dc);
        HBITMAP buffer = CreateCompatibleBitmap(dc, client.right, client.bottom);
        HGDIOBJ oldBuffer = SelectObject(bufferDc, buffer);
        paint(window, bufferDc);
        BitBlt(dc, 0, 0, client.right, client.bottom, bufferDc, 0, 0, SRCCOPY);
        SelectObject(bufferDc, oldBuffer);
        DeleteObject(buffer);
        DeleteDC(bufferDc);
        EndPaint(window, &paintStruct);
        return 0;
    }
    case WM_DESTROY:
        closeMidiInput();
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
    windowClass.lpszClassName = kWindowClass;
    windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);

    if (!RegisterClassW(&windowClass)) {
        return 1;
    }

    HWND window = CreateWindowExW(0, kWindowClass, L"MusicGraphDAW",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 920, 560,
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
