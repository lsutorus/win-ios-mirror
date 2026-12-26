#pragma once

#include <QString>

namespace mdns {

enum class BonjourState {
    Running,
    Stopped,
    NotInstalled,
    Unknown,
};

struct MdnsResult {
    bool ok = false;
    bool cancelled = false;
    QString message;
};

// Manages Bonjour / mDNSResponder service detection and elevated (UAC "runas")
// operations so the main Qt6 app stays unprivileged.
class MdnsManager {
public:
    static BonjourState queryBonjourState();
    static QString stateText(BonjourState state);

    // Restarts the "Bonjour Service" via ShellExecuteExW("runas") only when invoked.
    // Returns cancelled=true if the user declined the UAC prompt.
    static MdnsResult restartBonjourServiceElevated();

    // Installs the bundled mDNSResponder.exe via ShellExecuteExW("runas") if not installed.
    static MdnsResult installBundledResponderElevated(const QString &exeDir);
};

} // namespace mdns
