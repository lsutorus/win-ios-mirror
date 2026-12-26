#include "mdns/MdnsManager.h"

#include <QDir>
#include <QFileInfo>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <winsvc.h>

namespace mdns {
namespace {

constexpr const wchar_t *kBonjourServiceName = L"Bonjour Service";

MdnsResult runElevatedAndWait(const std::wstring &file, const std::wstring &params, DWORD timeoutMs = 15000) {
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = file.c_str();
    sei.lpParameters = params.c_str();
    sei.nShow = SW_HIDE;

    if (!ShellExecuteExW(&sei)) {
        const DWORD err = GetLastError();
        if (err == ERROR_CANCELLED) {
            return {false, true, "Elevation cancelled by user."};
        }
        return {false, false, QString("Failed to launch elevated helper (error %1).").arg(err)};
    }

    if (sei.hProcess) {
        const DWORD waitRes = WaitForSingleObject(sei.hProcess, timeoutMs);
        DWORD exitCode = 0;
        if (waitRes == WAIT_OBJECT_0) {
            GetExitCodeProcess(sei.hProcess, &exitCode);
        }
        CloseHandle(sei.hProcess);
        if (waitRes != WAIT_OBJECT_0) {
            return {false, false, "Elevated helper timed out."};
        }
        if (exitCode != 0) {
            return {false, false, QString("Service helper exited with code %1.").arg(exitCode)};
        }
    }
    return {true, false, "OK"};
}

} // namespace

BonjourState MdnsManager::queryBonjourState() {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) {
        return BonjourState::Unknown;
    }

    SC_HANDLE svc = OpenServiceW(scm, kBonjourServiceName, SERVICE_QUERY_STATUS);
    if (!svc) {
        const DWORD err = GetLastError();
        CloseServiceHandle(scm);
        if (err == ERROR_SERVICE_DOES_NOT_EXIST) {
            return BonjourState::NotInstalled;
        }
        return BonjourState::Unknown;
    }

    SERVICE_STATUS_PROCESS ssp{};
    DWORD needed = 0;
    BonjourState state = BonjourState::Unknown;
    if (QueryServiceStatusEx(svc, SC_STATUS_PROCESS_INFO,
                             reinterpret_cast<LPBYTE>(&ssp), sizeof(ssp), &needed)) {
        if (ssp.dwCurrentState == SERVICE_RUNNING || ssp.dwCurrentState == SERVICE_START_PENDING) {
            state = BonjourState::Running;
        } else {
            state = BonjourState::Stopped;
        }
    }

    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return state;
}

QString MdnsManager::stateText(BonjourState state) {
    switch (state) {
        case BonjourState::Running:      return "Running";
        case BonjourState::Stopped:      return "Stopped";
        case BonjourState::NotInstalled: return "Not installed";
        default:                         return "Unknown";
    }
}

MdnsResult MdnsManager::restartBonjourServiceElevated() {
    const auto state = queryBonjourState();
    if (state == BonjourState::NotInstalled) {
        return {false, false, "Bonjour Service is not installed."};
    }
    const std::wstring params =
        L"-NoProfile -WindowStyle Hidden -Command \"Restart-Service -Name 'Bonjour Service' -Force\"";
    auto res = runElevatedAndWait(L"powershell.exe", params, 20000);
    if (res.ok) {
        res.message = "Bonjour Service restarted.";
    }
    return res;
}

MdnsResult MdnsManager::installBundledResponderElevated(const QString &exeDir) {
    const QString responderPath = QDir(exeDir).filePath("mDNSResponder.exe");
    if (!QFileInfo::exists(responderPath)) {
        return {false, false, QString("Bundled mDNSResponder.exe not found at %1").arg(responderPath)};
    }
    const std::wstring file = QDir::toNativeSeparators(responderPath).toStdWString();
    auto installRes = runElevatedAndWait(file, L"-install", 15000);
    if (!installRes.ok) {
        return installRes;
    }
    auto startRes = restartBonjourServiceElevated();
    if (startRes.ok) {
        startRes.message = "Bundled mDNSResponder installed and started.";
    }
    return startRes;
}

} // namespace mdns
