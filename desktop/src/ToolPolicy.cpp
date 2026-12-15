#include "ToolPolicy.h"

#include "ToolPresentation.h"

#include <QDir>
#include <QJsonValue>

namespace {

const QStringList &sensitiveReadTools()
{
    static const QStringList tools = {
        QStringLiteral("read_file"),
        QStringLiteral("list_dir"),
        QStringLiteral("glob"),
        QStringLiteral("grep"),
    };
    return tools;
}

const QStringList &localReadTools()
{
    static const QStringList tools = {
        QStringLiteral("file_stat"),
        QStringLiteral("hash_file"),
        QStringLiteral("sqlite_query"),
        QStringLiteral("json_query"),
        QStringLiteral("csv_query"),
        QStringLiteral("xml_query"),
        QStringLiteral("toml_query"),
        QStringLiteral("yaml_query"),
        QStringLiteral("text_stats"),
        QStringLiteral("token_count"),
    };
    return tools;
}

const QStringList &gitTools()
{
    static const QStringList tools = {
        QStringLiteral("git_info"),
    };
    return tools;
}

const QStringList &smartExemptTools()
{
    static const QStringList tools = {
        QStringLiteral("web_search"),
        QStringLiteral("wiki_summary"),
        QStringLiteral("fetch_page"),
        QStringLiteral("convert_currency"),
        QStringLiteral("weather"),
        QStringLiteral("dictionary"),
    };
    return tools;
}

const QStringList &persistentBlockers()
{
    static const QStringList tokens = {
        QStringLiteral("delete"),      QStringLiteral("remove"),
        QStringLiteral("overwrite"),   QStringLiteral("move"),
        QStringLiteral("rename"),      QStringLiteral("run_command"),
        QStringLiteral("exec"),        QStringLiteral("kill"),
        QStringLiteral("shell"),       QStringLiteral("write"),
    };
    return tokens;
}

const QStringList &strictSafeTools()
{
    static const QStringList tools = {
        QStringLiteral("calculate"),
        QStringLiteral("convert_units"),
        QStringLiteral("convert_currency"),
        QStringLiteral("now"),
        QStringLiteral("weather"),
        QStringLiteral("text_codec"),
        QStringLiteral("regex"),
        QStringLiteral("diff"),
        QStringLiteral("url_parse"),
        QStringLiteral("color_convert"),
        QStringLiteral("semver_compare"),
        QStringLiteral("which"),
        QStringLiteral("sun_times"),
        QStringLiteral("dictionary"),
        QStringLiteral("web_search"),
        QStringLiteral("wiki_summary"),
        QStringLiteral("fetch_page"),
    };
    return tools;
}

const QStringList &strictSafeSysInfoSections()
{
    static const QStringList sections = {
        QStringLiteral("all"),     QStringLiteral("os"),    QStringLiteral("uptime"),
        QStringLiteral("cpu"),     QStringLiteral("memory"), QStringLiteral("disk"),
        QStringLiteral("battery"),
    };
    return sections;
}

// `primaryTarget` expects a whole tool call, not the bare arguments object.
QJsonObject syntheticCall(const QString &toolName, const QJsonObject &arguments)
{
    QJsonObject function;
    function.insert(QStringLiteral("name"), toolName);
    function.insert(QStringLiteral("arguments"), arguments);

    QJsonObject call;
    call.insert(QStringLiteral("function"), function);
    return call;
}

QString pathValueOf(const QJsonObject &arguments, const QJsonObject &call)
{
    const QString direct = arguments.value(QStringLiteral("path")).toString();
    if (!direct.isEmpty())
        return direct;
    return toolpres::primaryTarget(call);
}

QString targetOf(const QJsonObject &arguments, const QJsonObject &call)
{
    const QStringList keys = {
        QStringLiteral("path"),
        QStringLiteral("url"),
        QStringLiteral("host"),
        QStringLiteral("query"),
        QStringLiteral("name"),
        QStringLiteral("operation"),
    };
    for (const QString &key : keys) {
        const QString value = arguments.value(key).toString().trimmed();
        if (!value.isEmpty())
            return value;
    }
    return toolpres::primaryTarget(call).trimmed();
}

} // namespace

void ApprovalStore::setThreadId(const QString &threadId)
{
    m_threadId = threadId;
}

QString ApprovalStore::threadId() const
{
    return m_threadId;
}

