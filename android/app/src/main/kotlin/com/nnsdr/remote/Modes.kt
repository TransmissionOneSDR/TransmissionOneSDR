package com.nnsdr.remote

/** The mode buttons, as the phone and tablet layouts show them: every mode the PC's TCI server takes, in two rows.
 *  The names are TCI's own (sent in lower case; the PC reports them in upper case). */
object Modes {
    val rows: List<List<String>> = listOf(
        listOf("LSB", "USB", "CWL", "CWU", "FM"),
        listOf("AM", "SAM", "DSB", "DIGL", "DIGU"),
    )
    val all: List<String> = rows.flatten()
}
