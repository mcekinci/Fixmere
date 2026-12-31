#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "fixmere_uninstaller_live.hpp"
#include "native_ui.hpp"
#include "stay_awake.hpp"
#include "bench_log.hpp"
#include "atomic_text_save.hpp"
#include "report_privacy.hpp"
#include "windows_boot.hpp"
#include <atomic>
#include <cstring>
#include <cwchar>
#include <functional>
#include <map>
#include <set>
#include <thread>

#pragma comment(lib,"ole32.lib")

namespace {
using fixmere_uninstaller::Command;
using fixmere_uninstaller::Match;
using fixmere_uninstaller::Program;

constexpr UINT WorkReady = WM_APP + 1;
constexpr UINT StoreReady = WM_APP + 2; // lParam: a heap std::vector<Program> from the Store list thread
constexpr UINT FactsReady = WM_APP + 3; // lParam: a heap fixmere_uninstaller::Facts from the facts thread
constexpr int Proceed = 401;
constexpr int Interactive = 402;
constexpr int Quiet = 403;
constexpr const wchar_t* Caption = L"Fixmere Uninstaller";
enum Control {
    Heading = 10, Subtitle, ProgramsTab, HistoryTab, Summary, Banner, SearchLabel, Search,
    Group, System, ListTitle, List, DetailTitle, Details, Remove, Forced, Batch, Restore, Delete, Back,
    Save, Status, Close, StoreTab, UserApps, Suggest, Unwanted, TickAll,
    SortName = 60, SortPublisher, SortSize, SortDate // the Sort by menu of the list
};
enum class Page { Programs, History, Review };
enum class Work { Scan, Cleanup, Restore };
enum Column { Name, Publisher, Version, Size, Date, Location };

struct Row {
    size_t index = 0;
    std::wstring group;
};

struct Removal {
    Program program;
    Command command;
    fixmere_uninstaller_live::LaunchPin pin;
};

struct WorkResult {
    std::vector<std::wstring> lines;
    std::vector<Match> matches;
    std::vector<Program> targets;
    std::wstring message;
    bool noPoint = false;           // no restore point could be made: nothing ran yet, the technician chooses
    bool keptPoint = false;         // Windows kept a recent restore point: nothing ran yet, the technician chooses
    std::wstring keptPointText;
    std::vector<Removal> waiting;
};

struct App {
    HWND window = nullptr, heading = nullptr, subtitle = nullptr, programsTab = nullptr, historyTab = nullptr, storeTab = nullptr;
    fixmere_uninstaller_live::StoreAccount storeAccount;
    bool storeView = false, storeLoading = false, storeLoaded = false; // the Programs page shows Store apps instead of desktop programs
    std::vector<Program> storeApps;
    HWND summary = nullptr, banner = nullptr, searchLabel = nullptr, search = nullptr, group = nullptr;
    HWND userApps = nullptr, system = nullptr, unwantedView = nullptr, listTitle = nullptr, list = nullptr, detailTitle = nullptr, details = nullptr, remove = nullptr;
    HWND forced = nullptr, batch = nullptr, suggest = nullptr, restore = nullptr, erase = nullptr, tickAll = nullptr, back = nullptr;
    HWND save = nullptr, status = nullptr, close = nullptr;
    HIMAGELIST checks = nullptr, icons = nullptr;
    bool preview = false, elevated = false, busy = false, updatingList = false;
    bool groupByPublisher = false, systemApps = false, unwantedOnly = false, ascending = true; // unwantedOnly: the Flagged for review view
    Column sort = Name;
    Page page = Page::Programs;
    Work work = Work::Scan;
    std::vector<Program> inventory, programs;
    std::map<std::wstring, Program> ticks; // by entry, so Programs and Store apps share one batch
    std::vector<fixmere_uninstaller::Verdict> verdicts; // one per row of programs: often unwanted, worth a look, or nothing
    fixmere_uninstaller::Facts facts;                   // run history, setup day, antivirus states...; empty until the facts thread reports
    bool factsLoading = false;
    size_t shown = 0;
    std::uint64_t totalKB = 0;
    std::map<std::wstring, int> iconIndices;
    std::vector<Row> rows;
    std::vector<std::wstring> history, reportLines;
    std::vector<Match> matches;
    std::vector<Program> reviewTargets;
    std::wstring statusText;
    std::thread worker;
    std::atomic<bool> ready{false};
    WorkResult result;
} app;

bool canChange() { return app.elevated && !app.preview && !app.busy; }

void label(HWND control, const std::wstring& text) {
    SetWindowTextW(control, text.c_str());
}

std::wstring input(HWND control) {
    const int length = GetWindowTextLengthW(control);
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    text.resize(static_cast<size_t>(GetWindowTextW(control, text.data(), length + 1)));
    return text;
}

int compare(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) - CSTR_EQUAL;
}

bool contains(const std::wstring& value, const std::wstring& query) {
    if (query.empty()) return true;
    const auto length = query.size();
    for (size_t offset = 0; offset + length <= value.size(); ++offset) {
        if (CompareStringOrdinal(value.data() + offset, static_cast<int>(length),
                                 query.data(), static_cast<int>(length), TRUE) == CSTR_EQUAL) return true;
    }
    return false;
}

const wchar_t* kindLabel(fixmere_uninstaller::Kind kind) {
    switch (kind) {
    case fixmere_uninstaller::Kind::Folder: return L"Folder";
    case fixmere_uninstaller::Kind::RegistryKey: return L"Registry key";
    case fixmere_uninstaller::Kind::Service: return L"Service or driver";
    case fixmere_uninstaller::Kind::Task: return L"Scheduled task";
    case fixmere_uninstaller::Kind::Startup: return L"Startup entry";
    case fixmere_uninstaller::Kind::Shortcut: return L"Shortcut";
    case fixmere_uninstaller::Kind::Association: return L"File association";
    }
    return L"Item";
}

const wchar_t* sourceLabel(fixmere_uninstaller::Source source) {
    switch (source) {
    case fixmere_uninstaller::Source::HKLM64: return L"HKLM (64-bit)";
    case fixmere_uninstaller::Source::HKLM32: return L"HKLM (32-bit)";
    case fixmere_uninstaller::Source::HKCU: return L"HKCU";
    }
    return L"";
}

std::wstring itemName(const Match& match) {
    const auto& item = match.item;
    auto name = item.path;
    if (item.kind == fixmere_uninstaller::Kind::RegistryKey || item.kind == fixmere_uninstaller::Kind::Association ||
        (item.kind == fixmere_uninstaller::Kind::Startup && !item.value.empty())) {
        name = std::wstring(sourceLabel(item.source)) + L"\\" + name;
    }
    if (!item.value.empty()) name += L" [" + item.value + L"]";
    return name;
}

int selectedRow() { return ListView_GetNextItem(app.list, -1, LVNI_SELECTED); }

const Row* rowAt(int row) {
    if (row < 0 || static_cast<size_t>(row) >= app.rows.size()) return nullptr;
    return &app.rows[static_cast<size_t>(row)];
}

const Row* selected() {
    const auto* row = rowAt(selectedRow());
    return row && row->group.empty() ? row : nullptr;
}

std::wstring programCell(const Program& program, int column) {
    switch (column) {
    case Name: return program.name;
    case Publisher: return program.publisher;
    case Version: return program.version;
    case Size: return fixmere_uninstaller::displaySize(program.sizeKB);
    case Date:
        if (program.installDate.size() == 8 &&
            program.installDate.find_first_not_of(L"0123456789") == std::wstring::npos) {
            return program.installDate.substr(0, 4) + L"-" + program.installDate.substr(4, 2) +
                   L"-" + program.installDate.substr(6, 2);
        }
        return program.installDate;
    case Location: return program.location;
    }
    return {};
}

// "2026-12-18 22-50-23.670-<GUID>" (a history folder name) reads as "2026-12-18 22:50:23".
std::wstring recordTime(std::wstring stamp) {
    stamp.resize(19);
    stamp[13] = stamp[16] = L':';
    return stamp;
}

std::wstring cell(const Row& row, int column) {
    if (!row.group.empty()) return column == 0 ? row.group : L"";
    if (app.page == Page::Programs) return programCell(app.programs[row.index], column);
    if (app.page == Page::History) return column == 0 ? L"Cleanup on " + recordTime(app.history[row.index]) : L"";
    const auto& match = app.matches[row.index];
    if (column == 0) return itemName(match);
    if (column == 1) return kindLabel(match.item.kind);
    return match.reason;
}

std::wstring tickId(const Program& program) { return fixmere_uninstaller::entryId(program); }

bool ticked(const Row& row) {
    return app.page == Page::Programs ? app.ticks.count(tickId(app.programs[row.index])) != 0 : app.matches[row.index].checked;
}

size_t countChecked() {
    if (app.page == Page::Programs) return app.ticks.size();
    if (app.page == Page::Review) {
        return static_cast<size_t>(std::count_if(app.matches.begin(), app.matches.end(),
                                                [](const Match& match) { return match.checked; }));
    }
    return 0;
}

// result: an operation ended or failed, so a screen reader says it.
void say(const std::wstring& text, bool result = false) {
    app.statusText = text;
    label(app.status, text);
    if (result) ui::announce(app.status, text.c_str());
    else ui::named(app.status, text.c_str());
}

void layout();
std::wstring commandText(const Command& command);

// Shown rows that Tick suggested would tick and that are not ticked yet.
size_t untickedSuggestions() {
    size_t count = 0;
    for (const auto& row : app.rows)
        if (row.group.empty() && app.verdicts[row.index].tickable && !app.ticks.count(tickId(app.programs[row.index]))) ++count;
    return count;
}

bool canTick();
void describeCards();

