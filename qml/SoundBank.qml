import QtQuick
import QtMultimedia

// A player for every file of the sound pack (Sounds.qml), found by name
// ("move" plays the pack's move sound). A sound with more than one file plays
// one of them at random each time. Files added or removed while it's running
// are picked up too (SoundPacks watches the folder).
QtObject {
    id: bank

    // The pack's files: {"move": [file URL, ...], ...}
    property var files: ({})
    property real volume: 1

    // Bluetooth headphones go to sleep a few seconds after the last sound,
    // and take longer to wake up than a click lasts, so they'd miss every
    // one. While this is on, a silent loop keeps them listening
    property bool keepAwake: false

    // The output sound goes to (pactl's name for it, AudioSettings.output).
    // Each sound is sent there by name instead of following Qt's idea of the
    // default output: Qt 6.12 stops noticing the default change once
    // PipeWire restarts at login, and would keep playing into the old one
    property string output

    property MediaDevices devices: MediaDevices {}

    readonly property var device: {
        const outputs = devices.audioOutputs
        for (let i = 0; i < outputs.length; i++) {
            if (bank.nameOf(outputs[i]) === output)
                return outputs[i]
        }
        return devices.defaultAudioOutput
    }

    onDeviceChanged: {
        console.log("Sounds: playing through", device.description || "nothing")
        lookSoon.restart()
    }

    // Qt starts a new sound for the new output: is it connected, and loud enough?
    property Timer lookSoon: Timer {
        interval: 3000
        onTriggered: AudioSettings.refresh()
    }

    // Qt's id for an output is pactl's name for it, as bytes
    function nameOf(device) {
        const bytes = new Uint8Array(device.id)
        let name = ""
        for (let i = 0; i < bytes.length; i++)
            name += String.fromCharCode(bytes[i])
        return name
    }

    // The players are only made again when the files really change, not each
    // time the same pack is looked up again
    readonly property string filesText: JSON.stringify(files)
    readonly property var entries: {
        const files = JSON.parse(filesText)
        const list = []
        for (const name in files) {
            for (const url of files[name])
                list.push({ name: name, url: url })
        }
        return list
    }

    property var players: ({})                  // "move" -> [SoundEffect, ...]

    // A sound asked for while its pack is still loading (you've just moved
    // to it in Preferences): it plays as soon as it's ready, if that's soon
    property string waiting
    property double waitingSince: 0

    function has(name) {
        return players[name] !== undefined
    }

    function play(name) {
        const all = players[name]
        if (all === undefined)
            return
        const ready = all.filter(player => player.status === SoundEffect.Ready)
        if (ready.length > 0) {
            ready[Math.floor(Math.random() * ready.length)].play()
        } else {
            waiting = name
            waitingSince = Date.now()
        }
    }

    function loaded(player) {
        if (waiting === player.name && Date.now() - waitingSince < 1000) {
            waiting = ""
            player.play()
        }
    }

    property Instantiator sounds: Instantiator {
        model: bank.entries

        delegate: SoundEffect {
            id: player
            required property var modelData
            readonly property string name: modelData.name
            source: modelData.url
            volume: bank.volume
            audioDevice: bank.device
            onStatusChanged: if (status === SoundEffect.Ready) bank.loaded(player)
        }

        onObjectAdded: (index, player) => {
            const list = bank.players[player.name] || []
            list.push(player)
            bank.players[player.name] = list
        }
        onObjectRemoved: (index, player) => {
            const list = (bank.players[player.name] || []).filter(other => other !== player)
            if (list.length > 0)
                bank.players[player.name] = list
            else
                delete bank.players[player.name]
        }
    }

    // The silent loop: any of the sounds, muted (it plays nothing, but the
    // headphones hear something's playing)
    property SoundEffect awake: SoundEffect {
        source: bank.entries.length > 0 ? bank.entries[0].url : ""
        loops: SoundEffect.Infinite
        muted: true
        audioDevice: bank.device

        readonly property bool wanted: bank.keepAwake && status === SoundEffect.Ready
        onWantedChanged: wanted ? play() : stop()
    }
}