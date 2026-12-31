#include "../src/fixmere_uninstaller_live.hpp"
#include "../src/fixmere_uninstaller_journal_codec.hpp"
#include <cstdio>
#include <cstdlib>

using namespace fixmere_uninstaller;

void check(bool condition, const char* name) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", name);
        std::exit(1);
    }
}

static void reviewSafety() {
    namespace fs = std::filesystem;
    const auto folder = fs::absolute(L"build") /
        (L"FixmereUninstallerReview-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    check(fs::create_directory(folder), "create writable uninstaller fixture folder");
    Command command{(folder / L"fixture.exe").wstring(), L""};
    check(!fixmere_uninstaller_live::reviewExecutable(command), "missing uninstaller cannot be reviewed");
    {
        secure_launch::Handle file(CreateFileW(command.executable.c_str(), GENERIC_WRITE, 0,
            nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        check(bool(file), "create inert uninstaller stand-in");
    }
    {
        namespace live = fixmere_uninstaller_live;
        Program row; row.name = L"Fixture"; row.source = Source::HKLM64; row.key = L"Fixture"; row.uninstall = L"\"" + command.executable + L"\"";
        check(live::stillInstalled(row, {row}), "a cancelled uninstaller leaves the program installed");
        check(!live::stillInstalled(row, {}), "a program that left the list is removed");
        auto gone = row; gone.uninstall = L"\"" + (folder / L"gone.exe").wstring() + L"\"";
        check(!live::stillInstalled(gone, {gone}), "an entry left behind without its uninstaller is a leftover");
        check(live::uninstallerMissing(gone), "no uninstaller and no folder on a ready drive is a broken entry");
        const DWORD drives = GetLogicalDrives();
        for (wchar_t letter = L'Z'; letter > L'D'; --letter) if (!(drives & (1u << (letter - L'A')))) {
            auto away = row; away.uninstall = std::wstring(1, letter) + L":\\App\\uninstall.exe"; away.location = std::wstring(1, letter) + L":\\App";
            check(!live::uninstallerMissing(away), "a program on a disconnected drive is not a broken entry");
            break;
        }
        Program once; once.source = Source::HKCU; once.uninstall = L"rundll32.exe dfshim.dll,ShArpMaintain App.application, Culture=neutral";
        const auto run = live::command(once, false);
        // A 32-bit build on 64-bit Windows is sent to SysWOW64, so the path check refuses every System32 program there; Fixmere starts its 64-bit build on such a PC.
        const bool redirected = sizeof(void*) == 4 && live::os64();
        check((redirected || live::available(run)) && run.executable == live::systemExe(L"rundll32.exe") && run.arguments.find(L"dfshim.dll,ShArpMaintain") != std::wstring::npos, "a ClickOnce program can be removed");
        once.uninstall = L"rundll32.exe other.dll,Entry";
        check(!live::available(live::command(once, false)), "other bare rundll32 commands stay refused");
        check(live::xmlText(L"A &amp; B &lt;C&gt; &amp;lt;") == L"A & B <C> &lt;", "publisher names are decoded once");
        const auto reg = (folder / L"keys.reg").wstring();
        check(fixmere_uninstaller_journal::detail::exportRegistry(reg, {fixmere_uninstaller_journal::Kind::RegistryKey, L"HKCU\\Software\\Tool [x64]"}, {{}}), "square brackets in a key name are saved");
        DeleteFileW(reg.c_str());
    }
    // The directory chain may be inaccessible in a restricted test session.
    // Exercise the dialog warning and file sharing separately with an inert leaf.
    auto pin = std::make_shared<secure_launch::Pin>();
    pin->path = command.executable;
    pin->file = secure_launch::pinExecutable(pin->path);
    check(bool(pin->file), "review fixture holds the stand-in");
    check(!fixmere_uninstaller_live::executableWarning(command, pin).empty(), "elevated review warns about a writable folder");
    command.perUser = true;
    check(fixmere_uninstaller_live::executableWarning(command, pin).empty(), "standard-user review omits the elevation warning");
    secure_launch::Handle writer(CreateFileW(command.executable.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, 0, nullptr));
    check(!writer && GetLastError() == ERROR_SHARING_VIOLATION, "reviewed uninstaller denies writes");
    check(!DeleteFileW(command.executable.c_str()) && GetLastError() == ERROR_SHARING_VIOLATION,
        "reviewed uninstaller denies deletion");
    pin.reset();
    check(fs::remove(command.executable) && fs::remove(folder), "review pin releases the test file");
}

// Remove and restore on real data: only a key and a folder of this process, both gone at the end, also after a failed check.
namespace journalTest {
using namespace fixmere_uninstaller_journal;
using namespace fixmere_uninstaller_journal::detail;
static std::wstring key, folder;
static Target file{fixmere_uninstaller_journal::Kind::File, L"", L"", 0, L""};
static std::vector<std::wstring> fileRecord;

static void cleanup() {
    std::wstring why;
    if (fileRecord.size() > 6 && !fileRecord[6].empty() && GetFileAttributesW(file.path.c_str()) == INVALID_FILE_ATTRIBUTES)
        restoreFile(file, fileRecord[6], why); // a failed check must not leave the test file in the Recycle Bin
    if (!key.empty()) RegDeleteTreeW(HKEY_CURRENT_USER, key.c_str());
    std::error_code error;
    if (!folder.empty()) std::filesystem::remove_all(folder, error);
}

static std::vector<std::wstring> recordFor(const Target& target) {
    return {Version, L"pending", std::to_wstring(static_cast<unsigned>(target.kind)), target.path, target.value,
            std::to_wstring(target.view), L"", L"test"};
}

static std::vector<std::wstring> contents(const std::wstring& path) {
    Key opened;
    std::vector<SavedKey> saved;
    std::vector<std::wstring> packed;
    size_t budget = 1 << 20;
    if (openRegistryPath(HKEY_CURRENT_USER, path, KEY_READ, 0, nullptr, opened) && snapshot(opened.value, {}, 0, nullptr, saved, budget))
        packRegistry(saved, packed);
    return packed;
}

static void set(const std::wstring& path, const wchar_t* name, DWORD type, const void* data, DWORD size) {
    HKEY opened = nullptr;
    check(RegCreateKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &opened, nullptr) == ERROR_SUCCESS &&
          RegSetValueExW(opened, name, 0, type, static_cast<const BYTE*>(data), size) == ERROR_SUCCESS, "write test registry value");
    RegCloseKey(opened);
}

static void registry(const BYTE (&binary)[8]);
static void files(const BYTE (&binary)[8]);

static void run() {
    if (!IsUserAnAdmin()) { std::puts("SKIP remove and restore: undo records need administrator rights"); return; }
    wchar_t temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temp);
    const auto own = L"FixmereTest-" + std::to_wstring(GetCurrentProcessId());
    folder = std::filesystem::path(temp).append(own).wstring();
    check(CreateDirectoryW(folder.c_str(), nullptr) != FALSE, "create journal test folder");
    std::atexit(cleanup);
    key = L"Software\\" + own;
    const BYTE binary[] = {0, 1, 0, 255, 128, 13, 10, 0};
    // A sandboxed process (an app's own registry view) has no registry transactions: run this test from a normal terminal.
    const Handle transaction(CreateTransaction(nullptr, nullptr, 0, 0, 0, 0, nullptr));
    Key software;
    if (RegOpenKeyTransactedW(HKEY_CURRENT_USER, L"Software", 0, KEY_QUERY_VALUE, &software.value, transaction.value, nullptr) == ERROR_RM_NOT_ACTIVE)
        std::puts("SKIP registry remove and restore: this process has no registry transactions");
    else registry(binary);
    files(binary);
}

static void registry(const BYTE (&binary)[8]) {
    std::wstring why;
    const auto app = key + L"\\App";
    const wchar_t list[] = L"one\0two \x0130\0";
    set(app, L"", REG_SZ, L"", sizeof(wchar_t));
    set(app, L"Data", REG_BINARY, binary, sizeof(binary));
    set(app, L"Nothing", REG_BINARY, binary, 0);
    set(app + L"\\Sub\\Deep", L"List", REG_MULTI_SZ, list, sizeof(list));
    const auto before = contents(app);
    check(!before.empty(), "read the test key");
    const Target tree{fixmere_uninstaller_journal::Kind::RegistryKey, L"HKCU\\" + app, L"", 0, registryIdentity(L"HKCU\\" + app, 0)};
    auto record = recordFor(tree);
    check(!removeRegistry(tree, folder + L"\\missing\\1.undo", record, why) && contents(app) == before, "a key stays when its backup cannot be saved");
    record = recordFor(tree);
    check(removeRegistry(tree, folder + L"\\1.undo", record, why) && contents(app).empty(), "a key is removed with its subkeys");
    std::vector<std::wstring> loaded;
    check(load(folder + L"\\1.undo", loaded), "the registry backup reads back");
    check(restoreRegistry(tree, loaded, why) && contents(app) == before, "a key comes back byte for byte");
    BYTE read[16]{};
    DWORD size = sizeof(read), type = 0;
    check(RegGetValueW(HKEY_CURRENT_USER, app.c_str(), L"Data", RRF_RT_ANY, &type, read, &size) == ERROR_SUCCESS &&
          type == REG_BINARY && size == sizeof(binary) && !std::memcmp(read, binary, size), "binary data is the same");
    check(!restoreRegistry(tree, loaded, why) && contents(app) == before, "restore does not overwrite a key that exists");

    const wchar_t command[] = L"C:\\App\\app.exe";
    set(app, L"Run", REG_SZ, command, sizeof(command));
    const Target value{fixmere_uninstaller_journal::Kind::RegistryValue, L"HKCU\\" + app, L"Run", 0, command};
    const auto with = contents(app);
    record = recordFor(value);
    check(!removeRegistry(value, folder + L"\\missing\\2.undo", record, why) && contents(app) == with, "a value stays when its backup cannot be saved");
    record = recordFor(value);
    check(removeRegistry(value, folder + L"\\2.undo", record, why) && contents(app) == before, "only the value is removed");
    check(load(folder + L"\\2.undo", loaded) && restoreRegistry(value, loaded, why), "the value is restored");
    auto after = contents(app), wanted = with;
    std::sort(after.begin(), after.end());
    std::sort(wanted.begin(), wanted.end());
    check(after == wanted, "the value is the same"); // Windows may list the values in another order
    std::puts("PASS Fixmere Uninstaller remove and restore: registry key and value");
}

static void files(const BYTE (&binary)[8]) {
    std::wstring why;
    std::vector<std::wstring> loaded;
    BYTE read[16]{};
    file.path = folder + L"\\app data.bin";
    {
        const Handle made(CreateFileW(file.path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr));
        DWORD written = 0;
        check(WriteFile(made.value, binary, sizeof(binary), &written, nullptr) && written == sizeof(binary), "create the test file");
    }
    file.expected = fileIdentity(file.path);
    const auto exists = [] { return GetFileAttributesW(file.path.c_str()) != INVALID_FILE_ATTRIBUTES; };
    fileRecord = recordFor(file);
    check(!removeFile(file, folder + L"\\missing\\3.undo", fileRecord, why) && exists(), "a file stays when its record cannot be saved");
    auto changed = file;
    changed.expected += L"0";
    check(!removeFile(changed, folder + L"\\3.undo", fileRecord, why) && exists(), "a file that changed after review stays");
    fileRecord = recordFor(file);
    if (!removeFile(file, folder + L"\\3.undo", fileRecord, why)) {
        check(exists(), "a file that could not be recycled stays");
        std::printf("NOTE: Windows did not recycle the test file (%ls)\n", why.c_str());
        check(false, "a file is removed to the Recycle Bin");
    }
    check(!exists() && load(folder + L"\\3.undo", loaded) && loaded.size() > 6 && !loaded[6].empty(), "a file is removed and recorded");
    check(restoreFile(file, loaded[6], why) && exists(), "a file is restored");
    {
        const Handle back(CreateFileW(file.path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
        DWORD got = 0;
        check(ReadFile(back.value, read, sizeof(read), &got, nullptr) && got == sizeof(binary) && !std::memcmp(read, binary, got), "the file is the same");
    }
    check(!restoreFile(file, loaded[6], why) && exists(), "restore does not overwrite a file that exists");
    std::puts("PASS Fixmere Uninstaller remove and restore: file");
}
}

// Store apps: the Get-AppxPackage line, names, safe commands, what is hidden or never offered, and no leftover scan.
static void storeApps() {
    StoreLine line;
    check(parseStoreLine(L"Contoso.Notes_2.1.0.0_x64__abc123|0|0|Store|2.1.0.0|C:\\Program Files\\WindowsApps\\Contoso.Notes_2.1.0.0_x64__abc123|CN=Contoso Ltd, O=Contoso Ltd, C=US\r", line), "a Store line parses");
    check(line.full == L"Contoso.Notes_2.1.0.0_x64__abc123" && line.version == L"2.1.0.0" && !line.framework && line.publisher == L"CN=Contoso Ltd, O=Contoso Ltd, C=US", "Store line fields");
    check(!parseStoreLine(L"only|three|fields", line) && !parseStoreLine(L"", line), "a short line is ignored");
    Program app;
    check(storeProgram(line, L"", L"", L"C:\\Windows\\System32\\WindowsPowerShell\\v1.0\\powershell.exe", app), "a removable Store app is offered");
    check(app.store && app.name == L"Contoso.Notes" && app.publisher == L"Contoso Ltd" && !app.systemComponent && app.source == Source::HKCU, "names fall back to the package and certificate");
    check(app.quietUninstall == L"\"C:\\Windows\\System32\\WindowsPowerShell\\v1.0\\powershell.exe\" -NoProfile -NonInteractive -Command \"Remove-AppxPackage -Package 'Contoso.Notes_2.1.0.0_x64__abc123'\"", "removal is Remove-AppxPackage for the package");
    check(packageFamily(L"Contoso.Notes_1.2.0.0_x64__8wekyb3d8bbwe") == L"Contoso.Notes_8wekyb3d8bbwe" &&
          packageFamily(L"Contoso.Notes_1.2.0.0_neutral_split.scale-100_8wekyb3d8bbwe") == L"Contoso.Notes_8wekyb3d8bbwe" &&
          packageFamily(L"plain") == L"plain", "a package full name gives the family name Start uses");
    check(storeProgram(line, L" Notes ", L"Contoso", L"", app) && app.name == L"Notes" && app.publisher == L"Contoso" && app.quietUninstall.empty(), "display names win; no PowerShell, no command");
    line.framework = true;
    check(storeProgram(line, L"", L"", L"ps.exe", app) && app.systemComponent && hidden(app), "frameworks show only with system entries");
    line.framework = false; line.signature = L"System";
    check(storeProgram(line, L"", L"", L"ps.exe", app) && app.systemComponent, "system-signed packages are system entries");
    line.signature = L"Store"; line.nonRemovable = true;
    check(!storeProgram(line, L"", L"", L"ps.exe", app), "non-removable packages are not offered");
    line.nonRemovable = false; line.full = L"Bad';Remove-Item C:\\ -Recurse;'";
    check(!storeProgram(line, L"", L"", L"ps.exe", app), "an unsafe package name never reaches a command line");
    check(certificateName(L"O=Only") == L"O=Only" && certificateName(L"CN=Solo") == L"Solo", "certificate names");
    Program target;
    target.name = L"Notes"; target.store = true; target.location = L"C:\\Program Files\\WindowsApps\\X";
    Program desktop;
    desktop.name = L"Notes";
    const auto targets = leftoverTargets({target, desktop});
    check(targets.size() == 1 && !targets[0].store, "a Store app gets no leftover scan");
}

int main() {
    reviewSafety();
    journalTest::run();
    Command store;
    store.store = true;
    static int launchCalls = 0;
    const auto launch = +[](const Command&, bool& completed, fixmere_uninstaller_live::LaunchPin) -> std::wstring {
        ++launchCalls;
        completed = true;
        return L"fixture launcher reached";
    };
    const auto different = +[]() -> fixmere_uninstaller_live::StoreAccount {
        return {L"S-1-5-21-100-200-300-1002", L"S-1-5-21-100-200-300-1001", L"PC\\Administrator"};
    };
    const auto unavailable = +[]() -> fixmere_uninstaller_live::StoreAccount {
        return {L"S-1-5-21-100-200-300-1002", {}, L"PC\\Administrator"};
    };
    for (auto account : {different, unavailable}) {
        bool completed = true;
        const auto result = fixmere_uninstaller_live::runUninstaller(store, completed, {}, account, launch);
        check(launchCalls == 0 && !completed && result == account().blockedReason(),
              "the Store launch entry point blocks a different or unavailable desktop SID");
    }
    const auto matching = +[]() -> fixmere_uninstaller_live::StoreAccount {
        return {L"S-1-5-21-100-200-300-1001", L"S-1-5-21-100-200-300-1001", L"PC\\Technician"};
    };
    bool completed = false;
    check(fixmere_uninstaller_live::runUninstaller(store, completed, {}, matching, launch) == L"fixture launcher reached" &&
          completed && launchCalls == 1,
          "the Store launch entry point reaches the launcher for a verified matching desktop SID");
    check(fixmere_uninstaller_live::restartPending(std::wstring(fixmere_uninstaller_live::restartNotice) + L" (exit 3010). Review leftovers after restarting.") &&
          !fixmere_uninstaller_live::restartPending(L"Uninstaller exited with code 0.") && !fixmere_uninstaller_live::restartPending(L"fixture launcher reached"),
          "a restart-required result is recognised so the batch stops");
    storeApps();
    const std::wstring usersDirectory = L"C:\\Users";
    Program atlas;
    atlas.name = L"Atlas";
    atlas.publisher = L"Acme";
    atlas.version = L"1.0";
    atlas.location = L"C:\\Program Files\\Acme\\Atlas";
    atlas.installDate = L"20261202";
    atlas.sizeKB = 2048;
    atlas.key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Atlas";
    atlas.source = Source::HKLM64;
    Program mirror = atlas;
    mirror.source = Source::HKLM32;
    Program user = atlas;
    user.source = Source::HKCU;
    user.location = usersDirectory + L"\\Tech\\AppData\\Local\\Atlas";
    Program update = atlas;
    update.name = L"Atlas hotfix";
    update.key = L"Atlas hotfix";
    update.releaseType = L"Security Update";
    Program system = atlas;
    system.name = L"System dependency";
    system.key = L"System dependency";
    system.systemComponent = true;
    Program minor = atlas;
    minor.name = L"Minor upgrade";
    minor.key = L"Minor upgrade";
    minor.minorUpgrade = true;
    Program child = atlas;
    child.name = L"Child entry";
    child.key = L"Child entry";
    child.parentKey = L"Atlas";
    check(visiblePrograms({mirror, atlas, user, update, system, minor, child, Program{}}, false).size() == 2,
          "default rules and cross-view duplicate");
    check(visiblePrograms({mirror, atlas, user, update, system, minor, child, Program{}}, true).size() == 4,
          "System apps view: only system entries and updates, never nameless");
    {
        Program tool;
        tool.name = L"Atlas Viewer 2.1";
        tool.publisher = L"Atlas Labs";
        tool.version = L"2.1";
        const std::vector<std::wstring> roots{L"C:\\Program Files", L"C:\\Program Files (x86)"};
        check(guessedLocation(tool, {L"C:\\Program Files\\Atlas Labs\\Atlas Viewer\\bin\\viewer.exe"}, roots) ==
              L"C:\\Program Files\\Atlas Labs\\Atlas Viewer", "install folder from the icon path");
        check(guessedLocation(tool, {L"C:\\Program Files\\Atlas Labs\\viewer.exe"}, roots).empty(),
              "publisher folder is never guessed");
        check(guessedLocation(tool, {L"D:\\Tools\\Atlas Viewer\\viewer.exe", L""}, roots).empty(),
              "only below Program Files");
        check(guessedLocation(tool, {L"C:\\Program Files\\Atlas Viewer\\a\\b\\c\\viewer.exe"}, roots).empty(),
              "at most three levels up");
    }
    check(visiblePrograms({mirror, atlas}, false).front().source == Source::HKLM64, "prefer native product row");
    auto renamed = atlas;
    renamed.key += L"-independent";
    check(visiblePrograms({atlas, renamed}, false).size() == 2, "same display name may be separate products");

    const auto quoted = parseCommand(L"\"C:\\Program Files\\Acme\\uninstall.exe\" /remove \"with spaces\"");
    check(quoted.executable == L"C:\\Program Files\\Acme\\uninstall.exe" &&
          quoted.arguments == L"/remove \"with spaces\"", "quoted executable and arguments");
    auto unquoted = parseCommand(L" C:\\Program Files\\Acme\\uninstall.exe /S ");
    check(unquoted.executable == quoted.executable && unquoted.arguments == L"/S", "unquoted executable with spaces");
    const std::wstring code = L"{4F5EABB0-2F77-4901-A840-54FED09C60D8}";
    const auto msi = parseCommand(L"MsiExec.exe /I" + code + L" /passive");
    check(msi.msi && msi.arguments == L"/X " + code + L" /passive", "MSI repair verb changed to removal");
    const auto bareMsi = parseCommand(L"", code);
    check(bareMsi.msi && bareMsi.arguments == L"/X " + code, "MSI entry supplies product code");
    check(parseCommand(L"msiexec.exe /i C:\\package.msi").executable.empty(), "MSI path is not a product code");
    check(parseCommand(L"msiexec.exe /i" + code + L" /x {55555555-5555-5555-5555-555555555555}").executable.empty(),
          "second MSI operation refused");
    check(parseCommand(L"").executable.empty() && parseCommand(L"\"bad.exe /S").executable.empty(), "missing and malformed commands");
    check(quietMsi(bareMsi).arguments == L"/X " + code + L" /qn", "an MSI product without a quiet command gets /qn");
    check(quietMsi(msi).arguments == msi.arguments, "an MSI command that is already quiet or passive is kept");
    check(quietMsi(parseCommand(L"MsiExec.exe /X" + code + L" /quiet")).arguments == L"/X " + code + L" /quiet", "/quiet is kept");
    check(quietMsi(quoted).executable.empty(), "an EXE uninstaller has no quiet MSI form");
    {
        Program trial; trial.name = L"McAfee LiveSafe"; trial.publisher = L"McAfee, LLC";
        check(!unwantedReason(trial).empty(), "a McAfee trial is suggested");
        trial.systemComponent = true;
        check(unwantedReason(trial).empty(), "a hidden entry is never suggested");
        Program norton; norton.name = L"Norton Security"; norton.publisher = L"Gen Digital Inc.";
        check(!unwantedReason(norton).empty(), "Norton from its own publisher is suggested");
        norton.publisher = L"Acme";
        check(unwantedReason(norton).empty(), "a Norton-named product from someone else is not suggested");
        Program bar; bar.name = L"Ask Toolbar";
        check(unwantedReason(bar) == L"Browser toolbar", "a toolbar is suggested");
        for (const auto* name : {L"Dell SupportAssist", L"Lenovo Vantage Service", L"HP Support Assistant", L"Realtek Audio Driver",
                                 L"Mozilla Firefox", L"Dropbox"})
        {
            Program keep; keep.name = name;
            check(unwantedReason(keep).empty(), "makers' tools, drivers and normal programs are not suggested");
        }
        Program game; game.store = true; game.name = L"Candy Crush Saga";
        game.key = L"Store\\king.com.CandyCrushSaga_1.0.0.0_x86__kgqvnymyfvs32";
        check(unwantedReason(game) == L"Preinstalled game", "a King Store game is suggested");
        Program solitaire = game; solitaire.key = L"Store\\Microsoft.MicrosoftSolitaireCollection_4.0.0.0_x64__8wekyb3d8bbwe";
        check(!unwantedReason(solitaire).empty(), "the Solitaire package is suggested");
        solitaire.key = L"Store\\Microsoft.MicrosoftSolitaireCollectionPlus_1.0.0.0_x64__8wekyb3d8bbwe";
        check(unwantedReason(solitaire).empty(), "a Store package name must match exactly unless it is a prefix rule");
        Program named = game; named.key = L"Store\\Contoso.Notes_1.0.0.0_x64__abc"; named.name = L"McAfee Notes";
        check(unwantedReason(named).empty(), "Store apps match on the package, never on the display name");
        Program desktop; desktop.name = L"king.com.CandyCrushSaga";
        check(unwantedReason(desktop).empty(), "Store rules never match a desktop entry");
    }
    {
        check(civilDay(L"20000101") == 10957 && civilDay(L"19700101") == -1 && civilDay(L"20261216") - civilDay(L"20261116") == 30 &&
              civilDay(L"20240301") - civilDay(L"20240228") == 2 && civilDay(L"2026121") == -1 && civilDay(L"20261332") == -1,
              "civil days");
        check(rot13(L"P:\\Cebtenz Svyrf\\Npzr.rkr") == L"C:\\Program Files\\Acme.exe", "UserAssist ROT13");
        check(officeLanguage(L"Microsoft 365 - fr-fr") == L"fr-fr" && officeLanguage(L"Microsoft OneNote - en-us") == L"en-us" &&
              officeLanguage(L"Acme Suite - fr-fr").empty() && officeLanguage(L"Microsoft Teams - Meeting add-in").empty(),
              "Office culture suffixes");
        Facts facts;
        facts.today = civilDay(L"20261216");
        facts.setupDay = civilDay(L"20250310");
        facts.openedKnown = true;
        facts.provisioned = {L"spotifyab.spotifymusic"};
        facts.languages = {L"en"};
        facts.opened = {{L"c:\\program files\\photo tool\\photo.exe", facts.today - 3},
                        {L"spotifyab.spotifymusic_zpdnekdrzrea0!spotify", facts.today - 400}};
        facts.antivirus = {{L"mcafee livesafe", L"expired"}};

        Program oem; oem.name = L"Acme Photo Deluxe"; oem.publisher = L"Acme Media"; oem.installDate = L"20250310";
        oem.location = L"C:\\Program Files\\Acme Photo";
        auto s = signalsFor(oem, facts, {});
        check(s.cameWithPc && s.openedDaysAgo == -1, "installed on the setup day and never opened");
        auto v = judge(oem, s);
        check(v.level == Level::Look && !v.tickable && v.reason == L"Came with the PC, no recorded launches" &&
              v.context.find(L"No recorded launches in the Start and Explorer history") != std::wstring::npos &&
              v.context.find(L"Came with the PC.") != std::wstring::npos, "came with the PC and unused is worth a look, never ticked");
        Program used = oem; used.location = L"C:\\Program Files\\Photo Tool";
        s = signalsFor(used, facts, {});
        check(s.openedDaysAgo == 3 && judge(used, s).level == Level::None &&
              judge(used, s).context.find(L"Last opened 3 days ago.") != std::wstring::npos, "a program opened this week is fine");
        Program later = oem; later.installDate = L"20260801";
        s = signalsFor(later, facts, {});
        check(!s.cameWithPc && judge(later, s).level == Level::None, "installed later and unused for under 6 months is fine");
        later.installDate = L"20250601";
        check(judge(later, signalsFor(later, facts, {})).level == Level::None,
              "software the owner installed is never called unused without a last-opened date (CLI tools, services)");
        Program noPlace = oem; noPlace.location.clear();
        check(signalsFor(noPlace, facts, {}).openedDaysAgo == -2, "no install folder: last opened unknown, no claim");
        Facts blind = facts; blind.openedKnown = false;
        check(judge(oem, signalsFor(oem, blind, {})).level == Level::None, "without a run history nothing is called unused");
        Program driver = oem; driver.name = L"Realtek Audio Console";
        check(judge(driver, signalsFor(driver, facts, {})).level == Level::None, "drivers are never worth a look");
        Program trial = later; trial.name = L"Acme Studio Trial"; trial.installDate = L"20261210";
        check(judge(trial, signalsFor(trial, facts, {})).reason == L"Trial version", "trial wording");
        check(hasWord(L"tool (trial) 3", L"trial") && !hasWord(L"industrial designer", L"trial") && !hasWord(L"trials rising", L"trial"), "trial is matched as a word");

        Program spotify; spotify.store = true; spotify.name = L"Spotify"; spotify.publisher = L"Spotify AB";
        spotify.key = L"Store\\SpotifyAB.SpotifyMusic_1.0.0.0_x86__zpdnekdrzrea0";
        s = signalsFor(spotify, facts, {});
        check(s.cameWithPc && s.openedDaysAgo == 400 && judge(spotify, s).reason == L"Not opened for over a year",
              "a provisioned Store app matched by package family");
        Program photos = spotify; photos.name = L"Photos"; photos.publisher = L"Microsoft Corporation";
        photos.key = L"Store\\Microsoft.Windows.Photos_1.0.0.0_x64__8wekyb3d8bbwe";
        check(judge(photos, signalsFor(photos, facts, {})).level == Level::None, "Microsoft's own Store apps are never worth a look");

        Program av; av.name = L"McAfee LiveSafe";
        check(judge(av, signalsFor(av, facts, {})).tickable, "a rule match is ticked by Tick suggested");
        Program other; other.name = L"Contoso Antivirus Pro";
        facts.antivirus.push_back({L"contoso antivirus pro", L"turned off"});
        v = judge(other, signalsFor(other, facts, {}));
        check(v.level == Level::Unwanted && !v.tickable && v.reason.find(L"turned off") != std::wstring::npos &&
              v.reason.find(L"other protection") != std::wstring::npos,
              "an antivirus Windows Security reports off is often unwanted, but Tick suggested leaves it");

        Program french; french.name = L"Microsoft 365 - fr-fr";
        Program english; english.name = L"Microsoft 365 - en-us";
        v = judge(french, signalsFor(french, facts, {french, english}));
        check(v.level == Level::Look && !v.tickable, "an extra Office language is only worth a look");
        check(judge(english, signalsFor(english, facts, {french, english})).level == Level::None, "the display language stays");
        check(judge(french, signalsFor(french, facts, {french})).level == Level::None, "the only Office language is never extra");

        Program broken; broken.name = L"Gone Tool"; broken.uninstallerMissing = true;
        v = judge(broken, signalsFor(broken, facts, {}));
        check(v.level == Level::Unwanted && !v.tickable, "a broken entry is flagged but left to Forced removal");
        broken.systemComponent = true;
        check(judge(broken, signalsFor(broken, facts, {})).level == Level::None, "hidden entries are never judged");
    }

    const std::vector<std::wstring> roots{L"C:\\Program Files", L"C:\\Program Files (x86)", L"C:\\ProgramData",
        L"C:\\Windows", usersDirectory, usersDirectory + L"\\Tech", usersDirectory + L"\\Tech\\AppData\\Local"};
    Program other = atlas;
    other.name = L"Orion";
    other.key = L"Other";
    other.location = L"C:\\Program Files\\Acme\\Orion";
    const std::vector<Candidate> candidates{
        {Kind::Folder, atlas.location}, {Kind::Folder, L"c:\\program files\\acme\\atlas"},
        {Kind::Folder, L"C:\\Program Files\\Acme"}, {Kind::Folder, L"C:\\Program Files"},
        {Kind::Folder, L"C:\\Program Files (x86)\\Common Files\\Acme\\Atlas"},
        {Kind::Folder, L"C:\\Windows"}, {Kind::Folder, L"C:\\Windows\\System32\\Acme\\Atlas"},
        {Kind::Folder, usersDirectory + L"\\Tech"}, {Kind::Folder, L"C:\\ProgramData\\Acme\\Atlas"},
        {Kind::Folder, L"C:\\ProgramData\\Acme\\Atlas Viewer"}, {Kind::Folder, L"C:\\ProgramData\\Acme\\..\\Atlas"},
        {Kind::Folder, L"C:\\ProgramData\\Acme\\Atlas:stream"},
        {Kind::RegistryKey, atlas.key, L"", L"", Source::HKLM64},
        {Kind::RegistryKey, L"Software\\Acme\\Atlas", L"", L"", Source::HKCU},
        {Kind::Service, L"AtlasDaemon", atlas.location + L"\\daemon.exe"},
        {Kind::Task, L"\\Acme\\Launch Atlas", atlas.location + L"\\atlas.exe"},
        {Kind::Startup, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", atlas.location + L"\\atlas.exe", L"Atlas"},
        {Kind::Shortcut, usersDirectory + L"\\Tech\\Desktop\\Atlas.lnk", atlas.location + L"\\atlas.exe"},
        {Kind::Association, L"Software\\Classes\\Acme.Atlas", atlas.location + L"\\atlas.exe"},
        {Kind::Service, L"WrongService", atlas.location + L"Plus\\daemon.exe"},
        {Kind::Folder, L"C:\\ProgramData\\Acme\\Atlas", L"", L"", Source::HKCU, true}
    };
    const auto matches = matchLeftovers({atlas}, {atlas, mirror, other}, candidates, roots);
    check(matches.size() == 9, "exact product folders, registration keys and executable-backed candidates only");
    check(matches[0].checked && !matches[1].checked, "exact install path ticked, inferred folder left for review");
    for (const auto& match : matches) check(!match.reason.empty(), "every row explains why it matched");
    {
        auto portable = atlas;
        portable.location = L"C:" L"\\Users\\Ana\\Downloads\\Atlas";
        auto found = matchLeftovers({portable}, {portable}, {{Kind::Folder, portable.location}}, {});
        check(found.size() == 1 && found[0].checked, "a registered install folder starts ticked");
        untickPersonal(found, {L"", L"C:" L"\\Users\\Ana\\Downloads"});
        check(!found[0].checked && found[0].reason.find(L"user's own files") != std::wstring::npos, "never ticked inside Downloads");
        check(nameReason(L"atlas", atlas, L"folder").find(L"Exact") == 0 &&
              nameReason(lower(atlas.publisher) + L"\\viewer", atlas, L"folder").find(L"Exact") == 0 &&
              nameReason(L"someone\\viewer", atlas, L"folder").find(L"Possible") == 0, "a shorter name is only a possible match");
    }
    auto guessed = atlas;
    guessed.locationGuessed = true;
    const auto guessedMatches = matchLeftovers({guessed}, {guessed}, {{Kind::Folder, atlas.location}}, roots);
    check(guessedMatches.size() == 1 && !guessedMatches[0].checked &&
          guessedMatches[0].reason.find(L"found from the program's own files") != std::wstring::npos,
          "a folder found from the icon path is offered but not ticked");
    for (const auto& match : matches)
        if (match.item.kind == Kind::Startup || match.item.kind == Kind::Shortcut)
            check(match.checked, "startup entries and shortcuts into the install folder start ticked");
        else if (match.item.kind == Kind::Service || match.item.kind == Kind::Task || match.item.kind == Kind::Association)
            check(!match.checked, "services, tasks and file associations stay for the technician to tick");

    Program widget = atlas;
    widget.name = L"Fixmere Test Widget";
    widget.publisher = L"Fixmere Test Co";
    widget.location = L"C:\\Program Files\\Fixmere Test Co\\Test Widget";
    widget.key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\FixmereTestWidget";
    Program widget32 = widget;
    widget32.source = Source::HKLM32;
    Program sibling = widget;
    sibling.name = L"Fixmere Other Product";
    sibling.key += L"-other";
    sibling.location = L"C:\\Program Files\\Fixmere Test Co\\Other Product";
    const std::vector<std::wstring> dataRoots{L"C:\\ProgramData", usersDirectory + L"\\Tech\\AppData\\Roaming",
        usersDirectory + L"\\Tech\\AppData\\Local", usersDirectory + L"\\Tech\\AppData\\LocalLow"};
    auto widgetRoots = roots;
    widgetRoots.insert(widgetRoots.end(), dataRoots.begin(), dataRoots.end());
    std::vector<Candidate> widgetCandidates{
        {Kind::Folder, widget.location}, {Kind::Folder, L"C:\\Program Files\\Fixmere Test Co"},
        {Kind::Folder, sibling.location}, {Kind::Folder, usersDirectory + L"\\Tech\\Test Widget"},
        {Kind::RegistryKey, widget.key, {}, {}, Source::HKLM64},
        {Kind::RegistryKey, widget.key, {}, {}, Source::HKLM32},
        {Kind::RegistryKey, widget.key, {}, {}, Source::HKCU},
        {Kind::RegistryKey, L"Software\\Fixmere Test Co"},
        {Kind::RegistryKey, L"Software\\Fixmere Test Co\\Other Product"},
        {Kind::RegistryKey, L"Software\\Other Co\\Test Widget"},
        {Kind::RegistryKey, L"Software\\Fixmere Test Co\\Test Widget\\Child"}
    };
    for (const auto& root : dataRoots) {
        widgetCandidates.emplace_back(Kind::Folder, root + L"\\Fixmere Test Co\\Test Widget");
        widgetCandidates.emplace_back(Kind::Folder, root + L"\\Test Widget");
    }
    for (const auto source : {Source::HKLM64, Source::HKLM32, Source::HKCU}) {
        widgetCandidates.emplace_back(Kind::RegistryKey, L"Software\\Fixmere Test Co\\Test Widget", L"", L"", source);
        widgetCandidates.emplace_back(Kind::RegistryKey, L"Software\\Test Widget", L"", L"", source);
    }
    const auto widgetMatches = matchLeftovers({widget}, {widget, widget32, sibling}, widgetCandidates, widgetRoots, dataRoots);
    check(widgetMatches.size() == 17, "widget install folder, both uninstall views, four data roots and three software sources");
    check(widgetMatches.front().checked &&
          std::count_if(widgetMatches.begin(), widgetMatches.end(), [](const Match& match) { return match.checked; }) == 3,
          "registered install path with different leaf and exact uninstall entries start checked");

    Program archive = atlas;
    archive.name = L"7-Zip 24.09 (x64)";
    archive.location.clear();
    const std::vector<Candidate> archiveCandidates{{Kind::Folder, L"C:\\ProgramData\\7-Zip"},
        {Kind::RegistryKey, L"Software\\7-Zip"}, {Kind::RegistryKey, L"Software\\7-Zip 24.09"},
        {Kind::RegistryKey, L"Software\\7-Zip 24.09 (x64)"}, {Kind::RegistryKey, L"Software\\7-Zip Utility"}};
    check(matchLeftovers({archive}, {}, archiveCandidates, widgetRoots, dataRoots).size() == 4,
          "space-delimited version and architecture suffixes leave exact variants");
    archive.publisher = L"Archive Tools Ltd.";
    archive.name = L"Archive Tools Zipper v2.3 (32-bit)";
    check(matchLeftovers({archive}, {}, {{Kind::RegistryKey, L"Software\\Zipper"}}, widgetRoots, dataRoots).size() == 1,
          "multiword publisher prefix and parenthesized architecture");
    archive.name = L"Zipper x86";
    check(matchLeftovers({archive}, {}, {{Kind::RegistryKey, L"Software\\Zipper"}}, widgetRoots, dataRoots).size() == 1,
          "bare architecture suffix");
    archive.name = L"Zipper x64";
    check(matchLeftovers({archive}, {}, {{Kind::RegistryKey, L"Software\\Zipper"}}, widgetRoots, dataRoots).size() == 1,
          "bare x64 suffix");
    archive.name = L"Archive Utility";
    archive.location = L"C:\\Program Files\\Archive Tools\\Zipper";
    check(matchLeftovers({archive}, {}, {{Kind::RegistryKey, L"Software\\Zipper"}}, widgetRoots, dataRoots).size() == 1,
          "install folder leaf is also a product variant");
    Program competitor = archive;
    competitor.name = L"Zipper 2.0";
    competitor.publisher = L"Another Company";
    competitor.location.clear();
    check(matchLeftovers({archive}, {competitor}, {{Kind::RegistryKey, L"Software\\Zipper"}}, widgetRoots, dataRoots).empty(),
          "another product claims the same top-level variant");
    for (const auto* generic : {L"Common", L"Shared", L"Update", L"Temp", L"Microsoft", L"App"}) {
        archive.name = generic;
        archive.location.clear();
        check(matchLeftovers({archive}, {}, {{Kind::RegistryKey, std::wstring(L"Software\\") + generic},
                {Kind::Folder, std::wstring(L"C:\\ProgramData\\") + generic}}, widgetRoots, dataRoots).empty(),
              "bare generic and short names are refused");
    }
    archive.publisher = L"Microsoft";
    archive.name = L"Windows";
    check(matchLeftovers({archive}, {}, {{Kind::RegistryKey, L"Software\\Microsoft\\Windows"},
            {Kind::RegistryKey, L"Software"}}, widgetRoots, dataRoots).empty(), "protected registry namespaces");
    archive.publisher = L"Acme";
    archive.name = L"Update";
    check(matchLeftovers({archive}, {}, {{Kind::RegistryKey, L"Software\\Acme\\Update"}}, widgetRoots, dataRoots).size() == 1,
          "generic product name can match beneath its exact publisher");

    // The publisher's folder rarely carries the full legal name.
    Program editor = widget;
    editor.name = L"Contoso Editor";
    editor.publisher = L"Contoso Ltd";
    editor.location = L"C:\\Program Files\\Contoso\\Editor";
    editor.key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\ContosoEditor";
    Program viewer = editor;
    viewer.name = L"Contoso Viewer";
    viewer.location = L"C:\\Program Files\\Contoso\\Viewer";
    viewer.key += L"-viewer";
    std::vector<Candidate> contoso;
    for (const auto* tail : {L"\\Contoso", L"\\Contoso\\Editor", L"\\Contoso\\Viewer", L"\\Contoso\\Other", L"\\Fabrikam\\Editor"}) {
        for (const auto& root : dataRoots) contoso.emplace_back(Kind::Folder, root + tail);
        contoso.emplace_back(Kind::RegistryKey, std::wstring(L"Software") + tail);
    }
    const auto vendorMatches = matchLeftovers({editor}, {viewer}, contoso, widgetRoots, dataRoots);
    check(vendorMatches.size() == 5 && std::all_of(vendorMatches.begin(), vendorMatches.end(), [](const Match& match) {
        return !match.checked && match.item.path.size() > 15 &&
            match.item.path.compare(match.item.path.size() - 15, 15, L"\\Contoso\\Editor") == 0;
    }), "company folder without the legal form: only this product's folders and key, unticked");
    Program nameless;
    nameless.location = editor.location;
    nameless.source = Source::HKLM32;
    check(matchLeftovers({editor}, {nameless}, {{Kind::RegistryKey, L"Software\\Contoso\\Editor"}}, widgetRoots, dataRoots).size() == 1,
          "a nameless entry for the same folder does not claim the company key");
    editor.location.clear();
    viewer.name = L"Editor";
    viewer.location.clear();
    check(matchLeftovers({editor}, {viewer}, contoso, widgetRoots, dataRoots).empty(),
          "another installed product claims the same company folder");
    const auto offered = [&](const wchar_t* name, const wchar_t* publisher, const wchar_t* location, const wchar_t* folder) {
        Program program;
        program.name = name;
        program.publisher = publisher;
        program.location = location;
        program.source = Source::HKLM64;
        return matchLeftovers({program}, {}, {{Kind::Folder, std::wstring(L"C:\\ProgramData\\") + folder}}, widgetRoots, dataRoots).size() == 1;
    };
    check(offered(L"Foxit PDF Editor", L"Foxit Software Inc.", L"", L"Foxit Software\\Foxit PDF Editor"), "company without Inc.");
    check(offered(L"Samsung Magician", L"Samsung Electronics", L"", L"Samsung\\Samsung Magician"), "first word of the publisher");
    check(offered(L"DaVinci Resolve", L"BMD", L"C:\\Program Files\\Blackmagic Design\\DaVinci Resolve", L"Blackmagic Design\\DaVinci Resolve"),
          "folder the program was installed under");
    check(!offered(L"Dell Update", L"Dell Inc.", L"", L"Dell\\Update"), "a generic name under a shortened publisher is refused");
    check(!offered(L"Microsoft Edge", L"Microsoft Corporation", L"C:\\Program Files (x86)\\Microsoft\\Edge", L"Microsoft\\Edge"),
          "Microsoft's shared folder is never derived");
    check(!offered(L"Directory Opus", L"", L"", L"Directory\\Opus"), "no publisher, no company folder");

    auto dangerous = atlas;
    dangerous.location = L"C:\\Program Files\\Acme";
    check(matchLeftovers({dangerous}, {dangerous, other}, {{Kind::Folder, dangerous.location}}, roots).empty(),
          "publisher folder still holds another product");
    dangerous.location = usersDirectory + L"\\Tech";
    check(matchLeftovers({dangerous}, {dangerous}, {{Kind::Folder, dangerous.location}}, roots).empty(),
          "profile root even when explicitly registered");
    dangerous.location = usersDirectory + L"\\Other";
    check(matchLeftovers({dangerous}, {dangerous}, {{Kind::Folder, dangerous.location}}, roots).empty(),
          "other user profile root even when explicitly registered");
    dangerous.location = L"C:\\Program Files\\Common Files";
    check(matchLeftovers({dangerous}, {dangerous}, {{Kind::Folder, dangerous.location}}, roots).empty(),
          "common files even when explicitly registered");
    check(displaySize(0).empty(), "unreported size stays blank");
    check(displaySize(512) == L"512 KB", "small size remains in KB");
    check(displaySize(5727) == L"5.6 MB", "size in MB");
    check(displaySize(1258291) == L"1.2 GB", "size in GB");
    check(displaySize(1048575) == L"1.0 GB", "rounding carries across units");
    check(displaySize(4294967296ULL) == L"4.0 TB", "total size exceeds one DWORD");
    check(report({L"Removed Atlas", L"Kept Orion"}) ==
          L"Fixmere Uninstaller report\r\n\r\nRemoved Atlas\r\nKept Orion\r\n", "plain text report");
    const std::vector<std::wstring> fields{L"key", L"tabs\tlines\nname", L"\u03A9", L""};
    const auto encoded = fixmere_uninstaller_journal::encodeFields(fields);
    std::vector<std::wstring> decoded;
    check(fixmere_uninstaller_journal::decodeFields(encoded, decoded) && decoded == fields, "journal record round trip");
    check(!fixmere_uninstaller_journal::decodeFields(encoded.substr(0, encoded.size() - 1), decoded), "truncated journal rejected");
    std::puts("PASS Fixmere Uninstaller core: inventory, commands, conservative matching, report and journal codec");
}