void updateActions() {
    const auto* row = selected();
    const bool changing = canChange();
    const bool programs = app.page == Page::Programs;
    const bool review = app.page == Page::Review;
    const bool history = app.page == Page::History;
    const auto count = countChecked();

    const bool canRemove = changing && programs && (!app.storeView || app.storeAccount.canRemove());
    EnableWindow(app.remove, canRemove && row &&
                 (!app.programs[row->index].uninstall.empty() || !app.programs[row->index].quietUninstall.empty() ||
                  app.programs[row->index].windowsInstaller));
    EnableWindow(app.forced, changing && programs && row && !app.programs[row->index].store);
    EnableWindow(app.batch, changing && programs && count != 0); // ticks can come from both tabs
    EnableWindow(app.suggest, programs && canTick() && untickedSuggestions() != 0);
    EnableWindow(app.erase, changing && review && count != 0);
    const wchar_t* all = !app.matches.empty() && count == app.matches.size() ? L"Untick all" : L"Tick all";
    if (review && input(app.tickAll) != all) label(app.tickAll, all);
    EnableWindow(app.tickAll, changing && review && !app.matches.empty());
    EnableWindow(app.restore, changing && history && row);
    EnableWindow(app.back, !app.busy);
    EnableWindow(app.close, !app.busy);
    EnableWindow(app.programsTab, !app.busy && !review);
    EnableWindow(app.historyTab, !app.busy && !review);
    EnableWindow(app.storeTab, !app.busy && !review);
    EnableWindow(app.search, !app.busy);
    EnableWindow(app.group, !app.busy);
    EnableWindow(app.userApps, !app.busy);
    EnableWindow(app.system, !app.busy);
    EnableWindow(app.unwantedView, !app.busy);
    EnableWindow(app.save, !app.busy && (!app.reportLines.empty() || (programs && !app.programs.empty())));

    const bool hadDetail = (GetWindowLongW(app.details, GWL_STYLE) & WS_VISIBLE) != 0;
    std::wstring title, detail;
    if (row && programs) {
        const auto& program = app.programs[row->index];
        const auto value = [](const std::wstring& text) -> std::wstring { return text.empty() ? L"Unknown" : text; };
        const auto quiet = fixmere_uninstaller_live::command(program, true);
        const auto interactive = fixmere_uninstaller_live::command(program, false);
        const auto& command = interactive.executable.empty() ? quiet : interactive;
        title = program.name;
        const auto& verdict = app.verdicts[row->index];
        if (verdict.level != fixmere_uninstaller::Level::None)
            detail = (verdict.level == fixmere_uninstaller::Level::Unwanted ? L"Often unwanted: " : L"Worth a look: ") + verdict.reason +
                     L". Remove it only if the owner does not use it.\r\n";
        if (!verdict.context.empty()) detail += verdict.context + L"\r\n";
        detail += L"Publisher: " + value(program.publisher) +
                 L"\r\nVersion: " + value(program.version) + L"    Size: " + value(programCell(program, Size)) +
                 L"\r\nInstalled: " + value(programCell(program, Date)) +
                 L"    Quiet available: " + (fixmere_uninstaller_live::available(quiet) ? L"Yes" : L"No") +
                 L"\r\nLocation: " + value(program.location) +
                 (program.locationGuessed ? L" (not registered: found from its files)" : L"") + L"\r\nUninstall command:\r\n" +
                 (command.executable.empty() ? value(program.uninstall.empty() ? program.quietUninstall : program.uninstall)
                                             : commandText(command));
    } else if (row && review) {
        const auto& match = app.matches[row->index];
        title = L"Leftover details";
        detail = itemName(match) + L"\r\n" + match.reason;
    } else if (row && history) {
        title = L"Cleanup on " + recordTime(app.history[row->index]);
        detail = L"Restore uses the journal. Files in the Recycle Bin may need to be restored there.";
    } else if (programs && app.storeView && !app.storeLoaded) {
        title = L"Listing Store apps…";
    } else if (programs) {
        title = app.shown ? L"Select a program to see its details." :
                app.unwantedOnly && app.programs.empty() ? L"Nothing often unwanted or worth a look found." : L"No programs match the current filters.";
    } else if (review) {
        title = L"Select a leftover to see its full path and matching reason.";
    } else {
        title = app.history.empty() ? L"No cleanup records found." : L"Select a cleanup record to see its details.";
    }
    if (input(app.detailTitle) != title) label(app.detailTitle, title);
    if (input(app.details) != detail) label(app.details, detail);
    if (hadDetail != !detail.empty()) {
        ShowWindow(app.details, detail.empty() ? SW_HIDE : SW_SHOWNA);
        layout();
        if (row) ListView_EnsureVisible(app.list, selectedRow(), FALSE);
    }
    describeCards();
    InvalidateRect(app.summary, nullptr, FALSE);
    InvalidateRect(app.banner, nullptr, FALSE);
}

void displayRows(bool keepSelection = true) {
    const auto* previous = keepSelection ? selected() : nullptr;
    const size_t wanted = previous ? previous->index : static_cast<size_t>(-1);
    std::vector<Row> rows;
    if (app.page == Page::Programs) {
        const auto query = input(app.search);
        for (size_t i = 0; i < app.programs.size(); ++i) {
            const auto& program = app.programs[i];
            if (contains(program.name, query) || contains(program.publisher, query) ||
                contains(program.version, query) || contains(program.location, query)) rows.push_back({i, {}});
        }
        std::stable_sort(rows.begin(), rows.end(), [](const Row& lhs, const Row& rhs) {
            const auto& a = app.programs[lhs.index];
            const auto& b = app.programs[rhs.index];
            if (app.groupByPublisher) {
                const int group = compare(a.publisher, b.publisher);
                if (group) return group < 0;
            }
            if (app.unwantedOnly && app.verdicts[lhs.index].level != app.verdicts[rhs.index].level)
                return app.verdicts[lhs.index].level > app.verdicts[rhs.index].level; // strongest first
            int order = 0;
            if (app.sort == Size) order = (a.sizeKB > b.sizeKB) - (a.sizeKB < b.sizeKB);
            else order = compare(programCell(a, app.sort), programCell(b, app.sort));
            if (!order) return compare(a.name, b.name) < 0;
            return app.ascending ? order < 0 : order > 0;
        });
        app.shown = rows.size();
        if (app.groupByPublisher) {
            std::vector<Row> grouped;
            bool first = true;
            std::wstring previousPublisher;
            for (const auto& row : rows) {
                const auto& publisher = app.programs[row.index].publisher;
                if (first || compare(previousPublisher, publisher)) {
                    grouped.push_back({0, publisher.empty() ? L"Unknown publisher" : publisher});
                    previousPublisher = publisher;
                    first = false;
                }
                grouped.push_back(row);
            }
            rows = std::move(grouped);
        }
    } else {
        app.shown = app.page == Page::History ? app.history.size() : app.matches.size();
        for (size_t i = 0; i < app.shown; ++i) rows.push_back({i, {}});
    }

    app.updatingList = true;
    ListView_SetItemState(app.list, -1, 0, LVIS_FOCUSED | LVIS_SELECTED);
    app.rows = std::move(rows);
    ListView_SetItemCountEx(app.list, static_cast<int>(app.rows.size()), LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);
    for (size_t i = 0; i < app.rows.size(); ++i) {
        const auto& row = app.rows[i];
        if (row.group.empty() && row.index == wanted) {
            ListView_SetItemState(app.list, static_cast<int>(i), LVIS_FOCUSED | LVIS_SELECTED, LVIS_FOCUSED | LVIS_SELECTED);
            ListView_EnsureVisible(app.list, static_cast<int>(i), FALSE);
            break;
        }
    }
    app.updatingList = false;
    InvalidateRect(app.list, nullptr, FALSE);
    updateActions();
}

void filterInventory() {
    app.programs.clear();
    app.verdicts.clear();
    app.totalKB = 0;
    const auto& source = app.storeView ? app.storeApps : app.inventory;
    for (auto& program : fixmere_uninstaller::visiblePrograms(source, app.systemApps)) {
        auto verdict = fixmere_uninstaller::judge(program, fixmere_uninstaller::signalsFor(program, app.facts, source));
        if (app.unwantedOnly && verdict.level == fixmere_uninstaller::Level::None) continue;
        app.totalKB += program.sizeKB;
        app.verdicts.push_back(std::move(verdict));
        app.programs.push_back(std::move(program));
    }
}

std::wstring listHeading(const std::wstring& account) {
    if (app.storeView) return (app.unwantedOnly ? L"Flagged for review: Store apps for " :
        app.systemApps ? L"Frameworks and system Store apps for " : L"Store apps for ") + account;
    return app.unwantedOnly ? L"Flagged for review: desktop programs" : app.systemApps ? L"System components and updates" : L"Installed desktop programs";
}

// Drops ticks of entries that are gone and refreshes the rest; Store ticks wait until the Store list is current.
void pruneTicks() {
    for (auto tick = app.ticks.begin(); tick != app.ticks.end();) {
        const bool store = tick->second.store;
        if (store && (!app.storeLoaded || app.storeLoading)) { ++tick; continue; }
        const auto& list = store ? app.storeApps : app.inventory;
        const auto found = std::find_if(list.begin(), list.end(), [&](const Program& p) { return tickId(p) == tick->first; });
        if (found == list.end()) tick = app.ticks.erase(tick);
        else { tick->second = *found; ++tick; }
    }
}

void loadStore() {
    if (app.storeLoading) return;
    app.storeLoading = true;
    app.storeAccount = fixmere_uninstaller_live::storeAccount();
    const HWND target = app.window;
    try {
        std::thread([target] {
            const HRESULT apartment = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            auto* rows = new std::vector<Program>(fixmere_uninstaller_live::storeApps());
            if (SUCCEEDED(apartment)) CoUninitialize();
            if (!PostMessageW(target, StoreReady, 0, reinterpret_cast<LPARAM>(rows))) delete rows;
        }).detach();
    } catch (const std::system_error&) {
        app.storeLoading = false;
    }
}

// Facts change slowly; read them off the window thread so a slow Security Center never blocks the list.
void loadFacts() {
    if (app.factsLoading) return;
    app.factsLoading = true;
    const HWND target = app.window;
    try {
        std::thread([target] {
            const HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            auto* found = new fixmere_uninstaller::Facts(fixmere_uninstaller_live::facts());
            if (SUCCEEDED(apartment)) CoUninitialize();
            if (!PostMessageW(target, FactsReady, 0, reinterpret_cast<LPARAM>(found))) delete found;
        }).detach();
    } catch (const std::system_error&) {
        app.factsLoading = false;
    }
}

void refreshPrograms() {
    loadFacts();
    app.inventory = fixmere_uninstaller_live::programs();
    if (app.storeLoaded) loadStore(); // a removed Store app leaves the list when the new one arrives
    pruneTicks();
    filterInventory();
}

void drawWords(HDC dc, const std::wstring& text, RECT rect, HFONT font, COLORREF colour) {
    const auto old = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, colour);
    DrawTextW(dc, text.c_str(), -1, &rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(dc, old);
}

bool canTick() {
    return !app.busy && ((app.page == Page::Programs && (!app.storeView || app.storeAccount.canRemove())) ||
                         (app.page == Page::Review && canChange()));
}

