// A mouse whose wheel is turned: mouse <x> <y> <angle> <times> <pause>, or whose button is clicked, with
// "middle" or "right" for the angle. Something like "keys:29+15" presses these keys of a keyboard at
// once; the numbers say where they are, whatever is written on them. It is plugged into the KWin on this message bus, so the events
// arrive in the window exactly as those of a real mouse do.
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#include <QElapsedTimer>

#include <libei.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <unistd.h>

#include <memory>

int main(int argc, char **argv)
{
    const QCoreApplication app(argc, argv);
    if (argc != 6) {
        return 2;
    }
    constexpr int kDevices = 1 | 2; // of KWin's kinds of devices: 1 keyboard, 2 pointer, 4 touch
    QDBusMessage call = QDBusMessage::createMethodCall("org.kde.KWin", "/org/kde/KWin/EIS/RemoteDesktop", "org.kde.KWin.EIS.RemoteDesktop", "connectToEIS");
    call << kDevices;
    const QDBusMessage reply = QDBusConnection::sessionBus().call(call);
    if (reply.type() != QDBusMessage::ReplyMessage) {
        qCritical("%s", qPrintable(reply.errorMessage()));
        return 1;
    }
    const auto socket = reply.arguments().constFirst().value<QDBusUnixFileDescriptor>();
    const std::unique_ptr<ei, decltype(&ei_unref)> context(ei_new_sender(nullptr), &ei_unref);
    ei_configure_name(context.get(), "puls-test");
    ei_setup_backend_fd(context.get(), dup(socket.fileDescriptor()));

    ei_device *pointer = nullptr;
    ei_device *wheel = nullptr;
    ei_device *buttons = nullptr;
    ei_device *keyboard = nullptr;
    const auto wait = [&](int milliseconds) {
        QElapsedTimer timer;
        timer.start();
        do {
            pollfd ready{ei_get_fd(context.get()), POLLIN, 0};
            poll(&ready, 1, std::max(0, milliseconds - static_cast<int>(timer.elapsed())));
            ei_dispatch(context.get());
            while (ei_event *event = ei_get_event(context.get())) {
                if (ei_event_get_type(event) == EI_EVENT_SEAT_ADDED) {
                    ei_seat_bind_capabilities(ei_event_get_seat(event), EI_DEVICE_CAP_POINTER_ABSOLUTE, EI_DEVICE_CAP_SCROLL, EI_DEVICE_CAP_BUTTON,
                                              EI_DEVICE_CAP_KEYBOARD, nullptr);
                } else if (ei_event_get_type(event) == EI_EVENT_DEVICE_RESUMED) {
                    ei_device *device = ei_event_get_device(event);
                    ei_device_start_emulating(device, 1);
                    pointer = ei_device_has_capability(device, EI_DEVICE_CAP_POINTER_ABSOLUTE) ? device : pointer;
                    wheel = ei_device_has_capability(device, EI_DEVICE_CAP_SCROLL) ? device : wheel;
                    keyboard = ei_device_has_capability(device, EI_DEVICE_CAP_KEYBOARD) ? device : keyboard;
                    buttons = ei_device_has_capability(device, EI_DEVICE_CAP_BUTTON) ? device : buttons;
                }
                ei_event_unref(event);
            }
        } while (timer.elapsed() < milliseconds);
    };
    wait(300);
    if (!pointer || !wheel || !buttons) {
        qCritical("KWin offers no pointer");
        return 1;
    }
    const QByteArray action(argv[3]);
    if (action.startsWith("keys:")) {
        if (!keyboard) {
            qCritical("KWin offers no keyboard");
            return 1;
        }
        const QByteArrayList keys = action.mid(5).split('+');
        for (const bool down : {true, false}) {
            for (qsizetype i = 0; i < keys.size(); ++i) {
                ei_device_keyboard_key(keyboard, keys[down ? i : keys.size() - 1 - i].toUInt(), down);
                ei_device_frame(keyboard, ei_now(context.get()));
                wait(atoi(argv[5]));
            }
        }
        wait(50);
        return 0;
    }
    for (const double nudge : {1.0, 0.0}) {
        ei_device_pointer_motion_absolute(pointer, atof(argv[1]) + nudge, atof(argv[2]));
        ei_device_frame(pointer, ei_now(context.get()));
        wait(20);
    }
    const bool clicks = action == "middle" || action == "right";
    for (int i = 0; i < atoi(argv[4]); ++i) {
        if (clicks) {
            for (const bool down : {true, false}) {
                ei_device_button_button(buttons, action == "middle" ? BTN_MIDDLE : BTN_RIGHT, down);
                ei_device_frame(buttons, ei_now(context.get()));
                wait(atoi(argv[5]));
            }
            continue;
        }
        ei_device_scroll_discrete(wheel, 0, -atoi(argv[3])); // up is positive in Qt, negative here
        ei_device_frame(wheel, ei_now(context.get()));
        wait(atoi(argv[5]));
    }
    wait(50);
    return 0;
}
