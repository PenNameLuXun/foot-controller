#include "key_capture.h"

#include <QApplication>
#include <QKeyEvent>
#include <cstdlib>
#include <iostream>

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << __LINE__ << ": " << #condition << '\n'; \
        return EXIT_FAILURE; \
    } \
} while (0)

int main(int argc, char **argv)
{
    QApplication application(argc, argv);

#ifdef Q_OS_WIN
    QKeyEvent physicalW(QEvent::KeyPress, Qt::Key_Z, Qt::NoModifier, 0x11, 0, 0);
    QKeyEvent arrow(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier, 0x148, 0, 0);
    QKeyEvent keypad(QEvent::KeyPress, Qt::Key_Up, Qt::KeypadModifier, 0x48, 0, 0);
    CHECK(capturedKeyUsage(physicalW) == 0x1a);
    CHECK(capturedKeyUsage(arrow) == 0x52);
    CHECK(capturedKeyUsage(keypad) == 0x60);
#endif

    QKeyEvent chord(QEvent::KeyPress, Qt::Key_A, Qt::ControlModifier);
    CHECK(capturedKeyUsage(chord) == 0);

    KeyCaptureDialog dialog(QStringLiteral("W"));
    QCoreApplication::sendEvent(&dialog, &chord);
    CHECK(dialog.usage() == 0);
    QKeyEvent press(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
    QKeyEvent repeat(QEvent::KeyRelease, Qt::Key_Tab, Qt::NoModifier, {}, true);
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_Tab, Qt::ShiftModifier);
    QCoreApplication::sendEvent(&dialog, &press);
    QCoreApplication::sendEvent(&dialog, &repeat);
    CHECK(dialog.usage() == 0);
    QCoreApplication::sendEvent(&dialog, &release);
    CHECK(dialog.result() == QDialog::Accepted);
    CHECK(dialog.usage() == 0x2b);

    KeyCaptureDialog escapeDialog(QStringLiteral("S"));
    QKeyEvent escapeDown(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QKeyEvent escapeUp(QEvent::KeyRelease, Qt::Key_Escape, Qt::NoModifier);
    QCoreApplication::sendEvent(&escapeDialog, &escapeDown);
    QCoreApplication::sendEvent(&escapeDialog, &escapeUp);
    CHECK(escapeDialog.result() == QDialog::Accepted && escapeDialog.usage() == 0x29);
    return EXIT_SUCCESS;
}
