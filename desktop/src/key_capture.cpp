#include "key_capture.h"
#include "button_icons.h"

#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include <array>

namespace {
// Qt's Windows native scan code contains the extended flag as bit 8.
int windowsUsage(quint32 scan)
{
    static constexpr std::array<unsigned char, 0x59> base = {
        /* 00 */ 0,    0x29, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23,
        /* 08 */ 0x24, 0x25, 0x26, 0x27, 0x2d, 0x2e, 0x2a, 0x2b,
        /* 10 */ 0x14, 0x1a, 0x08, 0x15, 0x17, 0x1c, 0x18, 0x0c,
        /* 18 */ 0x12, 0x13, 0x2f, 0x30, 0x28, 0,    0x04, 0x16,
        /* 20 */ 0x07, 0x09, 0x0a, 0x0b, 0x0d, 0x0e, 0x0f, 0x33,
        /* 28 */ 0x34, 0x35, 0,    0x31, 0x1d, 0x1b, 0x06, 0x19,
        /* 30 */ 0x05, 0x11, 0x10, 0x36, 0x37, 0x38, 0,    0x55,
        /* 38 */ 0,    0x2c, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e,
        /* 40 */ 0x3f, 0x40, 0x41, 0x42, 0x43, 0x53, 0x47, 0x5f,
        /* 48 */ 0x60, 0x61, 0x56, 0x5c, 0x5d, 0x5e, 0x57, 0x59,
        /* 50 */ 0x5a, 0x5b, 0x62, 0x63, 0,    0,    0x64, 0x44,
        /* 58 */ 0x45,
    };
    if (scan < base.size()) return base[scan];
    switch (scan) {
    case 0x11c: return 0x58; // Keypad Enter
    case 0x135: return 0x54; // Keypad divide
    case 0x137: return 0x46; // Print Screen
    case 0x145: return 0x53; // Num Lock
    case 0x147: return 0x4a; // Home
    case 0x148: return 0x52; // Up
    case 0x149: return 0x4b; // Page Up
    case 0x14b: return 0x50; // Left
    case 0x14d: return 0x4f; // Right
    case 0x14f: return 0x4d; // End
    case 0x150: return 0x51; // Down
    case 0x151: return 0x4e; // Page Down
    case 0x152: return 0x49; // Insert
    case 0x153: return 0x4c; // Delete
    case 0x15d: return 0x65; // Application menu
    default: return 0;
    }
}

int logicalUsage(int key, bool keypad)
{
    if (key >= Qt::Key_A && key <= Qt::Key_Z) return 0x04 + key - Qt::Key_A;
    if (key >= Qt::Key_1 && key <= Qt::Key_9) {
        return (keypad ? 0x59 : 0x1e) + key - Qt::Key_1;
    }
    if (key >= Qt::Key_F1 && key <= Qt::Key_F12) return 0x3a + key - Qt::Key_F1;
    switch (key) {
    case Qt::Key_0: return keypad ? 0x62 : 0x27;
    case Qt::Key_Return: case Qt::Key_Enter: return keypad ? 0x58 : 0x28;
    case Qt::Key_Escape: return 0x29;
    case Qt::Key_Backspace: return 0x2a;
    case Qt::Key_Tab: return 0x2b;
    case Qt::Key_Space: return 0x2c;
    case Qt::Key_Minus: return keypad ? 0x56 : 0x2d;
    case Qt::Key_Equal: return 0x2e;
    case Qt::Key_BracketLeft: return 0x2f;
    case Qt::Key_BracketRight: return 0x30;
    case Qt::Key_Backslash: return 0x31;
    case Qt::Key_Semicolon: return 0x33;
    case Qt::Key_Apostrophe: return 0x34;
    case Qt::Key_QuoteLeft: return 0x35;
    case Qt::Key_Comma: return keypad ? 0x63 : 0x36;
    case Qt::Key_Period: return keypad ? 0x63 : 0x37;
    case Qt::Key_Slash: return keypad ? 0x54 : 0x38;
    case Qt::Key_CapsLock: return 0x39;
    case Qt::Key_Print: return 0x46;
    case Qt::Key_ScrollLock: return 0x47;
    case Qt::Key_Pause: return 0x48;
    case Qt::Key_Insert: return keypad ? 0x62 : 0x49;
    case Qt::Key_Home: return keypad ? 0x5f : 0x4a;
    case Qt::Key_PageUp: return keypad ? 0x61 : 0x4b;
    case Qt::Key_Delete: return keypad ? 0x63 : 0x4c;
    case Qt::Key_End: return keypad ? 0x59 : 0x4d;
    case Qt::Key_PageDown: return keypad ? 0x5b : 0x4e;
    case Qt::Key_Right: return keypad ? 0x5e : 0x4f;
    case Qt::Key_Left: return keypad ? 0x5c : 0x50;
    case Qt::Key_Down: return keypad ? 0x5a : 0x51;
    case Qt::Key_Up: return keypad ? 0x60 : 0x52;
    case Qt::Key_NumLock: return 0x53;
    case Qt::Key_Asterisk: return keypad ? 0x55 : 0;
    case Qt::Key_Plus: return keypad ? 0x57 : 0;
    case Qt::Key_Clear: return keypad ? 0x5d : 0;
    case Qt::Key_Menu: return 0x65;
    default: return 0;
    }
}
}