// A pill right after the program name: amber "Often unwanted" or blue "Worth a look"; a small glyph at the column end
// when the name leaves no room.
void drawChip(HDC dc, int item, const std::wstring& program, bool strong) {
    RECT name{};
    ListView_GetSubItemRect(app.list, item, 0, LVIR_LABEL, &name);
    const wchar_t* text = strong ? L"Often unwanted" : L"Worth a look";
    SIZE size{}, used{};
    auto old = SelectObject(dc, ui::captionFont);
    GetTextExtentPoint32W(dc, text, static_cast<int>(std::wcslen(text)), &size);
    SelectObject(dc, ui::body);
    GetTextExtentPoint32W(dc, program.c_str(), static_cast<int>(program.size()), &used);
    SelectObject(dc, old);
    const int height = ui::d(18), pill = size.cx + ui::d(16);
    const int after = name.left + ui::d(6) + used.cx + ui::d(8);
    const bool narrow = after + pill > name.right - ui::d(4);
    const int left = narrow ? name.right - ui::d(4) - height : after;
    const int top = (name.top + name.bottom - height) / 2;
    const RECT chip{left, top, left + (narrow ? height : pill), top + height};
    COLORREF tint, ink;
    ui::tone(strong ? 2 : 0, tint, ink);
    ui::roundRect(dc, chip, height / 2, tint, ui::highContrast ? ink : CLR_NONE);
    if (narrow) ui::glyph(dc, chip, strong ? 0xE7C1 : 0xE946, ink, 10);
    else drawWords(dc, text, {chip.left + ui::d(8), chip.top, chip.right - ui::d(4), chip.bottom}, ui::captionFont, ink);
}

