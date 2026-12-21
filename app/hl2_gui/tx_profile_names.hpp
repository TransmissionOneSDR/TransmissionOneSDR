#pragma once

#include <QCryptographicHash>
#include <QList>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include <algorithm>

// The names the TX Mic Wizard gives its profiles, and how the TX Profile list shows them (2026-11-28, user: the Width and Voice style
// boxes were confusing - one list of profiles instead). Stored: "Auto 2.7 kHz DX [a1b2c3]". Shown: "Wizard: 2.7 kHz - Contest / DX".
// The tag at the end says which microphone it was made for; the system default microphone has none.
namespace hl2::gui {

/// Which microphone: a short tag made from the chosen input device, empty for the system default.
[[nodiscard]] inline QString TxMicTag(const QString& inputDeviceId) {
    if (inputDeviceId.isEmpty()) return {};
    return QString::fromLatin1(QCryptographicHash::hash(inputDeviceId.toUtf8(), QCryptographicHash::Sha1).toHex().left(6));
}

/// style: below 0 rag-chew, 0 natural, above 0 contest / DX.
[[nodiscard]] inline QString WizardTxProfileName(double widthHz, double style, const QString& micTag) {
    QString name = QString("Auto %1 kHz").arg(widthHz / 1000.0);
    if (style < -0.5) name += " Rag-chew";
    else if (style > 0.5) name += " DX";
    if (!micTag.isEmpty()) name += " [" + micTag + "]";
    return name;
}

struct TxProfileListItem {
    QString name;    ///< as stored
    QString label;   ///< as shown
};

/// The operator's own profiles first, in the order given, then the wizard's for this microphone, narrowest first
/// (Rag-chew, Natural, Contest / DX at each width). The wizard's profiles for other microphones are left out.
[[nodiscard]] inline QList<TxProfileListItem> BuildTxProfileList(const QStringList& storedNames, const QString& currentMicTag) {
    static const QRegularExpression wizardName(QStringLiteral("^Auto (\\d+(?:\\.\\d+)?) kHz( Rag-chew| DX)?(?: \\[([0-9a-f]{6})\\])?$"));
    struct Wizard {
        double widthKHz;
        int styleOrder;
        TxProfileListItem item;
    };
    QList<TxProfileListItem> list;
    QList<Wizard> wizard;
    for (const QString& name : storedNames) {
        const auto match = wizardName.match(name);
        if (!match.hasMatch()) {
            list.append({name, name});
            continue;
        }
        if (match.captured(3) != currentMicTag) continue;
        const QString style = match.captured(2);
        const int order = style == " Rag-chew" ? 0 : (style == " DX" ? 2 : 1);
        const char* const styleText = order == 0 ? "Rag-chew" : (order == 2 ? "Contest / DX" : "Natural");
        wizard.append({match.captured(1).toDouble(), order, {name, QString("Wizard: %1 kHz - %2").arg(match.captured(1), styleText)}});
    }
    std::stable_sort(wizard.begin(), wizard.end(), [](const Wizard& a, const Wizard& b) {
        return a.widthKHz != b.widthKHz ? a.widthKHz < b.widthKHz : a.styleOrder < b.styleOrder;
    });
    for (const auto& entry : wizard) list.append(entry.item);
    return list;
}

} // namespace hl2::gui