void ApprovalStore::beginTurn()
{
    m_turnGrants.clear();
}

void ApprovalStore::clearChat()
{
    m_chatGrants.clear();
}

bool ApprovalStore::isGranted(const QString &grantKey) const
{
    if (grantKey.isEmpty())
        return false;
    if (m_turnGrants.contains(grantKey))
        return true;
    const auto chat = m_chatGrants.constFind(m_threadId);
    if (chat != m_chatGrants.constEnd() && chat.value().contains(grantKey))
        return true;
    return m_alwaysGrants.contains(grantKey);
}

void ApprovalStore::grant(const QString &grantKey, ApprovalKind kind)
{
    if (grantKey.isEmpty())
        return;

    switch (kind) {
    case ApprovalKind::AllowTurn:
        m_turnGrants.append(grantKey);
        break;
    case ApprovalKind::AllowChat:
        m_chatGrants[m_threadId].append(grantKey);
        break;
    case ApprovalKind::AlwaysAllow:
        m_alwaysGrants.append(grantKey);
        break;
    case ApprovalKind::AllowOnce:
    case ApprovalKind::Deny:
        break;
    }
}

void ApprovalStore::loadAlways(const QStringList &keys)
{
    m_alwaysGrants.clear();
    for (const QString &key : keys) {
        if (key.isEmpty() || m_alwaysGrants.contains(key))
            continue;
        m_alwaysGrants.append(key);
    }
}

QStringList ApprovalStore::alwaysKeys() const
{
    return m_alwaysGrants;
}

void ApprovalStore::revokeAlways(const QString &key)
{
    m_alwaysGrants.removeAll(key);
}