LRESULT drawRow(NMLVCUSTOMDRAW& draw) {
    const DWORD stage = draw.nmcd.dwDrawStage;
    if (stage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
    if (stage != CDDS_ITEMPREPAINT && stage != CDDS_ITEMPOSTPAINT) return CDRF_DODEFAULT;
    const int item = static_cast<int>(draw.nmcd.dwItemSpec);
    const auto* row = rowAt(item);
    if (!row) return CDRF_DODEFAULT;
    const HDC dc = draw.nmcd.hdc;
    RECT rect{};
    if (!row->group.empty()) {
        if (stage != CDDS_ITEMPREPAINT || ui::highContrast) return CDRF_DODEFAULT;
        ListView_GetItemRect(app.list, item, &rect, LVIR_BOUNDS);
        HBRUSH back = CreateSolidBrush(ui::tintSoft());
        FillRect(dc, &rect, back);
        DeleteObject(back);
        rect.left += ui::d(9);
        drawWords(dc, row->group, rect, ui::strong, ui::ink);
        return CDRF_SKIPDEFAULT;
    }
    if (app.page == Page::History) return CDRF_DODEFAULT;
    if (stage == CDDS_ITEMPREPAINT) return CDRF_NOTIFYPOSTPAINT;

    ListView_GetItemRect(app.list, item, &rect, LVIR_BOUNDS);
    const int top = (rect.top + rect.bottom - ui::d(14)) / 2;
    const RECT box{rect.left + ui::d(4), top, rect.left + ui::d(18), top + ui::d(14)};
    const bool checked = ticked(*row);
    const COLORREF edge = canTick() ? ui::controlEdge() : ui::hairline();
    const COLORREF fill = checked ? (ui::highContrast ? GetSysColor(COLOR_HIGHLIGHT) : ui::accent) : ui::white;
    ui::roundRect(dc, box, ui::d(3), fill, checked ? fill : edge);
    if (checked) ui::glyph(dc, box, 0xE73E, ui::highContrast ? GetSysColor(COLOR_HIGHLIGHTTEXT) : ui::white, 10);
    if (app.page == Page::Programs && app.verdicts[row->index].level != fixmere_uninstaller::Level::None)
        drawChip(dc, item, app.programs[row->index].name, app.verdicts[row->index].level == fixmere_uninstaller::Level::Unwanted);
    return CDRF_DODEFAULT;
}

struct Card {
    wchar_t glyph;
    std::wstring value;
    const wchar_t* label;
    int tone;
};

std::vector<Card> summaryCards() {
    const bool programs = app.page == Page::Programs, review = app.page == Page::Review;
    const auto knownSize = fixmere_uninstaller::displaySize(app.totalKB);
    const auto checked = countChecked();
    if (programs) return {
        {0xE74C, std::to_wstring(app.programs.size()) + (knownSize.empty() ? L"" : L"  \u00B7  " + knownSize),
         app.unwantedOnly ? L"Flagged for review" :
         app.systemApps ? (app.storeView ? L"Frameworks and system apps" : L"System components and updates") :
         app.storeView ? L"Store apps" : L"Installed programs", 0},
        {0xE71C, std::to_wstring(app.shown), L"Shown by filter", 0},
        {0xE73A, std::to_wstring(checked), L"Ticked for batch", checked ? 1 : 0}
    };
    std::vector<Card> cards{{0xE81C, std::to_wstring(app.shown), review ? L"Leftovers found" : L"Cleanup records", 0}};
    if (review) cards.push_back({0xE73A, std::to_wstring(checked), L"Ticked for cleanup", checked ? 2 : 0});
    return cards;
}

void drawSummary(HDC dc, RECT area) {
    HBRUSH back = CreateSolidBrush(ui::ground);
    FillRect(dc, &area, back);
    DeleteObject(back);
    const auto cards = summaryCards();
    const int count = static_cast<int>(cards.size());
    const int gap = ui::d(8), width = (static_cast<int>(area.right - area.left) - gap * (count - 1)) / count;
    const bool compact = width < ui::d(176);
    for (int i = 0; i < count; ++i) {
        const auto& card = cards[static_cast<size_t>(i)];
        RECT tile{area.left + i * (width + gap), area.top,
                  i == count - 1 ? area.right : area.left + i * (width + gap) + width, area.bottom};
        ui::roundRect(dc, tile, ui::d(8), ui::white, ui::hairline());
        const int discSize = ui::d(compact ? 22 : 32);
        const int discTop = compact ? tile.top + ui::d(5) : (tile.top + tile.bottom - discSize) / 2;
        RECT disc{tile.left + ui::d(9), discTop, tile.left + ui::d(9) + discSize, discTop + discSize};
        COLORREF tint, strong;
        ui::tone(card.tone, tint, strong);
        ui::roundRect(dc, disc, discSize / 2, card.tone ? tint : ui::tintAccent(), CLR_NONE);
        ui::glyph(dc, disc, card.glyph, card.tone ? strong : ui::accent, compact ? 11 : 14);
        if (compact) {
            drawWords(dc, card.value, {disc.right + ui::d(5), disc.top, tile.right - ui::d(5), disc.bottom},
                      ui::strong, card.tone ? strong : ui::ink);
            drawWords(dc, card.label, {disc.left, disc.bottom, tile.right - ui::d(5), tile.bottom - ui::d(3)},
                      ui::captionFont, ui::muted);
        } else {
            ui::stat(dc, {disc.right + ui::d(9), tile.top + ui::d(2), tile.right - ui::d(8),
                          tile.bottom - ui::d(4)}, card.value, card.label, card.tone ? card.tone : -1);
        }
    }
}

struct BannerText {
    int level = 0;
    std::wstring headline, detail;
};

BannerText bannerText() {
    BannerText text;
    auto& [level, headline, detail] = text;
    if (app.busy) {
        headline = app.statusText;
        detail = L"Fixmere Uninstaller will update this view when the operation finishes.";
    } else if (app.preview || !app.elevated) {
        headline = app.preview ? L"Read-only preview" : L"Administrator rights required";
        detail = L"Removal and restore require the administrator edition.";
    } else if (app.page == Page::Review) {
        level = 2;
        headline = L"Review the leftovers before cleanup";
        detail = L"Check each path and reason. Only ticked items will be removed.";
    } else if (app.page == Page::History) {
        headline = L"Cleanup history";
        detail = L"Select a cleanup record to restore its backed-up entries.";
    } else if (const auto strong = std::count_if(app.verdicts.begin(), app.verdicts.end(),
                   [](const fixmere_uninstaller::Verdict& v) { return v.level == fixmere_uninstaller::Level::Unwanted; }),
               look = std::count_if(app.verdicts.begin(), app.verdicts.end(),
                   [](const fixmere_uninstaller::Verdict& v) { return v.level == fixmere_uninstaller::Level::Look; }); strong || look) {
        level = strong ? 2 : 1;
        headline = std::to_wstring(strong) + L" often unwanted, " + std::to_wstring(look) + L" worth a look";
        detail = L"Tick suggested ticks the often-unwanted ones for Batch remove, except security software; ask the owner before removing.";
    } else if (app.storeView && !app.storeLoaded) {
        headline = L"Listing Store apps…";
        detail = L"Windows can take up to a minute to answer.";
    } else {
        level = 1;
        headline = L"Select a program, then choose Remove";
        detail = L"Review any leftovers before Fixmere Uninstaller deletes them.";
    }
    return text;
}

// The cards and the banner are painted; their window text is what a screen reader reads.
void describeCards() {
    std::wstring cards;
    for (const auto& card : summaryCards()) cards += (cards.empty() ? L"" : L". ") + std::wstring(card.label) + L": " + card.value;
    const auto text = bannerText();
    const auto banner = text.headline + L". " + text.detail;
    if (input(app.summary) != cards) label(app.summary, cards);
    if (input(app.banner) != banner) label(app.banner, banner);
}

void drawBanner(HDC dc, RECT area) {
    const auto [level, headline, detail] = bannerText();
    ui::banner(dc, area, level, headline, ui::ground, ui::d(30));
    drawWords(dc, detail, {area.left + ui::d(50), area.top + ui::d(28),
                        area.right - ui::d(12), area.bottom - ui::d(6)}, ui::captionFont, ui::muted);
}

void layout() {
    if (!app.list) return;
    RECT area{};
    GetClientRect(app.window, &area);
    const int w = MulDiv(area.right, 96, static_cast<int>(ui::dpi));
    const int h = MulDiv(area.bottom, 96, static_cast<int>(ui::dpi));
    constexpr int pad = 16;
    const bool programs = app.page == Page::Programs;
    const bool review = app.page == Page::Review;
    const bool compact = w < 640;
    const bool tight = h < 560; // 200% on a small screen: the figures give their rows to the list and the details
    const int top = tight ? 114 : 174;
    const bool rail = programs && w >= 1030;
    const bool hasDetail = (GetWindowLongW(app.details, GWL_STYLE) & WS_VISIBLE) != 0;
    const bool wrapFooter = (review && (compact || w < 900)) || (programs && w < 900); // these actions need two rows below 900
    const int footer = h - (wrapFooter ? 91 : 57), bottom = footer - 10;
    ui::place(ui::brandControl, 16, 11, 28, 28);
    const int titleWidth = ui::labelWidth(app.heading), subtitleX = 52 + titleWidth + 14, subtitleRoom = w - 332 - subtitleX;
    ui::place(app.heading, 52, 10, titleWidth, 30);
    ShowWindow(app.subtitle, compact || subtitleRoom < 120 ? SW_HIDE : SW_SHOWNA);
    ui::place(app.subtitle, subtitleX, 10, std::max(1, subtitleRoom), 30);
    ui::place(app.programsTab, w - pad - 298, 10, 96, 30);
    ui::place(app.storeTab, w - pad - 194, 10, 104, 30);
    ui::place(app.historyTab, w - pad - 82, 10, 82, 30);
    ShowWindow(app.summary, tight ? SW_HIDE : SW_SHOWNA);
    ui::place(app.summary, pad, 48, w - 2 * pad, 52);
    ui::place(app.banner, pad, top - 66, w - 2 * pad, 56);

    ui::clearCards(app.window);
    const int contentWidth = w - 2 * pad;
    const int railWidth = std::clamp(contentWidth / 3, 310, 410);
    const int listCardWidth = rail ? contentWidth - railWidth - 10 : contentWidth;
    const bool stacked = compact || listCardWidth - 563 < 220; // the view switch gets its own row when search would be too narrow
    const int listTop = top + (programs ? (stacked ? 111 : 77) : 35);
    // On a short window (200% on a small screen) the details give way first: the list keeps its header and about three rows.
    const int stripHeight = std::max(36, std::min(hasDetail ? (programs ? 148 : 82) : 36, bottom - listTop - 118));
    const int listBottom = rail ? bottom : bottom - stripHeight - 8;
    ui::card(app.window, pad, top, listCardWidth, listBottom - top);
    ui::place(app.listTitle, pad + 14, listTop - 29, listCardWidth - 28, 25);

    if (programs) {
        const int x = pad + 12, y = top + 12;
        const int searchWidth = listCardWidth - (stacked ? 24 : 587);
        ui::place(app.search, x, y, searchWidth, 30);
        ui::placePx(app.search, ui::d(x) + ui::d(32), (ui::d(y) + ui::d(y + 30) - ui::d(20)) / 2,
                    ui::d(x + searchWidth) - ui::d(x) - ui::d(41), ui::d(20));
        ui::place(app.searchLabel, x + 7, y + 4, 22, 22);
        const int groupX = stacked ? x : x + searchWidth + 12;
        const int switchesY = stacked ? y + 35 : y;
        ui::place(app.group, groupX, switchesY, 178, 30);
        ui::place(app.userApps, groupX + 183, switchesY, 100, 30);
        ui::place(app.system, groupX + 287, switchesY, 112, 30);
        ui::place(app.unwantedView, groupX + 403, switchesY, 148, 30);
    }

    ui::place(app.list, pad + 8, listTop, listCardWidth - 16, listBottom - listTop - 8);
    const int detailX = rail ? pad + listCardWidth + 10 : pad;
    const int detailY = rail ? top : listBottom + 8;
    const int detailWidth = rail ? railWidth : contentWidth;
    ui::card(app.window, detailX, detailY, detailWidth, bottom - detailY);
    ui::place(app.detailTitle, detailX + 12, detailY + 5, detailWidth - 24, 26);
    ui::place(app.details, detailX + 12, detailY + 34, detailWidth - 24, bottom - detailY - 42);

    const int scrollbar = MulDiv(ui::scrollbarWidth(app.list), 96, static_cast<int>(ui::dpi));
    const int room = listCardWidth - 16 - scrollbar - 2;
    // Every new column width would repaint the whole list at once (six times, about 110 ms); it repaints once below.
    SendMessageW(app.list, WM_SETREDRAW, FALSE, 0);
    if (programs) {
        const bool showLocation = room >= 865;
        const int version = 69, size = 86, installed = 86;
        const int remaining = room - version - size - installed;
        const int name = remaining * (showLocation ? 41 : 61) / 100;
        const int publisher = showLocation ? remaining * 28 / 100 : remaining - name;
        const int widths[] = {name, publisher, version, size, installed,
                              showLocation ? remaining - name - publisher : 0};
        for (int i = 0; i < 6; ++i) ListView_SetColumnWidth(app.list, i, ui::d(widths[i]));
    } else if (review) {
        ListView_SetColumnWidth(app.list, 0, ui::d(room / 2));
        ListView_SetColumnWidth(app.list, 1, ui::d(118));
        ListView_SetColumnWidth(app.list, 2, ui::d(room - room / 2 - 118));
    } else {
        ListView_SetColumnWidth(app.list, 0, ui::d(room));
    }
    SendMessageW(app.list, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(app.list, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
    ui::wholeRows(app.list, 0);

    ui::actionBar(app.window, footer);
    int y = footer + 12, x = pad;
    if (programs) {
        ui::place(app.remove, x, y, 86, 32); x += 94;
        ui::place(app.forced, x, y, 126, 32); x += 134;
        ui::place(app.batch, x, y, 120, 32); x += 128;
        ui::place(app.suggest, x, y, 118, 32); x += 126;
        if (wrapFooter) { x = pad; y += 36; }
    } else if (review) {
        ui::place(app.erase, x, y, 140, 32); x += 148;
        ui::place(app.tickAll, x, y, 102, 32); x += 110;
        ui::place(app.back, x, y, 102, 32); x += 110;
        if (wrapFooter) { x = pad; y += 36; }
    } else {
        ui::place(app.restore, x, y, 110, 32); x += 118;
    }
    ui::place(app.save, x, y, 110, 32); x += 120;
    ui::place(app.status, x, y, w - pad - 90 - x, 32);
    ui::place(app.close, w - pad - 80, y, 80, 32);
    ui::laidOut(app.window);
}

void columns(std::initializer_list<const wchar_t*> names) {
    while (ListView_DeleteColumn(app.list, 0)) {}
    int index = 0;
    for (const auto* name : names) {
        LVCOLUMNW column{};
        column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        column.pszText = const_cast<wchar_t*>(name);
        column.cx = 100;
        column.fmt = app.page == Page::Programs && index == Size ? LVCFMT_RIGHT : LVCFMT_LEFT;
        ListView_InsertColumn(app.list, index, &column);
        ++index;
    }
}

void sortArrow() {
    constexpr const wchar_t* names[] = {L"Program", L"Publisher", L"Version", L"Size", L"Installed", L"Install location"};
    for (int i = 0; i < static_cast<int>(std::size(names)); ++i) {
        std::wstring name = names[i];
        if (i == app.sort) name += app.ascending ? L" ▴" : L" ▾";
        LVCOLUMNW column{};
        column.mask = LVCF_TEXT;
        column.pszText = name.data();
        ListView_SetColumn(app.list, i, &column);
    }
}

void setPage(Page page) {
    app.page = page;
    const bool programs = page == Page::Programs, review = page == Page::Review;
    HWND tabs[] = {app.programsTab, app.storeTab, app.historyTab};
    ui::choose(tabs, 3, page == Page::History ? 2 : app.storeView ? 1 : 0);
    for (HWND control : {app.searchLabel, app.search, app.group, app.userApps, app.system, app.unwantedView, app.remove, app.forced, app.batch, app.suggest}) {
        ShowWindow(control, programs ? SW_SHOWNA : SW_HIDE);
    }
    for (HWND control : {app.erase, app.tickAll, app.back}) ShowWindow(control, review ? SW_SHOWNA : SW_HIDE);
    ShowWindow(app.restore, page == Page::History ? SW_SHOWNA : SW_HIDE);
    app.updatingList = true;
    app.rows.clear();
    ListView_SetItemCountEx(app.list, 0, 0);
    ListView_SetImageList(app.list, page == Page::History ? nullptr : app.checks, LVSIL_STATE);
    if (programs) {
        columns({L"Program", L"Publisher", L"Version", L"Size", L"Installed", L"Install location"});
        sortArrow();
        label(app.listTitle, listHeading(app.storeAccount.name));
    } else if (review) {
        columns({L"Leftover", L"Type", L"Reason"});
        label(app.listTitle, L"Leftovers found");
    } else {
        app.history = fixmere_uninstaller_journal::history();
        columns({L"Cleanup record"});
        label(app.listTitle, L"Cleanup records");
    }
    label(app.list, input(app.listTitle));
    displayRows(false);
    layout();
}

void toggleRow(int index) {
    const auto* row = rowAt(index);
    if (!canTick() || !row || !row->group.empty()) return;
    if (app.page == Page::Programs) {
        const auto& program = app.programs[row->index];
        if (!app.ticks.erase(tickId(program))) app.ticks.emplace(tickId(program), program);
    } else {
        auto& match = app.matches[row->index];
        match.checked = !match.checked;
    }
    ListView_RedrawItems(app.list, index, index);
    NotifyWinEvent(EVENT_OBJECT_STATECHANGE, app.list, OBJID_CLIENT, static_cast<LONG>(index + 1));
    updateActions();
}

struct IconGroup {
    long position;
    HRSRC resource = nullptr;
};

BOOL CALLBACK findIconGroup(HMODULE module, LPCWSTR type, LPWSTR name, LONG_PTR data) {
    auto& search = *reinterpret_cast<IconGroup*>(data);
    if (search.position-- != 0) return TRUE;
    search.resource = FindResourceW(module, name, type);
    return FALSE;
}

// A Store app's own tile icon, from the entry the Start menu shows ("shell:AppsFolder\<app id>").
HICON storeIcon(const std::wstring& path) {
    IShellItemImageFactory* factory = nullptr;
    if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&factory)))) return nullptr;
    const int pixels = ui::d(20);
    HBITMAP colour = nullptr;
    const HRESULT got = factory->GetImage(SIZE{pixels, pixels}, SIIGBF_ICONONLY, &colour);
    factory->Release();
    if (FAILED(got) || !colour) return nullptr;
    // Some apps ship a white icon meant for a coloured tile; it would be invisible here, so the generic icon is better.
    std::vector<DWORD> bits(static_cast<std::size_t>(pixels) * pixels);
    BITMAPINFO shape{};
    shape.bmiHeader = {sizeof(BITMAPINFOHEADER), pixels, -pixels, 1, 32, BI_RGB};
    HDC screen = GetDC(nullptr);
    const int read = GetDIBits(screen, colour, 0, static_cast<UINT>(pixels), bits.data(), &shape, DIB_RGB_COLORS);
    ReleaseDC(nullptr, screen);
    if (read && std::none_of(bits.begin(), bits.end(), [](DWORD c) {
            // premultiplied: a white pixel has each colour equal to its alpha
            const int a = static_cast<int>(c >> 24);
            return a > 40 && (a - GetRValue(c) > 24 || a - GetGValue(c) > 24 || a - GetBValue(c) > 24);
        })) {
        DeleteObject(colour);
        return nullptr;
    }
    HBITMAP mask = CreateBitmap(pixels, pixels, 1, 1, nullptr);
    ICONINFO info{TRUE, 0, 0, mask, colour};
    HICON icon = mask ? CreateIconIndirect(&info) : nullptr;
    if (mask) DeleteObject(mask);
    DeleteObject(colour);
    return icon;
}