QString keyUsageName(int usage)
{
    if (usage >= 0x04 && usage <= 0x1d) return QString(QChar('A' + usage - 0x04));
    if (usage >= 0x1e && usage <= 0x27) return QString::number((usage - 0x1d) % 10);
    if (usage >= 0x3a && usage <= 0x45) return QStringLiteral("F%1").arg(usage - 0x39);
    if (usage >= 0x59 && usage <= 0x62) return QStringLiteral("小键盘 %1").arg((usage - 0x58) % 10);
    switch (usage) {
    case 0x28: return QStringLiteral("Enter");
    case 0x29: return QStringLiteral("Esc");
    case 0x2a: return QStringLiteral("Backspace");
    case 0x2b: return QStringLiteral("Tab");
    case 0x2c: return QStringLiteral("空格");
    case 0x2d: return QStringLiteral("-");
    case 0x2e: return QStringLiteral("=");
    case 0x2f: return QStringLiteral("[");
    case 0x30: return QStringLiteral("]");
    case 0x31: return QStringLiteral("\\");
    case 0x33: return QStringLiteral(";");
    case 0x34: return QStringLiteral("'");
    case 0x35: return QStringLiteral("`");
    case 0x36: return QStringLiteral(",");
    case 0x37: return QStringLiteral(".");
    case 0x38: return QStringLiteral("/");
    case 0x39: return QStringLiteral("Caps Lock");
    case 0x46: return QStringLiteral("Print Screen");
    case 0x47: return QStringLiteral("Scroll Lock");
    case 0x48: return QStringLiteral("Pause");
    case 0x49: return QStringLiteral("Insert");
    case 0x4a: return QStringLiteral("Home");
    case 0x4b: return QStringLiteral("Page Up");
    case 0x4c: return QStringLiteral("Delete");
    case 0x4d: return QStringLiteral("End");
    case 0x4e: return QStringLiteral("Page Down");
    case 0x4f: return QStringLiteral("→");
    case 0x50: return QStringLiteral("←");
    case 0x51: return QStringLiteral("↓");
    case 0x52: return QStringLiteral("↑");
    case 0x53: return QStringLiteral("Num Lock");
    case 0x54: return QStringLiteral("小键盘 /");
    case 0x55: return QStringLiteral("小键盘 *");
    case 0x56: return QStringLiteral("小键盘 -");
    case 0x57: return QStringLiteral("小键盘 +");
    case 0x58: return QStringLiteral("小键盘 Enter");
    case 0x63: return QStringLiteral("小键盘 .");
    case 0x65: return QStringLiteral("菜单键");
    default: return QStringLiteral("HID 0x%1").arg(usage, 2, 16, QChar('0'));
    }
}

int capturedKeyUsage(const QKeyEvent &event)
{
    constexpr auto modifiers = Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier |
                               Qt::MetaModifier | Qt::GroupSwitchModifier;
    if (event.modifiers() & modifiers) return 0;
    // Pause and Num Lock share a scan-code byte in the Windows message.
    if (event.key() == Qt::Key_Pause) return 0x48;
    if (event.key() == Qt::Key_NumLock) return 0x53;
    if (event.key() == Qt::Key_Print) return 0x46;
#ifdef Q_OS_WIN
    if (event.nativeScanCode()) return windowsUsage(event.nativeScanCode());
#endif
    return logicalUsage(event.key(), event.modifiers().testFlag(Qt::KeypadModifier));
}

KeyCaptureDialog::KeyCaptureDialog(const QString &direction, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(QStringLiteral("录制 %1 键位").arg(direction));
    setMinimumWidth(310);
    setFocusPolicy(Qt::StrongFocus);
    auto *layout = new QVBoxLayout(this);
    prompt_ = new QLabel(QStringLiteral("按下并松开要绑定的一个键"));
    prompt_->setWordWrap(true);
    layout->addWidget(prompt_);
    auto *cancel = new QPushButton(uiIcon(UiIcon::Cancel), QStringLiteral("取消"));
    cancel->setFocusPolicy(Qt::NoFocus);
    cancel->setAutoDefault(false);
    layout->addWidget(cancel, 0, Qt::AlignRight);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
}

bool KeyCaptureDialog::event(QEvent *event)
{
    switch (event->type()) {
    case QEvent::ShortcutOverride:
        event->accept();
        return true;
    case QEvent::KeyPress:
    case QEvent::KeyRelease: {
        const auto *key = static_cast<const QKeyEvent *>(event);
        if (key->isAutoRepeat()) return true;
        const int usage = capturedKeyUsage(*key);
        if (event->type() == QEvent::KeyPress && pendingUsage_ == 0) {
            if (usage == 0) {
                prompt_->setText(QStringLiteral("请按一个可用的键。组合键和修饰键无法录制。"));
            } else {
                pendingUsage_ = usage;
                key_ = key->key();
                scan_ = key->nativeScanCode();
                prompt_->setText(QStringLiteral("%1 · 松开后完成").arg(keyUsageName(pendingUsage_)));
            }
        } else if (event->type() == QEvent::KeyRelease && pendingUsage_ != 0 &&
                   (scan_ ? key->nativeScanCode() == scan_ : key->key() == key_)) {
            acceptedUsage_ = pendingUsage_;
            accept();
        }
        return true;
    }
    case QEvent::WindowDeactivate:
        pendingUsage_ = 0;
        if (prompt_) prompt_->setText(QStringLiteral("按下并松开要绑定的一个键"));
        break;
    default:
        break;
    }
    return QDialog::event(event);
}
