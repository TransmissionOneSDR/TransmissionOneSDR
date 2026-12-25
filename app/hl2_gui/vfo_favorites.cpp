#include "vfo_favorites.hpp"

#include <QSettings>


namespace hl2::gui {

std::array<VfoFavoriteSlot, VfoFavorites::SlotCount> VfoFavorites::Load() {
    // NOT named "slots" - Qt #defines that as a keyword-like macro
    // (Q_SLOTS) whenever QT_NO_KEYWORDS isn't set, which silently breaks
    // member access on a variable with that exact name.
    std::array<VfoFavoriteSlot, SlotCount> result{};
    QSettings settings;
    int count = settings.beginReadArray("VfoFavorites");
    for (int i = 0; i < count && i < SlotCount; i++) {
        settings.setArrayIndex(i);
        result[i].FrequencyMhz = settings.value("FreqMhz", 0.0).toDouble();
        result[i].Notes = settings.value("Notes", settings.value("Name")).toString();   // "Name" is what an earlier build called it
        result[i].ToMhz = settings.value("ToMhz", 0.0).toDouble();
        result[i].StepKhz = settings.value("StepKhz", 0.0).toDouble();
        // Rows added before the band name was part of the note get it now; anything the operator typed is left alone.
        const QString longer = QString("%1 - scan, step %2 kHz").arg(BandNameFor((result[i].FrequencyMhz + result[i].ToMhz) / 2.0)).arg(result[i].StepKhz);
        if (result[i].ToMhz > 0.0 && (result[i].Notes.startsWith("Scan range, step ") || result[i].Notes == longer))
            result[i].Notes = ScanRangeNote(result[i].FrequencyMhz, result[i].ToMhz, result[i].StepKhz);
        result[i].Mode = static_cast<hl2::wdsp::RxMode>(
            settings.value("Mode", static_cast<int>(hl2::wdsp::RxMode::Usb)).toInt());
    }
    settings.endArray();
    return result;
}

void VfoFavorites::Save(const std::array<VfoFavoriteSlot, SlotCount>& favorites) {
    QSettings settings;
    settings.beginWriteArray("VfoFavorites");
    for (int i = 0; i < SlotCount; i++) {
        settings.setArrayIndex(i);
        settings.setValue("FreqMhz", favorites[i].FrequencyMhz);
        settings.setValue("Notes", favorites[i].Notes);
        settings.setValue("ToMhz", favorites[i].ToMhz);
        settings.setValue("StepKhz", favorites[i].StepKhz);
        settings.setValue("Mode", static_cast<int>(favorites[i].Mode));
    }
    settings.endArray();
}

} // namespace hl2::gui