HICON programIcon(const std::wstring& spec) {
    auto path = fixmere_uninstaller::trim(spec);
    long position = 0;
    const auto comma = path.rfind(L',');
    if (comma != std::wstring::npos) {
        const auto offset = fixmere_uninstaller::trim(path.substr(comma + 1));
        wchar_t* end = nullptr;
        const long value = std::wcstol(offset.c_str(), &end, 10);
        if (!offset.empty() && !*end) {
            position = value;
            path = fixmere_uninstaller::trim(path.substr(0, comma));
        }
    }
    if (path.size() >= 2 && path.front() == L'"' && path.back() == L'"') path = path.substr(1, path.size() - 2);
    path = fixmere_uninstaller_live::nativePath(std::move(path));
    if (path.empty() || GetDriveTypeW(path.substr(0, 3).c_str()) != DRIVE_FIXED) return nullptr;
    HANDLE file = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) return nullptr;
    HICON icon = nullptr;
    if (bench_log::plainHandle(file, bench_log::longPathOf(path))) {
        const int pixels = ui::d(20);
        const auto dot = path.find_last_of(L'.');
        const auto extension = dot == std::wstring::npos ? L"" : fixmere_uninstaller::lower(path.substr(dot));
        if (extension == L".ico") {
            icon = reinterpret_cast<HICON>(LoadImageW(nullptr, path.c_str(), IMAGE_ICON, pixels, pixels, LR_LOADFROMFILE));
        } else if (extension == L".exe" || extension == L".dll") {
            // Map resources without loading program code or calling its entry point.
            HMODULE module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
            if (module) {
                IconGroup group{position};
                if (position < 0 && position >= -65535) {
                    group.resource = FindResourceW(module, MAKEINTRESOURCEW(static_cast<WORD>(-position)), RT_GROUP_ICON);
                } else if (position >= 0) {
                    EnumResourceNamesW(module, RT_GROUP_ICON, findIconGroup, reinterpret_cast<LONG_PTR>(&group));
                }
                if (group.resource) {
                    const DWORD groupSize = SizeofResource(module, group.resource);
                    HGLOBAL groupData = LoadResource(module, group.resource);
                    auto* bytes = static_cast<BYTE*>(LockResource(groupData));
                    if (bytes && groupSize >= 6) {
                        const unsigned count = static_cast<unsigned>(bytes[4]) | (static_cast<unsigned>(bytes[5]) << 8);
                        if (count && count <= (groupSize - 6) / 14) {
                            const int id = LookupIconIdFromDirectoryEx(bytes, TRUE, pixels, pixels, LR_DEFAULTCOLOR);
                            if (id > 0 && id <= 65535) {
                                HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(static_cast<WORD>(id)), RT_ICON);
                                if (resource) {
                                    const DWORD size = SizeofResource(module, resource);
                                    HGLOBAL data = LoadResource(module, resource);
                                    auto* image = static_cast<BYTE*>(LockResource(data));
                                    if (image && size) {
                                        icon = CreateIconFromResourceEx(image, size, TRUE, 0x00030000, pixels, pixels, LR_DEFAULTCOLOR);
                                    }
                                }
                            }
                        }
                    }
                }
                FreeLibrary(module);
            }
        }
    }
    CloseHandle(file);
    return icon;
}

int imageIndex(const Program& program) {
    if (program.icon.empty()) return 0;
    const auto found = app.iconIndices.find(program.icon);
    if (found != app.iconIndices.end()) return found->second;
    int index = 0;
    if (HICON icon = program.store ? storeIcon(program.icon) : programIcon(program.icon)) {
        index = std::max(0, ImageList_AddIcon(app.icons, icon));
        DestroyIcon(icon);
    }
    app.iconIndices.emplace(program.icon, index);
    return index;
}

void makeImages() {
    const int width = ui::d(20), height = width;
    HIMAGELIST oldChecks = app.checks, oldIcons = app.icons;
    app.checks = ImageList_Create(width, height, ILC_COLOR24 | ILC_MASK, 2, 0);
    // Transparent state images keep the native checkbox state and hit-test area.
    HBITMAP pixels = CreateBitmap(width, height, 1, 1, nullptr);
    HBITMAP mask = CreateBitmap(width, height, 1, 1, nullptr);
    HDC dc = CreateCompatibleDC(nullptr);
    const auto oldBitmap = SelectObject(dc, mask);
    PatBlt(dc, 0, 0, width, height, WHITENESS);
    SelectObject(dc, pixels);
    PatBlt(dc, 0, 0, width, height, BLACKNESS);
    SelectObject(dc, oldBitmap);
    DeleteDC(dc);
    ImageList_Add(app.checks, pixels, mask);
    ImageList_Add(app.checks, pixels, mask);
    DeleteObject(mask);
    DeleteObject(pixels);

    app.iconIndices.clear();
    app.icons = ImageList_Create(width, height, ILC_COLOR32 | ILC_MASK, 1, 16);
    HICON icon = LoadIconW(nullptr, IDI_APPLICATION);
    if (icon) ImageList_AddIcon(app.icons, icon);
    ListView_SetImageList(app.list, app.icons, LVSIL_SMALL);
    ListView_SetImageList(app.list, app.page == Page::History ? nullptr : app.checks, LVSIL_STATE);
    if (oldChecks) ImageList_Destroy(oldChecks);
    if (oldIcons) ImageList_Destroy(oldIcons);
}

void sortBy(int column) {
    if (app.page != Page::Programs || app.busy) return;
    if (column != Name && column != Publisher && column != Size && column != Date) return;
    if (app.sort == column) app.ascending = !app.ascending;
    else { app.sort = static_cast<Column>(column); app.ascending = true; }
    sortArrow();
    displayRows();
}

// Right click, the menu key or Shift+F10 on the list: what a click on a column header does.
void sortMenu(POINT at) {
    if (app.page != Page::Programs || app.busy) return;
    if (at.x == -1 && at.y == -1) { // from the keyboard: at the selected row, or the top of the list
        RECT row{};
        const int index = selectedRow();
        at = {ui::d(40), ui::d(30)};
        if (index >= 0 && ListView_IsItemVisible(app.list, index) && ListView_GetItemRect(app.list, index, &row, LVIR_LABEL)) at.y = row.bottom;
        ClientToScreen(app.list, &at);
    }
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    const std::pair<Column, const wchar_t*> items[] = {{Name, L"Sort by program"}, {Publisher, L"Sort by publisher"}, {Size, L"Sort by size"}, {Date, L"Sort by install date"}};
    int id = SortName;
    for (const auto& [column, text] : items)
        AppendMenuW(menu, MF_STRING | (app.sort == column ? MF_CHECKED : 0u), static_cast<UINT_PTR>(id++), text);
    const int pick = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, 0, app.window, nullptr);
    DestroyMenu(menu);
    if (pick) SendMessageW(app.window, WM_COMMAND, static_cast<WPARAM>(pick), 0);
}

LRESULT listNotify(NMHDR* notice) {
    switch (notice->code) {
    case NM_CUSTOMDRAW: return drawRow(*reinterpret_cast<NMLVCUSTOMDRAW*>(notice));
    case LVN_GETDISPINFOW: {
        auto& item = reinterpret_cast<NMLVDISPINFOW*>(notice)->item;
        const auto* row = rowAt(item.iItem);
        if (!row) return 0;
        if ((item.mask & LVIF_TEXT) && item.pszText && item.cchTextMax > 0) {
            wcsncpy_s(item.pszText, static_cast<size_t>(item.cchTextMax), cell(*row, item.iSubItem).c_str(), _TRUNCATE);
        }
        if (item.mask & LVIF_IMAGE) {
            item.iImage = row->group.empty() && app.page == Page::Programs ? imageIndex(app.programs[row->index]) : I_IMAGENONE;
        }
        if (item.mask & LVIF_STATE) {
            item.stateMask = LVIS_STATEIMAGEMASK;
            const int image = !row->group.empty() || app.page == Page::History ? 0 : ticked(*row) ? 2 : 1;
            item.state = INDEXTOSTATEIMAGEMASK(image);
        }
        return 0;
    }
    case LVN_COLUMNCLICK:
        sortBy(reinterpret_cast<NMLISTVIEW*>(notice)->iSubItem);
        return 0;
    case LVN_ITEMCHANGED:
    case LVN_ODSTATECHANGED:
        if (!app.updatingList) updateActions();
        return 0;
    case LVN_KEYDOWN:
        if (reinterpret_cast<NMLVKEYDOWN*>(notice)->wVKey == VK_SPACE) toggleRow(selectedRow());
        return 0;
    case NM_CLICK: {
        LVHITTESTINFO hit{};
        hit.pt = reinterpret_cast<NMITEMACTIVATE*>(notice)->ptAction;
        const int index = ListView_HitTest(app.list, &hit);
        if (hit.flags & LVHT_ONITEMSTATEICON) toggleRow(index);
        return 0;
    }
    }
    return 0;
}

bool confirm(const wchar_t* instruction, const std::wstring& content, const std::wstring& details,
             const wchar_t* action) {
    return ui::ask(app.window, Caption, instruction, content.c_str(), details,
                   {Proceed, action}, L"Cancel") == Proceed;
}

std::wstring commandText(const Command& command) {
    return L"\"" + command.executable + L"\"" +
           (command.arguments.empty() ? L"" : L" " + command.arguments);
}

void startWork(Work work, const wchar_t* busy, std::function<WorkResult()> action) {
    if (!canChange()) return;
    app.busy = true;
    stay_awake::set(true);
    app.work = work;
    say(busy);
    updateActions();
    const HWND target = app.window;
    try {
        app.worker = std::thread([target, action = std::move(action)] {
            const HRESULT apartment = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            try {
                app.result = action();
            } catch (...) {
                app.result = {};
                app.result.message = L"Fixmere Uninstaller could not finish this operation.";
                app.result.lines.push_back(app.result.message);
            }
            if (SUCCEEDED(apartment)) CoUninitialize();
            app.ready = true;
            PostMessageW(target, WorkReady, 0, 0);
        });
    } catch (const std::system_error&) {
        app.busy = false;
        stay_awake::set(false);
        say(L"Could not start the operation.");
        updateActions();
    }
}

