pragma Singleton
import QtQuick

// Pop-up notifications at the bottom of the screen, like the 360's, over
// games too (NotificationWindow.qml shows them, Notification.qml is how one
// looks). One at a time: the next waits until the last has gone.
//
//   Notifications.show({ title: "Achievement unlocked", text: "First Steps",
//                        icon: "https://...", sound: "achievement" })
//
// title, text, points, icon, glyph and player are as in Notification.qml;
// sound is the sound it makes (sounds/<sound>.wav), "notification" if left out
QtObject {
    signal posted(var note)

    function show(note) {
        posted(note || {})
    }
}