std::optional<ApprovalRequest> ToolPolicy::evaluate(
    const QString &toolName, ToolRisk floorRisk, const QJsonObject &arguments,
    const QString &callId, ApprovalMode mode, const ApprovalStore &store,
    bool askClipboard, int remainingInBatch)
{
    if (mode == ApprovalMode::Off)
        return std::nullopt;

    const QJsonObject call = syntheticCall(toolName, arguments);
    const QString pathValue = pathValueOf(arguments, call);

    const bool isClipboard = toolName == QStringLiteral("clipboard_read");
    const bool isNetDiag = toolName == QStringLiteral("net_diag");
    const bool sensitiveRead =
        sensitiveReadTools().contains(toolName) && toolpres::isSensitivePath(pathValue);
    const bool isLocalRead = localReadTools().contains(toolName);
    const bool isGit = gitTools().contains(toolName);
    const bool isEnvRead = toolName == QStringLiteral("env_var");

    // Escalate only; the tool's own risk floor is never lowered.
    ToolRisk escalated = floorRisk;
    const auto raise = [&escalated](ToolRisk risk) {
        if (risk > escalated)
            escalated = risk;
    };
    if (isClipboard || sensitiveRead || isLocalRead)
        raise(ToolRisk::Privacy);
    if (isNetDiag)
        raise(ToolRisk::Network);
    if (isGit)
        raise(ToolRisk::Execute);

    const QString host = arguments.value(QStringLiteral("host")).toString().trimmed();
    const QString gitPath = arguments.value(QStringLiteral("path")).toString().trimmed();

    QString grantKey;
    if (sensitiveRead) {
        grantKey = toolName + QLatin1Char(':')
            + QDir::cleanPath(toolpres::expandUser(pathValue));
    } else if (isLocalRead) {
        const QString localPath = arguments.value(QStringLiteral("path")).toString();
        grantKey = localPath.isEmpty()
            ? toolName
            : toolName + QLatin1Char(':')
                  + QDir::cleanPath(toolpres::expandUser(localPath));
    } else if (isNetDiag) {
        grantKey = host.isEmpty() ? QStringLiteral("net_diag")
                                  : QStringLiteral("net_diag:") + host;
    } else if (isGit) {
        grantKey = gitPath.isEmpty()
            ? QStringLiteral("git_info")
            : QStringLiteral("git:")
                  + QDir::cleanPath(toolpres::expandUser(gitPath));
    } else {
        grantKey = toolName;
    }

    bool ask = false;
    if (mode == ApprovalMode::Strict) {
        ask = !(isSafeInStrictMode(toolName, arguments) || store.isGranted(grantKey));
    } else if (!store.isGranted(grantKey)) {
        // net_diag is escalated only to Network, which is below Privacy, so it
        // needs its own clause to always ask in Smart mode.
        const bool risky = (escalated >= ToolRisk::Privacy || isNetDiag) && !isClipboard
            && !smartExemptTools().contains(toolName);
        const bool clipboard = isClipboard && askClipboard;
        ask = risky || clipboard;
    }
    if (!ask)
        return std::nullopt;

    ApprovalRequest request;
    request.callId = callId;
    request.toolName = toolName;
    request.arguments = arguments;
    request.risk = escalated;
    request.grantKey = grantKey;
    request.remainingInBatch = remainingInBatch;
    request.target = isClipboard ? QString() : targetOf(arguments, call);
    if (isGit && !gitPath.isEmpty())
        request.target = toolpres::expandUser(gitPath);

    if (isClipboard) {
        request.intent = QStringLiteral("wants to READ YOUR CLIPBOARD");
    } else if (sensitiveRead) {
        request.intent = QStringLiteral("wants to READ A SENSITIVE FILE");
    } else if (isLocalRead) {
        request.intent = QStringLiteral("wants to READ LOCAL DATA");
    } else if (isNetDiag) {
        request.intent = host.isEmpty()
            ? QStringLiteral("wants to PROBE THE NETWORK")
            : QStringLiteral("wants to PROBE THE NETWORK FOR %1").arg(host);
    } else if (isGit) {
        request.intent = QStringLiteral("wants to RUN READ-ONLY GIT IN %1")
                             .arg(gitPath.isEmpty() ? QStringLiteral("$HOME")
                                                    : toolpres::expandUser(gitPath));
    } else if (isEnvRead) {
        request.intent = QStringLiteral("wants to READ AN ENVIRONMENT VARIABLE");
    } else if (escalated == ToolRisk::Mutating) {
        request.intent = QStringLiteral("wants to MODIFY YOUR DISK");
    } else if (escalated == ToolRisk::Destructive) {
        request.intent = QStringLiteral("wants to DELETE OR OVERWRITE DATA");
    } else if (escalated == ToolRisk::Execute) {
        request.intent = QStringLiteral("wants to RUN A COMMAND");
    } else {
        request.intent = QStringLiteral("wants to use %1").arg(toolName);
    }

    if (isClipboard) {
        request.reason = QStringLiteral("the clipboard can contain passwords, codes and private text");
    } else if (sensitiveRead) {
        request.reason = QStringLiteral("this path holds credentials or private profile data");
    } else if (isLocalRead) {
        request.reason = QStringLiteral("it reads local files that may contain private data");
    } else if (isNetDiag) {
        request.reason = QStringLiteral("it contacts an external host from your machine");
    } else if (isGit) {
        request.reason = QStringLiteral("it runs git on your repository with read-only commands");
    } else if (isEnvRead) {
        request.reason = QStringLiteral("environment variables can contain secrets");
    } else if (escalated == ToolRisk::Mutating) {
        request.reason = QStringLiteral("it writes to your disk");
    } else if (escalated == ToolRisk::Destructive) {
        request.reason = QStringLiteral("it can destroy files or overwrite existing data");
    } else if (escalated == ToolRisk::Execute) {
        request.reason = QStringLiteral("it runs a program on your computer with your privileges");
    } else {
        request.reason = QStringLiteral("strict mode asks before every tool call");
    }

    bool persistentAllowed =
        escalated < ToolRisk::Mutating && !isLocalRead && !isGit && !isEnvRead;
    const QString lowerName = toolName.toLower();
    for (const QString &token : persistentBlockers()) {
        if (lowerName.contains(token)) {
            persistentAllowed = false;
            break;
        }
    }
    request.persistentAllowed = persistentAllowed;

    request.preview.kind = QStringLiteral("summary");
    request.preview.title = toolName;
    request.preview.text = toolpres::summarizeArguments(arguments, 400);
    request.preview.truncated = request.preview.text.endsWith(QStringLiteral("…"));

    return request;
}

bool ToolPolicy::isSafeInStrictMode(const QString &toolName, const QJsonObject &arguments)
{
    if (strictSafeTools().contains(toolName))
        return true;
    if (toolName != QStringLiteral("sys_info"))
        return false;

    const QString section =
        arguments.value(QStringLiteral("section")).toString().trimmed().toLower();
    return section.isEmpty() || strictSafeSysInfoSections().contains(section);
}