void scanAfter(std::vector<Removal> removals, std::vector<Program> targets,
               std::vector<std::wstring> notes = {}, bool restorePoint = false) {
    const bool forced = removals.empty();
    startWork(Work::Scan, forced ? L"Scanning for leftovers…" : restorePoint ? L"Making a restore point, then running the uninstallers…" :
              L"Waiting for the uninstaller and its child processes…",
              [removals = std::move(removals), targets = std::move(targets), notes = std::move(notes),
               inventory = app.inventory, restorePoint]() mutable {
        WorkResult result;
        result.lines = std::move(notes);
        if (restorePoint) {
            bool ready = false, recent = false;
            const auto said = fixmere_uninstaller_live::restorePoint(ready, &recent);
            if (recent) {
                result.keptPoint = true;
                result.keptPointText = fixmere_uninstaller_live::latestRestorePoint();
                result.waiting = std::move(removals);
                return result;
            }
            result.lines.push_back(L"Restore point — " + said);
            if (!ready) {
                result.noPoint = true;
                result.waiting = std::move(removals);
                return result;
            }
        }
        bool restart = false;
        size_t notStarted = 0;
        for (auto& removal : removals) {
            if (restart) {
                ++notStarted;
                result.lines.push_back(removal.program.name + L" — not started. Restart Windows, then remove it.");
                continue;
            }
            bool completed = false;
            const auto outcome = fixmere_uninstaller_live::runUninstaller(removal.command, completed, std::move(removal.pin));
            result.lines.push_back(removal.program.name + L" — " + outcome);
            if (completed && !removal.program.store &&
                fixmere_uninstaller_live::stillInstalled(removal.program, fixmere_uninstaller_live::programs())) {
                result.lines.push_back(removal.program.name + L" is still installed. Its uninstaller was closed, cancelled or is still open, so nothing of it is offered for cleanup.");
                completed = false;
            }
            if (completed) targets.push_back(removal.program);
            restart = restart || fixmere_uninstaller_live::restartPending(outcome);
        }
        if (!targets.empty()) result.matches = fixmere_uninstaller_live::scan(targets, inventory);
        if (notStarted) result.message = L"Restart Windows to finish. " + std::to_wstring(notStarted) +
            (notStarted == 1 ? L" uninstaller was" : L" uninstallers were") + L" not started; see the report.";
        else if (targets.empty()) result.message = L"No uninstall completed. See the report for details.";
        else if (result.matches.empty()) result.message = L"No matching leftovers found.";
        else result.message = L"Choose the leftovers to remove.";
        if (result.matches.empty()) result.lines.push_back(result.message);
        result.targets = std::move(targets);
        return result;
    });
}

void removeOne() {
    const auto* row = selected();
    if (!canChange() || app.page != Page::Programs || !row) return;
    const Program program = app.programs[row->index];
    if (program.store && !app.storeAccount.canRemove()) { say(app.storeAccount.blockedReason()); return; }
    // Fresh check: app.storeAccount is only filled when the Store list loads.
    if (program.source == fixmere_uninstaller::Source::HKCU && !fixmere_uninstaller_live::storeAccount().canRemove()) { say(fixmere_uninstaller_live::perUserBlocked); return; }
    auto interactive = fixmere_uninstaller_live::command(program, false);
    auto quiet = fixmere_uninstaller_live::command(program, true);
    auto normalPin = fixmere_uninstaller_live::reviewExecutable(interactive);
    auto quietPin = fixmere_uninstaller_live::reviewExecutable(quiet);
    const auto normalOk = static_cast<bool>(normalPin), quietOk = static_cast<bool>(quietPin);
    if (!normalOk && !quietOk) {
        say(L"The uninstaller is unavailable. Use Forced removal to scan from the program entry.");
        return;
    }

    std::vector<TASKDIALOG_BUTTON> buttons;
    if (normalOk) buttons.push_back({Interactive, L"Run uninstaller"});
    if (quietOk) buttons.push_back({Quiet, L"Run quiet uninstaller"});
    buttons.push_back({IDCANCEL, L"Cancel"});
    const auto title = L"Uninstall " + program.name + L"?";
    const std::wstring rights = program.source == fixmere_uninstaller::Source::HKCU ? L"standard-user rights" : L"administrator rights";
    std::wstring content = L"Fixmere Uninstaller will run the selected command with " + rights + L". You can then review leftovers.";
    const auto addReview = [&](const wchar_t* heading, const Command& cmd, const fixmere_uninstaller_live::LaunchPin& pin) {
        if (!pin) return;
        content += L"\r\n\r\n" + std::wstring(heading) + L"\r\n" + commandText(cmd);
        const auto warning = fixmere_uninstaller_live::executableWarning(cmd, pin);
        if (!warning.empty()) content += L"\r\n" + warning;
    };
    addReview(L"Uninstaller", interactive, normalPin);
    addReview(L"Quiet uninstaller", quiet, quietPin);
    TASKDIALOGCONFIG dialog{};
    dialog.cbSize = sizeof(dialog);
    dialog.hwndParent = app.window;
    dialog.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT;
    dialog.pszWindowTitle = Caption;
    dialog.pszMainIcon = TD_WARNING_ICON;
    dialog.pszMainInstruction = title.c_str();
    dialog.pszContent = content.c_str();
    dialog.cButtons = static_cast<UINT>(buttons.size());
    dialog.pButtons = buttons.data();
    dialog.nDefaultButton = IDCANCEL;
    const int choice = ui::askConfig(dialog);
    if (choice == Interactive && normalOk) {
        quietPin.reset();
        scanAfter({{program, std::move(interactive), std::move(normalPin)}}, {});
    } else if (choice == Quiet && quietOk) {
        normalPin.reset();
        scanAfter({{program, std::move(quiet), std::move(quietPin)}}, {});
    }
}

void forceOne() {
    const auto* row = selected();
    if (!canChange() || app.page != Page::Programs || !row) return;
    const Program program = app.programs[row->index];
    const auto text = L"Scan for leftovers from the entry for " + program.name + L". Use this when its uninstaller is missing or broken.";
    if (confirm(L"Scan for forced removal?", text, {}, L"Scan for leftovers")) {
        scanAfter({}, {program}, {L"Forced removal scan — " + program.name});
    }
}

void tickSuggested() {
    if (!canTick() || app.page != Page::Programs) return;
    size_t added = 0;
    for (const auto& row : app.rows) {
        if (!row.group.empty() || !app.verdicts[row.index].tickable) continue;
        const auto& program = app.programs[row.index];
        added += app.ticks.emplace(tickId(program), program).second ? 1 : 0;
    }
    InvalidateRect(app.list, nullptr, FALSE);
    say(L"Ticked " + std::to_wstring(added) + L" suggested program(s). Untick any the owner still uses.");
    updateActions();
}

// Every ticked entry, from Programs and Store apps: quiet uninstallers first, then the ones that need their own window.
void removeBatch() {
    if (!canChange() || app.page != Page::Programs || app.ticks.empty()) return;
    std::vector<Removal> quiet, windowed;
    std::vector<std::wstring> notes;
    std::wstring details;
    bool writableFolders = false;
    const bool ownDesktop = fixmere_uninstaller_live::storeAccount().canRemove();
    for (const auto& [id, program] : app.ticks) {
        if (program.store && !app.storeAccount.canRemove()) {
            notes.push_back(L"Kept " + program.name + L" — " + app.storeAccount.blockedReason());
            continue;
        }
        if (program.source == fixmere_uninstaller::Source::HKCU && !ownDesktop) {
            notes.push_back(L"Kept " + program.name + L" — " + fixmere_uninstaller_live::perUserBlocked);
            continue;
        }
        auto command = fixmere_uninstaller_live::command(program, true);
        auto pinned = fixmere_uninstaller_live::reviewExecutable(command);
        auto* list = &quiet;
        if (!pinned) {
            command = fixmere_uninstaller_live::command(program, false);
            pinned = fixmere_uninstaller_live::reviewExecutable(command);
            list = &windowed;
        }
        if (!pinned) {
            notes.push_back(L"Kept " + program.name + L" — no available uninstaller. Use Forced removal for its leftovers.");
            continue;
        }
        details += program.name + (list == &windowed ? L" (opens its own window)" : L"") + L"\r\n" + commandText(command) + L"\r\n";
        const auto warning = fixmere_uninstaller_live::executableWarning(command, pinned);
        if (!warning.empty()) {
            writableFolders = true;
            details += warning + L"\r\n";
        }
        details += L"\r\n";
        list->push_back({program, std::move(command), std::move(pinned)});
    }
    for (const auto& note : notes) details += note + L"\r\n";
    if (quiet.empty() && windowed.empty()) {
        app.reportLines = std::move(notes);
        say(L"None of the ticked programs has an available uninstaller.");
        updateActions();
        return;
    }

    std::wstring content;
    if (!quiet.empty()) content = std::to_wstring(quiet.size()) + L" quiet uninstaller(s) run first, without windows.";
    if (!windowed.empty())
        content += (content.empty() ? L"" : L" ") + std::to_wstring(windowed.size()) +
                   L" program(s) have no quiet uninstaller: with Run all, their own uninstallers open one after another, so stay at the PC.";
    content += L" Machine-wide uninstallers run with administrator rights, per-user ones with standard-user rights. "
               L"One leftover review follows. Open the details to review the commands.";
    if (writableFolders) content += L" Review the warning for any folder a standard user may be able to change.";
    if (!notes.empty()) content += L" " + std::to_wstring(notes.size()) + L" program(s) will be kept.";
    const auto all = L"Run all " + std::to_wstring(quiet.size() + windowed.size());
    std::vector<TASKDIALOG_BUTTON> buttons{{Interactive, all.c_str()}};
    if (!quiet.empty() && !windowed.empty()) buttons.push_back({Quiet, L"Quiet only"});
    buttons.push_back({IDCANCEL, L"Cancel"});
    TASKDIALOGCONFIG dialog{};
    dialog.cbSize = sizeof(dialog);
    dialog.hwndParent = app.window;
    dialog.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT | TDF_VERIFICATION_FLAG_CHECKED;
    dialog.pszWindowTitle = Caption;
    dialog.pszMainIcon = TD_WARNING_ICON;
    dialog.pszMainInstruction = L"Uninstall the ticked programs?";
    dialog.pszContent = content.c_str();
    dialog.pszExpandedInformation = details.c_str();
    dialog.pszVerificationText = L"Create a restore point first";
    dialog.cButtons = static_cast<UINT>(buttons.size());
    dialog.pButtons = buttons.data();
    dialog.nDefaultButton = IDCANCEL;
    int choice = IDCANCEL;
    BOOL restorePoint = TRUE;
    if (FAILED(ui::taskDialog(&dialog, &choice, nullptr, &restorePoint)) || (choice != Interactive && choice != Quiet)) return;
    if (choice == Quiet) {
        for (const auto& removal : windowed) notes.push_back(L"Kept " + removal.program.name + L" — no quiet uninstaller; Quiet only was chosen.");
        windowed.clear();
    }
    for (auto& removal : windowed) quiet.push_back(std::move(removal));
    scanAfter(std::move(quiet), {}, std::move(notes), restorePoint != FALSE);
}

WorkResult operationResult(const fixmere_uninstaller_journal::Outcome& outcome) {
    WorkResult result;
    result.lines = outcome.lines;
    result.message = std::to_wstring(outcome.succeeded) + L" completed";
    if (outcome.failed) result.message += L", " + std::to_wstring(outcome.failed) + L" failed";
    result.message += L". See the report for details.";
    if (!outcome.location.empty()) result.lines.push_back(L"Journal location — " + outcome.location);
    result.lines.push_back(result.message);
    return result;
}

void tickAllLeftovers() {
    if (!canTick() || app.page != Page::Review) return;
    const bool tick = countChecked() != app.matches.size();
    for (auto& match : app.matches) match.checked = tick;
    InvalidateRect(app.list, nullptr, FALSE);
    for (size_t i = 0; i < app.rows.size(); ++i) NotifyWinEvent(EVENT_OBJECT_STATECHANGE, app.list, OBJID_CLIENT, static_cast<LONG>(i + 1));
    updateActions();
}

void removeChecked() {
    if (!canChange() || app.page != Page::Review || countChecked() == 0) return;
    auto content = std::to_wstring(countChecked()) +
        L" checked item(s) will be removed. Registry backups go to cleanup history. Files go to the Recycle Bin where possible.";
    std::wstring unsure;
    size_t extra = 0;
    for (const auto& match : app.matches) {
        if (match.checked && !match.suggested && ++extra <= 40) unsure += (unsure.empty() ? L"" : L"\n") + itemName(match) + L" — " + match.reason;
    }
    if (extra > 40) unsure += L"\nand " + std::to_wstring(extra - 40) + L" more";
    if (extra) content += L"\n\n" + std::to_wstring(extra) + L" of them were not ticked by the scan, because they may belong to something else. Open the details to check them.";
    if (!confirm(L"Remove checked leftovers?", content, unsure, L"Remove leftovers")) return;
    const auto matches = app.matches;
    const auto targets = app.reviewTargets;
    startWork(Work::Cleanup, L"Removing checked leftovers…", [matches, targets] {
        auto result = operationResult(fixmere_uninstaller_live::apply(matches, targets));
        for (const auto& match : matches) {
            if (!match.checked) result.lines.push_back(L"Kept " + itemName(match) + L" — " + match.reason);
        }
        return result;
    });
}

void keepLeftovers() {
    if (app.busy || app.page != Page::Review) return;
    for (const auto& match : app.matches) {
        app.reportLines.push_back(L"Kept " + itemName(match) + L" — " + match.reason);
    }
    app.matches.clear();
    app.reviewTargets.clear();
    filterInventory(); // the removed programs leave the list
    setPage(Page::Programs);
    say(L"Kept all items from the leftover review.");
}

void restoreOne() {
    const auto* row = selected();
    if (!canChange() || app.page != Page::History || !row) return;
    const auto record = app.history[row->index];
    const auto content = L"Restore what was removed in the cleanup on " + recordTime(record) + L"? Anything changed since then is kept.";
    if (!confirm(L"Restore this cleanup?", content, {}, L"Restore")) return;
    startWork(Work::Restore, L"Restoring backed-up entries…", [record] {
        return operationResult(fixmere_uninstaller_journal::restore(record));
    });
}

// System Restore is often off. That must not look as if nothing happened.
void goWithoutPoint(WorkResult result) {
    if (ui::ask(app.window, Caption, L"Uninstall without a restore point?",
                L"Windows could not make a restore point, usually because System Restore is off. Nothing has been removed yet.\n\nFixmere still keeps its own backup of the leftovers it cleans.",
                L"", {IDOK, L"Uninstall without it"}, L"Cancel") != IDOK) {
        say(L"Cancelled. No uninstaller was started.");
        updateActions();
        return;
    }
    auto notes = std::move(result.lines);
    notes.push_back(L"The technician chose to continue without a restore point.");
    scanAfter(std::move(result.waiting), {}, std::move(notes), false);
}

// Windows makes one restore point a day, so it may keep an older one. Show which, and let the technician decide.
void useKeptPoint(WorkResult result) {
    const auto when = result.keptPointText.empty() ? std::wstring(L"an earlier restore point (its time could not be read)") : L"the restore point from " + result.keptPointText;
    const auto content = L"Windows did not make a new restore point and kept " + when +
        L". Changes made since then are not in it.\n\nUse that point and run the uninstallers, or cancel and nothing is removed.";
    if (ui::ask(app.window, Caption, L"Use the earlier restore point?", content.c_str(), L"", {IDOK, L"Use it and uninstall"}, L"Cancel") != IDOK) {
        say(L"Cancelled. No uninstaller was started.");
        updateActions();
        return;
    }
    auto notes = std::move(result.lines); // the batch's own notes, such as programs kept for having no quiet uninstaller
    notes.push_back(L"Restore point — Windows kept " + when + L"; the technician chose to use it.");
    scanAfter(std::move(result.waiting), {}, std::move(notes), false);
}

void finishWork() {
    if (!app.ready.exchange(false)) return;
    app.worker.join();
    app.busy = false;
    stay_awake::set(false);
    auto result = std::move(app.result);
    if (result.keptPoint) { useKeptPoint(std::move(result)); return; }
    if (result.noPoint) { goWithoutPoint(std::move(result)); return; }
    if (app.work == Work::Scan || app.work == Work::Restore) app.reportLines.clear();
    app.reportLines.insert(app.reportLines.end(), result.lines.begin(), result.lines.end());
    if (app.work == Work::Scan || app.work == Work::Cleanup) refreshPrograms();
    if (app.work == Work::Restore) {
        refreshPrograms();
        setPage(Page::History);
    } else {
        app.matches = std::move(result.matches);
        for (auto& match : app.matches) match.suggested = match.checked;
        app.reviewTargets = std::move(result.targets);
        setPage(app.matches.empty() ? Page::Programs : Page::Review);
    }
    say(result.message, true);
    updateActions();
    const wchar_t* operation = app.work == Work::Restore ? L"Restore" : app.work == Work::Cleanup ? L"Cleanup" : L"Uninstall / scan";
    const auto folder=bench_log::lastFolder();
    if(!folder.empty()){
        const auto activity=folder+L"\\Fixmere-activity-log.csv";
        bench_log::append(folder,{bench_log::now(),L"Fixmere Uninstaller",operation,L"",L"",L"",
                                 report_privacy::forDestination(activity,result.message)});
    }
}

bool copyReport(const std::wstring& text) {
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL block = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!block) return false;
    void* data = GlobalLock(block);
    if (!data) { GlobalFree(block); return false; }
    std::memcpy(data, text.c_str(), bytes);
    GlobalUnlock(block);
    if (!OpenClipboard(app.window)) { GlobalFree(block); return false; }
    const bool copied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, block);
    CloseClipboard();
    if (!copied) GlobalFree(block);
    return copied;
}

void saveReport() {
    auto lines = app.reportLines;
    if (lines.empty()) {
        lines.push_back(listHeading(L"this account"));
        for (const auto& program : app.programs) {
            auto line = program.name;
            for (int column : {Publisher, Version, Size, Date, Location}) {
                const auto text = programCell(program, column);
                if (!text.empty()) line += L" | " + text;
            }
            lines.push_back(std::move(line));
        }
    }
    for (const auto& match : app.matches) {
        lines.push_back(L"Pending review — " + itemName(match) + L" — " + match.reason);
    }
    const auto text = fixmere_uninstaller::report(lines);
    const auto folder = app.preview ? std::wstring{} : bench_log::lastFolder();
    if (!folder.empty() && bench_log::plainFolder(folder)) {
        auto stamp = bench_log::now();
        for (auto& c : stamp) if (c == L':' || c == L' ') c = L'-';
        const auto path = folder + (folder.back() == L'\\' ? L"" : L"\\") + L"Fixmere Uninstaller-report-" + stamp + L".txt";
        if (atomic_text_save::save(path, L"\xFEFF" + report_privacy::forDestination(path, text), atomic_text_save::Mode::CreateOnly)) {
            bench_log::append(folder, {bench_log::now(), L"Fixmere Uninstaller", L"Report", report_privacy::forDestination(path, path), L"", L"", L"Saved"});
            say(L"Report saved to " + path, true);
            return;
        }
    }
    const bool copied = ui::offerCopy(app.window, Caption, folder.empty()) && copyReport(report_privacy::redact(text));
    say(std::wstring(folder.empty() ? L"No report folder is set" : L"The report could not be saved in the report folder") +
        (copied ? L"; the report was copied to the clipboard." : L"."), true);
}

HWND makeControl(const wchar_t* name, const wchar_t* text, DWORD style, int id) {
    return CreateWindowExW(0, name, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 1, 1, app.window,
                           reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
}

void createWindow(HWND window) {
    app.window = window;
    app.elevated = ui::elevated();
    SetPropW(window, L"FixmereCanvas", reinterpret_cast<HANDLE>(1));
    ui::init(window);
    ui::surface(window);
    ui::symbolSize(ui::brandControl, 28);
    app.heading = ui::canvasText(window, Caption, Heading, ui::section);
    app.subtitle = ui::canvasText(window, L"Uninstall programs and review leftovers", Subtitle, nullptr, SS_CENTERIMAGE | SS_ENDELLIPSIS);
    ui::secondary(app.subtitle);
    app.programsTab = ui::button(window, L"Programs", ProgramsTab);
    app.historyTab = ui::button(window, L"History", HistoryTab);
    app.storeTab = ui::button(window, L"Store apps", StoreTab);
    app.summary = makeControl(L"STATIC", L"", SS_OWNERDRAW, Summary);
    app.banner = makeControl(L"STATIC", L"", SS_OWNERDRAW, Banner);
    app.searchLabel = makeControl(L"STATIC", L"Search", SS_OWNERDRAW | SS_NOTIFY, SearchLabel);
    app.search = makeControl(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, Search);
    SendMessageW(app.search, WM_SETFONT, reinterpret_cast<WPARAM>(ui::body), FALSE);
    SendMessageW(app.search, EM_SETLIMITTEXT, 256, 0);
    ui::field(app.search);
    ui::cue(app.search, L"Search installed programs");
    app.group = makeControl(L"BUTTON", L"Group by publisher", BS_AUTOCHECKBOX | WS_TABSTOP, Group);
    SendMessageW(app.group, WM_SETFONT, reinterpret_cast<WPARAM>(ui::body), FALSE);
    ui::toggle(app.group);
    app.userApps = ui::button(window, L"User apps", UserApps);
    app.system = ui::button(window, L"System apps", System);
    app.unwantedView = ui::button(window, L"Flagged for review", Unwanted);
    HWND views[] = {app.userApps, app.system, app.unwantedView};
    ui::choose(views, 3, 0);
    app.listTitle = ui::text(window, L"", ListTitle, ui::strong, SS_CENTERIMAGE);
    app.list = makeControl(WC_LISTVIEWW, L"Programs", WS_TABSTOP | LVS_REPORT | LVS_OWNERDATA | LVS_SINGLESEL |
                           LVS_SHOWSELALWAYS | LVS_SHAREIMAGELISTS, List);
    SendMessageW(app.list, WM_SETFONT, reinterpret_cast<WPARAM>(ui::body), FALSE);
    ListView_SetExtendedListViewStyle(app.list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    ListView_SetCallbackMask(app.list, LVIS_STATEIMAGEMASK);
    ui::modern(app.list);
    ui::polishList(app.list);
    makeImages();
    app.detailTitle = ui::text(window, L"", DetailTitle, ui::strong, SS_CENTERIMAGE | SS_ENDELLIPSIS);
    app.details = makeControl(L"EDIT", L"", WS_TABSTOP | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, Details);
    ShowWindow(app.details, SW_HIDE);
    ui::modern(app.details);
    SendMessageW(app.details, WM_SETFONT, reinterpret_cast<WPARAM>(ui::captionFont), FALSE);
    SetPropW(app.details, L"FixmereFont", reinterpret_cast<HANDLE>(3));
    ui::secondary(app.details);
    ui::autoScroll(app.details);
    app.remove = ui::button(window, L"Remove…", Remove, true);
    app.forced = ui::button(window, L"Forced removal…", Forced);
    app.batch = ui::button(window, L"Batch remove…", Batch);
    app.suggest = ui::button(window, L"Tick suggested", Suggest);
    app.restore = ui::button(window, L"Restore…", Restore, true);
    app.erase = ui::button(window, L"Remove checked…", Delete, true);
    SetPropW(app.erase, L"FixmereDanger", reinterpret_cast<HANDLE>(1));
    app.tickAll = ui::button(window, L"Tick all", TickAll);
    app.back = ui::button(window, L"Keep all", Back);
    app.save = ui::button(window, L"Save report", Save);
    app.status = ui::text(window, L"", Status, ui::captionFont, SS_CENTERIMAGE | SS_ENDELLIPSIS);
    ui::secondary(app.status);
    app.close = ui::button(window, L"Close", Close);
    refreshPrograms();
    setPage(Page::Programs);
    SetTimer(window, 1, 500, nullptr);
}

void clicked(int id) {
    switch (id) {
    case ProgramsTab:
    case StoreTab:
        if (!app.busy && app.page != Page::Review && (app.page != Page::Programs || app.storeView != (id == StoreTab))) {
            app.storeView = id == StoreTab;
            if (app.storeView && !app.storeLoaded) loadStore();
            filterInventory();
            setPage(Page::Programs);
            say(!app.storeView ? L"" : !app.storeAccount.canRemove() ? app.storeAccount.blockedReason() :
                !app.storeLoaded ? L"Listing Store apps…" : L"");
        }
        return;
    case HistoryTab:
        if (!app.busy && app.page != Page::Review && app.page != Page::History) {
            setPage(Page::History);
            say(L"");
        }
        return;
    case Group:
        app.groupByPublisher = SendMessageW(app.group, BM_GETCHECK, 0, 0) == BST_CHECKED;
        displayRows();
        return;
    case UserApps:
    case System:
    case Unwanted:
        if (!app.busy && (app.systemApps != (id == System) || app.unwantedOnly != (id == Unwanted))) {
            app.systemApps = id == System;
            app.unwantedOnly = id == Unwanted;
            HWND views[] = {app.userApps, app.system, app.unwantedView};
            ui::choose(views, 3, app.systemApps ? 1 : app.unwantedOnly ? 2 : 0);
            filterInventory();
            setPage(Page::Programs);
        }
        return;
    case Remove: removeOne(); return;
    case Forced: forceOne(); return;
    case Batch: removeBatch(); return;
    case Suggest: tickSuggested(); return;
    case Restore: restoreOne(); return;
    case Delete: removeChecked(); return;
    case TickAll: tickAllLeftovers(); return;
    case Back: keepLeftovers(); return;
    case Save: saveReport(); return;
    case SortName: sortBy(Name); return;
    case SortPublisher: sortBy(Publisher); return;
    case SortSize: sortBy(Size); return;
    case SortDate: sortBy(Date); return;
    case Close: SendMessageW(app.window, WM_CLOSE, 0, 0); return;
    }
}

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (LRESULT painted = 0; ui::paintSurface(window, message, painted)) return painted;
    switch (message) {
    case WM_CREATE: createWindow(window); return 0;
    case WM_SIZE: layout(); return 0;
    case WM_GETMINMAXINFO:
        reinterpret_cast<MINMAXINFO*>(lparam)->ptMinTrackSize = ui::minimumTrack(window, 640, 650);
        return 0;
    case WM_DPICHANGED:
        ui::changeDpi(window, wparam, lparam);
        ui::symbolSize(ui::brandControl, 28);
        makeImages();
        layout();
        return 0;
    case WM_SETTINGCHANGE:
        if (!ui::settingsChanged(wparam, lparam)) return 0;
        [[fallthrough]];
    case WM_THEMECHANGED:
    case WM_SYSCOLORCHANGE:
        if (!app.list) return 0;
        ui::changeDpi(window, MAKELONG(ui::dpi, ui::dpi), 0);
        makeImages();
        layout();
        return 0;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
        return ui::color(reinterpret_cast<HDC>(wparam), reinterpret_cast<HWND>(lparam));
    case WM_DRAWITEM: {
        auto* item = reinterpret_cast<DRAWITEMSTRUCT*>(lparam);
        if (item->CtlID == Summary) {
            ui::buffered(item, [](DRAWITEMSTRUCT* value) { drawSummary(value->hDC, value->rcItem); });
            return TRUE;
        }
        if (item->CtlID == SearchLabel) {
            FillRect(item->hDC, &item->rcItem, ui::paper);
            ui::glyph(item->hDC, item->rcItem, 0xE721, ui::muted, 14);
            return TRUE;
        }
        if (item->CtlID == Banner) {
            ui::buffered(item, [](DRAWITEMSTRUCT* value) { drawBanner(value->hDC, value->rcItem); });
            return TRUE;
        }
        if (ui::drawButton(lparam)) return TRUE;
        break;
    }
    case WM_NOTIFY: {
        auto* notice = reinterpret_cast<NMHDR*>(lparam);
        if (notice->hwndFrom == app.list) return listNotify(notice);
        if (LRESULT result = 0; ui::customDraw(lparam, result)) return result;
        break;
    }
    case WM_COMMAND:
        if (LOWORD(wparam) == Search && HIWORD(wparam) == EN_CHANGE && app.list) displayRows();
        else if (LOWORD(wparam) == SearchLabel && HIWORD(wparam) == STN_CLICKED) SetFocus(app.search);
        else if (HIWORD(wparam) == BN_CLICKED) clicked(LOWORD(wparam));
        return 0;
    case WM_CONTEXTMENU:
        if (reinterpret_cast<HWND>(wparam) != app.list) break;
        sortMenu({static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam))});
        return 0;
    case FactsReady: {
        std::unique_ptr<fixmere_uninstaller::Facts> found(reinterpret_cast<fixmere_uninstaller::Facts*>(lparam));
        app.facts = std::move(*found);
        app.factsLoading = false;
        if (app.page == Page::Programs && !app.busy) {
            filterInventory();
            displayRows(!app.unwantedOnly); // the view may gain or lose rows, so a kept index could point elsewhere
        }
        return 0;
    }
    case StoreReady: {
        std::unique_ptr<std::vector<Program>> rows(reinterpret_cast<std::vector<Program>*>(lparam));
        app.storeApps = std::move(*rows);
        app.storeLoading = false;
        app.storeLoaded = true;
        pruneTicks();
        updateActions();
        if (app.storeView && app.page == Page::Programs) {
            filterInventory();
            displayRows(false);
            const std::wstring note = !app.storeAccount.canRemove() ? app.storeAccount.blockedReason() :
                app.storeApps.empty() ? L"No Store apps could be listed for this account." : L"";
            // A finished removal's result stays; only the "Listing" note is replaced.
            if (!note.empty() || app.statusText == L"Listing Store apps…") say(note);
        }
        return 0;
    }
    case WorkReady:
    case WM_TIMER:
        finishWork();
        return 0;
    case WM_CLOSE:
        if (app.busy) {
            MessageBeep(MB_ICONWARNING);
            say(L"Still working. Finish or close the program's own uninstaller first, then close this window.", true);
            return 0;
        }
        if (app.page == Page::Review) keepLeftovers();
        break;
    case WM_DESTROY:
        KillTimer(window, 1);
        if (app.worker.joinable()) app.worker.join();
        if (app.icons) ImageList_Destroy(app.icons);
        if (app.checks) ImageList_Destroy(app.checks);
        ui::clearCards(window);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    ui::awareness();
    INITCOMMONCONTROLSEX common{sizeof(common), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&common);
    if (RecoveryWinPE()) {
        ui::notify(nullptr, Caption, L"Fixmere Uninstaller requires a running Windows installation.",
                   L"Start the installed copy of Windows to review its programs.", TD_INFORMATION_ICON);
        return 1;
    }
#ifdef FIXMERE_UNINSTALLER_PREVIEW
    app.preview = true;
#endif
    WNDCLASSW cls{};
    cls.hInstance = instance;
    cls.lpfnWndProc = windowProc;
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    cls.lpszClassName = L"Fixmere.Fixmere Uninstaller";
    if (!RegisterClassW(&cls)) return 1;
    HWND window = CreateWindowExW(WS_EX_CONTROLPARENT, cls.lpszClassName,
                                 app.preview ? L"Fixmere - Uninstaller (preview)" : L"Fixmere - Uninstaller",
                                 WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                                 1100, 760, nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    ui::initialSize(window, 1100, 760);
    ShowWindow(window, SW_SHOW);
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(window, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    return 0;
}
