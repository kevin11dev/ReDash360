import QtQuick
import Qt.labs.folderlistmodel

// Settings > Preferences: the dashboard's own settings, in groups. Customize
// (the picture behind it, its colour, the clock and achievement pop-ups),
// Sounds (its sounds and where they come from), Search & News, Console (when
// it dims, whether it opens by itself when you sign in, whether games get the
// Performance power profile, the controller as a mouse) and Folders (where
// it looks for games, ROMs, music, videos and pictures).
FocusScope {
    id: preferencesScreen
    visible: false

    property Item returnFocusTo: null

    // "groups": the groups; "menu": one group's settings; "choose": one of the
    // choices for a setting; "background": picking a picture; "folders" and
    // "browse": a kind of folders, and adding one
    property string view: "groups"
    property string choosing: ""                // "theme", "soundPack", "clock", "engine", "news" or "dim"
    property var choices: []                    // [{label, detail, value, current}]

    readonly property bool linux: Qt.platform.os === "linux"

    // The groups, and the settings in each
    readonly property var groups: [
        { id: "customize", label: "Customize", icon: "palette",
          rows: ["background", "theme", "clock", "notifications"],
          about: "How the dashboard looks: the picture behind it, its colour, how the clock shows the time, "
                 + "and the pop-up when you unlock an achievement." },
        { id: "sounds", label: "Sounds", icon: "volume",
          rows: ["sounds", "soundPack", "soundVolume"],
          about: "The dashboard's own sounds: whether they play, which pack they come from, and how loud they are." },
        { id: "web", label: "Search & News", icon: "globe",
          rows: ["engine", "news"],
          about: "Where the search tab sends what you type, and where the News tile on Home gets gaming news." },
        { id: "console", label: "Console", icon: "console",
          rows: ["startup", "dim"].concat(linux ? ["performance", "mouse"] : []),
          about: "How your PC behaves around the dashboard: opening it when you sign in and dimming the screen"
                 + (linux ? ", the Performance power profile while you play, and the controller as a mouse." : ".") },
        { id: "folders", label: "Folders", icon: "folder",
          rows: ["gameFolders", "romFolders", "musicFolders", "videoFolders", "pictureFolders"],
          about: "Where the dashboard looks for your games, ROMs, music, videos and pictures, on any drive." },
    ]

    // The group that's open, and its settings
    property string group: ""
    readonly property var rows: (groups.find(g => g.id === group) || { rows: [] }).rows
    readonly property var groupOpen: groups.find(g => g.id === group) || null

    // The folder rows, and the kind of folders each is
    readonly property var folderKinds: ({ gameFolders: "games", romFolders: "roms", musicFolders: "music",
                                          videoFolders: "videos", pictureFolders: "pictures" })
    function folderRowId(kind) {
        return Object.keys(folderKinds).find(id => folderKinds[id] === kind) || ""
    }

    // The folders screen: which kind is open, and its rows. Games and ROMs are
    // GameLibrary's; music, videos and pictures are Preferences', and start
    // as your usual folder, with Restore Default once you've changed them
    property string foldersKind: "games"
    readonly property bool mediaFolders: foldersKind === "music" || foldersKind === "videos" || foldersKind === "pictures"
    readonly property var folderRows: (mediaFolders ? Preferences.mediaFolders(foldersKind)
                                       : foldersKind === "roms" ? GameLibrary.romFolders : GameLibrary.gameFolders)
                                      .map(folder => ({ label: folder, folder: folder }))
                                      .concat([{ label: "Add a Folder", add: true }])
                                      .concat(mediaFolders && Preferences.mediaFoldersChanged(foldersKind)
                                              ? [{ label: "Restore Default", restore: true }] : [])

    // Y removes a folder; the usual music, video or picture folder stays
    // until you've added another
    function canRemove(row) {
        return !!row && !!row.folder && (!mediaFolders || Preferences.mediaFoldersChanged(foldersKind))
    }

    // The time now, for the clock row; ticks while the screen is open
    property date now: new Date()

    function open() {
        returnFocusTo = Window.activeFocusItem
        view = "groups"
        group = ""
        groupList.currentIndex = 0
        now = new Date()
        Autostart.refresh()
        visible = true
        groupList.forceActiveFocus()
        panelAnimation.restart()
    }

    function openGroup(id) {
        group = id
        view = "menu"
        menu.currentIndex = 0
        menu.forceActiveFocus()
    }

    function close() {
        Preferences.previewing = false
        Preferences.previewColour = ""
        Preferences.previewingSounds = false
        visible = false
        if (returnFocusTo)
            returnFocusTo.forceActiveFocus()
    }

    function back() {
        if (view === "groups") {
            close()
            return
        }
        if (view === "menu") {                  // the groups again, on the one you were in
            view = "groups"
            groupList.forceActiveFocus()
            return
        }
        if (view === "background")
            panelAnimation.restart()
        Preferences.previewing = false
        Preferences.previewColour = ""
        Preferences.previewingSounds = false
        if (view === "browse") {                // out of the folder picker: the folders again
            view = "folders"
            folderList.forceActiveFocus()
            return
        }
        view = "menu"
        menu.forceActiveFocus()
    }

    function label(id) {
        return { background: "Background", theme: "Theme Colour", sounds: "Sound Effects", soundPack: "Sound Pack",
                 soundVolume: "Sound Effects Volume", notifications: "Achievement Notifications",
                 clock: "Clock", engine: "Search Engine", news: "News Site", dim: "Dim Screen",
                 startup: "Start Automatically", performance: "Performance While Playing",
                 mouse: "Controller as Mouse", gameFolders: "Game Folders", romFolders: "ROM Folders",
                 musicFolders: "Music Folders", videoFolders: "Video Folders", pictureFolders: "Picture Folders" }[id] || ""
    }

    function usable(id) {
        if (id === "soundPack" || id === "soundVolume")
            return Preferences.soundEffects
        if (id === "performance")
            return PerformanceMode.available
        return true
    }

    function clockWords(format) {
        return { "": "Automatic", "12": "12-hour", "24": "24-hour" }[format] || ""
    }

    // The sound pack in use: its folder, or "" for your own sounds (also when
    // the chosen one has gone)
    function soundPackInUse() {
        const id = Preferences.soundPack
        return SoundPacks.packs().some(pack => pack.id === id) ? id : ""
    }

    function soundPackName(id) {
        const pack = SoundPacks.packs().find(pack => pack.id === id)
        return pack ? pack.name : "Your Sounds"
    }

    function soundWords(count) {
        return count === 0 ? "None yet" : count === 1 ? "1 sound" : count + " sounds"
    }

    function dimWords(minutes) {
        return minutes <= 0 ? "Off" : minutes === 1 ? "1 minute" : minutes + " minutes"
    }

    // "file:///home/kevin/.local/share/ReDash360/backgrounds/Blades%20Blue.jpg" -> "Blades Blue"
    function pictureName(file) {
        return decodeURIComponent(file.split("/").pop()).replace(/\.[^.]*$/, "")
    }

    // What a row says on the right
    function value(id) {
        switch (id) {
        case "background": return Preferences.background ? pictureName(Preferences.background) : "Default"
        case "theme": return Preferences.themeColour.name
        case "sounds": return Preferences.soundEffects ? "On" : "Off"
        case "soundPack": return soundPackName(soundPackInUse())
        case "soundVolume": return Preferences.soundVolume + "%"
        case "notifications": return Preferences.achievementNotifications ? "On" : "Off"
        case "clock": return clockWords(Preferences.clock)
        case "engine": return Preferences.searchEngine.name
        case "news": return Preferences.newsSite.name
        case "dim": return dimWords(Preferences.dimMinutes)
        case "startup": return Autostart.enabled ? "On" : "Off"
        case "performance": return !PerformanceMode.available ? "–"
                                 : Preferences.performanceWhilePlaying ? "On" : "Off"
        case "mouse": return !Gamepad.mouseEnabled ? "Off" : Gamepad.mousePossible ? "On" : "Restart Needed"
        case "gameFolders": return folderCount(GameLibrary.gameFolders)
        case "romFolders": return folderCount(GameLibrary.romFolders)
        case "musicFolders": case "videoFolders": case "pictureFolders":
            return Preferences.mediaFoldersChanged(folderKinds[id]) ? folderCount(Preferences.mediaFolders(folderKinds[id]))
                                                                    : "Default"
        }
        return ""
    }

    function folderCount(list) {
        return list.length === 0 ? "None" : list.length === 1 ? "1 folder" : list.length + " folders"
    }

    // What the panel on the right says about a row
    function about(id) {
        return {
            background: "The picture behind the dashboard. Add your own to "
                        + "~/.local/share/ReDash360/backgrounds to choose them here.",
            theme: "The colour of the tiles, highlights and bars, instead of the 360's green. "
                   + "You see each one as you move to it.",
            sounds: "The clicks and swooshes as you move around the dashboard.",
            soundPack: "Where the dashboard's sounds come from: your own in ~/.local/share/ReDash360/sounds, "
                       + "or a pack in a folder of its own in there. Steam Deck sound packs work too. "
                       + "You hear each one as you move to it.",
            soundVolume: "How loud the dashboard's sounds are, next to everything else. "
                         + "Press left or right to change it.",
            notifications: "A pop-up at the bottom of the screen when you unlock a Steam achievement, "
                           + "like the 360's, over your game too. To only get this one, turn off Steam's "
                           + "own achievement pop-ups in Steam's settings. For its sound, put "
                           + "achievement.wav in your sounds folder.",
            clock: "How the time shows in the Guide and on your profile.",
            engine: "Where the search tab sends what you type. The results open in your web browser.",
            news: "Where the News tile on Home gets gaming news, next to the news about your Steam games.",
            dim: "Darkens the dashboard when nothing has been pressed for a while, like the 360. "
                 + "Any button brings it back. While this is on, your PC doesn't dim or turn off "
                 + "the screen by itself while the dashboard is in front. Off lets your PC do that again.",
            startup: "Opens the dashboard as soon as you sign in, so your PC starts like a console. "
                     + "If you move the dashboard to another folder, turn this off and on again.",
            performance: PerformanceMode.available
                ? "While a game is running, your PC uses its Performance power profile, so the game gets "
                  + "the full speed of your processor and graphics card. When you close the game it goes "
                  + "back to the profile you had, so it isn't working that hard the rest of the time. "
                  + "If you change the profile yourself while playing, yours stays until the next game."
                : "Switches your PC to its Performance power profile while a game is running. "
                  + "It needs power-profiles-daemon, which most desktops come with, and a PC that has "
                  + "a Performance profile.",
            mouse: Gamepad.mouseEnabled && !Gamepad.mousePossible
                ? "Restart your PC once after installing or updating ReDash360, and the controller "
                  + "works the mouse outside the dashboard."
                : "In apps and on the desktop, the controller works the mouse: the left stick moves "
                  + "it, A clicks, X right-clicks and the right stick scrolls. Never in games. "
                  + "If an app uses the controller itself, press View to let it.",
            gameFolders: view === "browse"
                ? "Go into the folder with your games and choose Use This Folder."
                : "Games on your other drives that aren't in a launcher: Linux games and AppImages, "
                  + "each in a folder here. Steam, Heroic and Faugus games are found on every drive already.",
            romFolders: view === "browse"
                ? "Go into the folder with your ROMs and choose Use This Folder: one with a folder "
                  + "per console in it (snes, ps2 ...), or a console's own folder."
                : "More places with your ROMs, on any drive. ~/ROMs and EmuDeck's and RetroDECK's "
                  + "folders are always looked in.",
            musicFolders: view === "browse"
                ? "Go into the folder with your music and choose Use This Folder."
                : "Where Select Music in the Guide takes you, and the System Music Player when you "
                  + "have no music app. Add folders on any drive; with more than one, you choose "
                  + "which to open. Restore Default goes back to your Music folder.",
            videoFolders: view === "browse"
                ? "Go into the folder with your videos and choose Use This Folder."
                : "Where My Videos on the Apps tab takes you, and the Guide's System Video Player when "
                  + "you have no video app. Add folders on any drive; with more than one, you choose "
                  + "which to open. Restore Default goes back to your Videos folder.",
            pictureFolders: view === "browse"
                ? "Go into the folder with your pictures and choose Use This Folder."
                : "Where Picture Viewer in the Guide takes you. Add folders on any drive; with more "
                  + "than one, you choose which to open. Restore Default goes back to your Pictures folder.",
        }[id] || ""
    }

    function activate(id) {
        if (!usable(id))
            return
        if (id === "background") {
            openPictures()
        } else if (id === "sounds") {
            Preferences.setSoundEffects(!Preferences.soundEffects)
            if (Preferences.soundEffects)
                Sounds.play("select")           // so you hear they're back
        } else if (id === "notifications") {
            Preferences.setAchievementNotifications(!Preferences.achievementNotifications)
            if (Preferences.achievementNotifications)   // what they look like
                Notifications.show({ title: "Achievement unlocked", text: "Turned on notifications",
                                     sound: "achievement" })
        } else if (id === "theme" || id === "soundPack" || id === "clock" || id === "engine" || id === "news"
                   || id === "dim") {
            now = new Date()
            choosing = id
            const chosen = id === "engine" ? Preferences.searchEngine : Preferences.newsSite
            choices = id === "theme"
                ? Preferences.themeColours.map(colour => ({
                      label: colour.name, detail: "", swatch: colour.id,
                      value: colour.id, current: colour.id === Preferences.themeColour.id }))
                : id === "soundPack"
                ? [{ label: "Your Sounds", detail: soundWords(Object.keys(SoundPacks.sounds("")).length), value: "" }]
                      .concat(SoundPacks.packs().map(pack => ({
                          label: pack.name, detail: pack.author ? "by " + pack.author : soundWords(pack.count),
                          value: pack.id })))
                      .map(choice => Object.assign(choice, { current: choice.value === soundPackInUse() }))
                : id === "dim"
                ? [0, 2, 5, 10, 15, 30].map(minutes => ({
                      label: dimWords(minutes), detail: "",
                      value: minutes, current: minutes === Preferences.dimMinutes }))
                : id === "clock"
                ? ["", "12", "24"].map(format => ({
                      label: clockWords(format), detail: Preferences.time(now, format),
                      value: format, current: format === Preferences.clock }))
                : (id === "engine" ? Preferences.searchEngines : Preferences.newsSites).map(option => ({
                      label: option.name, detail: option.site,
                      value: option.id, current: option.id === chosen.id }))
            view = "choose"
            chooser.currentIndex = Math.max(0, choices.findIndex(c => c.current))
            chooser.forceActiveFocus()
        } else if (id === "startup") {
            Autostart.enabled = !Autostart.enabled
        } else if (id === "performance") {
            Preferences.setPerformanceWhilePlaying(!Preferences.performanceWhilePlaying)
        } else if (id === "mouse") {
            Gamepad.mouseEnabled = !Gamepad.mouseEnabled
        } else if (folderKinds[id] !== undefined) {
            foldersKind = folderKinds[id]
            view = "folders"
            folderList.currentIndex = 0
            folderList.forceActiveFocus()
        }
    }

    // Saved before going back, so a sound pack you're hearing is kept, not
    // swapped for the old one and back
    function choose(choice) {
        if (choosing === "theme")
            Preferences.setThemeColour(choice.value)
        else if (choosing === "soundPack")
            Preferences.setSoundPack(choice.value)
        else if (choosing === "dim")
            Preferences.setDimMinutes(choice.value)
        else if (choosing === "clock")
            Preferences.setClock(choice.value)
        else if (choosing === "engine")
            Preferences.setSearchEngine(choice.value)
        else
            Preferences.setNewsSite(choice.value)
        back()
    }

    // Theme Colour and Sound Pack: the dashboard in the one you're on
    function preview(index) {
        if (choosing === "theme") {
            Preferences.previewColour = choices[index].value
        } else if (choosing === "soundPack") {
            Preferences.previewSounds = choices[index].value
            Preferences.previewingSounds = true
        }
    }

    // ---- Choosing a background ---------------------------------------------
    // "Default" first, then every picture in the backgrounds folder. The one
    // you're on shows behind the dashboard straight away.

    function pictureAt(index) {
        return index <= 0 ? "" : pictureFiles.get(index - 1, "fileUrl").toString()
    }

    function openPictures() {
        view = "background"
        const mine = pictureFiles.indexOf(Preferences.background)
        pictures.currentIndex = Preferences.background && mine >= 0 ? mine + 1 : 0
        pictures.positionViewAtIndex(pictures.currentIndex, ListView.Contain)
        pictures.forceActiveFocus()
        showPicture()
    }

    function showPicture() {
        Preferences.preview = pictureAt(pictures.currentIndex)
        Preferences.previewing = true
    }

    function choosePicture() {
        Preferences.setBackground(pictureAt(pictures.currentIndex))
        back()
    }

    FolderListModel {
        id: pictureFiles
        folder: Preferences.backgroundsFolder
        nameFilters: ["*.jpg", "*.jpeg", "*.png", "*.webp"]
        showDirs: false
        caseSensitive: false
    }

    Timer {
        interval: 1000
        running: preferencesScreen.visible
        repeat: true
        onTriggered: preferencesScreen.now = new Date()
    }

    // ---- What's on screen ----------------------------------------------------

    Keys.onEscapePressed: back()

    // Stops the mouse reaching the dashboard underneath
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
    }

    Text {
        x: 142
        anchors.verticalCenter: parent.top
        anchors.verticalCenterOffset: 120
        text: preferencesScreen.view === "choose" ? preferencesScreen.label(preferencesScreen.choosing)
            : preferencesScreen.view === "background" ? "Background"
            : preferencesScreen.view === "folders" || preferencesScreen.view === "browse"
            ? preferencesScreen.label(preferencesScreen.folderRowId(preferencesScreen.foldersKind))
            : preferencesScreen.view === "menu" && preferencesScreen.groupOpen ? preferencesScreen.groupOpen.label
            : "Preferences"
        color: "white"
        font.pixelSize: 50
    }

    Item {
        id: panel
        x: 300; y: 171
        width: 1320; height: 719
        visible: preferencesScreen.view !== "background"

        Rectangle {
            width: 760; height: parent.height
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#F4FBFA" }
                GradientStop { position: 1.0; color: "#D5DFE0" }
            }

            // ---- The groups ----
            ListView {
                id: groupList
                width: parent.width
                height: count * 70
                visible: preferencesScreen.view === "groups"
                interactive: false
                keyNavigationEnabled: true
                highlightMoveDuration: 0
                model: preferencesScreen.groups

                delegate: GroupRow {}

                Keys.onReturnPressed: preferencesScreen.openGroup(preferencesScreen.groups[currentIndex].id)
                Keys.onEnterPressed: preferencesScreen.openGroup(preferencesScreen.groups[currentIndex].id)
            }

            // ---- One group's settings ----
            ListView {
                id: menu
                width: parent.width
                height: Math.min(count, Math.floor(parent.height / 70)) * 70   // whole rows; more scroll
                clip: true
                visible: preferencesScreen.view === "menu"
                interactive: false
                keyNavigationEnabled: true
                highlightMoveDuration: 0
                model: preferencesScreen.rows

                delegate: SettingRow {}

                Keys.onReturnPressed: preferencesScreen.activate(preferencesScreen.rows[currentIndex])
                Keys.onEnterPressed: preferencesScreen.activate(preferencesScreen.rows[currentIndex])
                Keys.onPressed: (event) => {
                    // Left and right change the sound effects' volume
                    if (preferencesScreen.rows[currentIndex] !== "soundVolume" || !Preferences.soundEffects)
                        return
                    if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
                        Preferences.setSoundVolume(Preferences.soundVolume + (event.key === Qt.Key_Right ? 10 : -10))
                        Sounds.play("move")         // at the new volume
                        event.accepted = true
                    }
                }
            }

            // ---- The folders: yours, then Add a Folder (and Restore Default) ----
            ListView {
                id: folderList
                width: parent.width
                height: Math.min(count * 70, parent.height)
                clip: true
                visible: preferencesScreen.view === "folders"
                keyNavigationEnabled: true
                highlightMoveDuration: 0
                model: preferencesScreen.folderRows

                delegate: FolderRow {}

                function activateCurrent() {
                    const row = preferencesScreen.folderRows[currentIndex]
                    if (row && row.add) {
                        preferencesScreen.view = "browse"
                        folderPicker.open()
                    } else if (row && row.restore) {
                        Preferences.restoreMediaFolders(preferencesScreen.foldersKind)
                        currentIndex = 0
                    }
                }
                Keys.onReturnPressed: activateCurrent()
                Keys.onEnterPressed: activateCurrent()
                Keys.onPressed: (event) => {
                    const row = preferencesScreen.folderRows[currentIndex]
                    if (event.key === Qt.Key_Y && preferencesScreen.canRemove(row)) {
                        if (preferencesScreen.mediaFolders)
                            Preferences.removeMediaFolder(preferencesScreen.foldersKind, row.folder)
                        else
                            GameLibrary.removeFolder(preferencesScreen.foldersKind, row.folder)
                        currentIndex = Math.min(currentIndex, count - 1)
                        event.accepted = true
                    }
                }
            }

            // ---- Choosing a folder to add ----
            FolderPicker {
                id: folderPicker
                anchors.fill: parent
                visible: preferencesScreen.view === "browse"
                onChosen: (path) => {
                    if (preferencesScreen.mediaFolders)
                        Preferences.addMediaFolder(preferencesScreen.foldersKind, path)
                    else
                        GameLibrary.addFolder(preferencesScreen.foldersKind, path)
                    preferencesScreen.view = "folders"
                    folderList.currentIndex = preferencesScreen.folderRows.findIndex(row => row.folder === path)
                    folderList.forceActiveFocus()
                }
                onCancelled: preferencesScreen.back()
            }

            // ---- The choices for one setting ----
            ListView {
                id: chooser
                width: parent.width
                height: count * 70
                visible: preferencesScreen.view === "choose"
                interactive: false
                keyNavigationEnabled: true
                highlightMoveDuration: 0
                model: preferencesScreen.choices

                delegate: ChoiceRow {}

                onCurrentIndexChanged: if (activeFocus) preferencesScreen.preview(currentIndex)
                onActiveFocusChanged: if (activeFocus) preferencesScreen.preview(currentIndex)

                Keys.onReturnPressed: preferencesScreen.choose(preferencesScreen.choices[currentIndex])
                Keys.onEnterPressed: preferencesScreen.choose(preferencesScreen.choices[currentIndex])
            }
        }

        // ---- About the selected setting ----
        Rectangle {
            x: 760
            width: 560; height: parent.height
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#C3C9CD" }
                GradientStop { position: 1.0; color: "#9EA6AA" }
            }

            // The group you're on, while choosing one
            readonly property var group: preferencesScreen.view === "groups"
                                         ? preferencesScreen.groups[groupList.currentIndex] || null : null
            readonly property string row: group ? ""
                                        : preferencesScreen.view === "choose" ? preferencesScreen.choosing
                                        : preferencesScreen.view === "folders" || preferencesScreen.view === "browse"
                                        ? preferencesScreen.folderRowId(preferencesScreen.foldersKind)
                                        : preferencesScreen.rows[menu.currentIndex] || ""

            TileIcon {
                x: 40; y: 40
                width: 96; height: 96
                name: parent.group ? parent.group.icon
                    : ({ background: "picture", theme: "palette", sounds: "volume", soundPack: "music",
                        soundVolume: "volume",
                        notifications: "trophy", clock: "clock", engine: "globe", news: "list", dim: "moon",
                        startup: "power", performance: "gauge",
                        mouse: "controller", gameFolders: "folder", romFolders: "folder",
                        musicFolders: "music", videoFolders: "play", pictureFolders: "picture" })[parent.row] || ""
                color: "#2E3336"
            }
            Text {
                x: 40; y: 170
                width: parent.width - 80
                text: parent.group ? parent.group.label : preferencesScreen.label(parent.row)
                color: "#2E3336"
                font.pixelSize: 36
            }
            Text {
                x: 40; y: 226
                width: parent.width - 80
                text: parent.group ? parent.group.about : preferencesScreen.about(parent.row)
                color: "#3A4044"
                font.pixelSize: 28
                wrapMode: Text.Wrap
            }

            // The background you have now
            BackgroundPicture {
                x: 40; y: 449
                width: 480; height: 230
                visible: parent.row === "background"
                file: Preferences.background
            }

            // The volume, big, while it's the one selected
            Column {
                x: 40; y: 420
                width: parent.width - 80
                spacing: 16
                visible: parent.row === "soundVolume"
                opacity: Preferences.soundEffects ? 1 : 0.4
                Text {
                    text: Preferences.soundEffects ? Preferences.soundVolume + "%" : "Off"
                    color: "#2E3336"
                    font.pixelSize: 72
                }
                Rectangle {
                    width: parent.width; height: 22
                    color: "#2B3033"
                    Rectangle {
                        width: parent.width * Preferences.soundVolume / 100
                        height: parent.height
                        color: Preferences.tint("#6BD12B")
                        Behavior on width { NumberAnimation { duration: 150 } }
                    }
                }
            }

            // The time, the way the clock will show it
            Text {
                x: 40; y: 420
                visible: parent.row === "clock"
                text: Preferences.time(preferencesScreen.now,
                                       preferencesScreen.view === "choose" && preferencesScreen.choosing === "clock"
                                       ? preferencesScreen.choices[chooser.currentIndex].value : undefined)
                color: "#2E3336"
                font.pixelSize: 72
            }
        }

        // Like the 360's lists: the panel grows out of the middle
        ParallelAnimation {
            id: panelAnimation
            NumberAnimation { target: panel; property: "scale"; from: 0.45; to: 1; duration: 250; easing.type: Easing.OutCubic }
            NumberAnimation { target: panel; property: "opacity"; from: 0.35; to: 1; duration: 250 }
        }
    }

    // ---- The backgrounds, in a row along the bottom ----
    Item {
        anchors.fill: parent
        visible: preferencesScreen.view === "background"

        Text {
            x: 142; y: 470
            visible: pictureFiles.count === 0
            text: "Add pictures to ~/.local/share/ReDash360/backgrounds\nto choose them here."
            color: "white"
            font.pixelSize: 36
            style: Text.Outline
            styleColor: "#40000000"
        }

        ListView {
            id: pictures
            y: 628
            width: parent.width
            height: 236
            orientation: ListView.Horizontal
            spacing: 26
            leftMargin: 142
            rightMargin: 142
            keyNavigationEnabled: true
            highlightRangeMode: ListView.ApplyRange
            preferredHighlightBegin: 142
            preferredHighlightEnd: width - 142
            highlightMoveDuration: 200
            model: pictureFiles.count + 1

            onCurrentIndexChanged: if (activeFocus) preferencesScreen.showPicture()

            delegate: Item {
                id: tile
                required property int index
                readonly property string file: preferencesScreen.pictureAt(index)
                readonly property bool selected: ListView.isCurrentItem && pictures.activeFocus

                width: 384; height: 216
                y: 10
                scale: selected ? 1.08 : 1.0
                z: selected ? 1 : 0
                Behavior on scale { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

                BackgroundPicture {
                    anchors.fill: parent
                    file: tile.file
                }

                Rectangle {                     // a white edge round the one you're on
                    anchors.fill: parent
                    color: "transparent"
                    border.width: tile.selected ? 5 : 1
                    border.color: tile.selected ? "white" : "#80FFFFFF"
                }

                Rectangle {                     // a tick on the one you have now
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 12
                    width: 44; height: 44
                    color: Preferences.tint("#008E00")
                    visible: tile.file === Preferences.background
                    TileIcon {
                        anchors.centerIn: parent
                        width: 32; height: 32
                        name: "check"
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    onEntered: if (Pointer.active) pictures.currentIndex = tile.index
                    onClicked: {
                        pictures.currentIndex = tile.index
                        preferencesScreen.choosePicture()
                    }
                }
            }

            Keys.onReturnPressed: preferencesScreen.choosePicture()
            Keys.onEnterPressed: preferencesScreen.choosePicture()
        }

        Text {
            x: 142; y: 884
            text: pictures.currentIndex > 0 ? preferencesScreen.pictureName(preferencesScreen.pictureAt(pictures.currentIndex))
                                            : "Default"
            color: "white"
            font.pixelSize: 36
            style: Text.Outline
            styleColor: "#40000000"
        }
    }

    Row {
        x: 138; y: 973
        spacing: 30
        ButtonHint {
            button: "A"
            label: preferencesScreen.view === "background" ? "Choose"
                 : preferencesScreen.view === "browse" ? "Open" : "Select"
            visible: preferencesScreen.view === "folders"
                     ? !!(preferencesScreen.folderRows[folderList.currentIndex] || {}).add
                       || !!(preferencesScreen.folderRows[folderList.currentIndex] || {}).restore
                     : preferencesScreen.view !== "menu"
                       || (preferencesScreen.usable(preferencesScreen.rows[menu.currentIndex])
                           && preferencesScreen.rows[menu.currentIndex] !== "soundVolume")
        }
        ButtonHint { button: "B"; label: "Back" }
        ButtonHint {
            button: "Y"
            label: "Remove"
            visible: preferencesScreen.view === "folders"
                     && preferencesScreen.canRemove(preferencesScreen.folderRows[folderList.currentIndex])
        }
    }

    // ---- Pieces ----------------------------------------------------------------

    // A group: its icon and name
    component GroupRow: Rectangle {
        id: groupRow
        required property int index
        required property var modelData
        readonly property bool selected: ListView.isCurrentItem && ListView.view.activeFocus
        readonly property color ink: selected ? "white" : "#222222"

        width: ListView.view.width
        height: 70
        color: selected ? Preferences.tint("#008E00") : "transparent"

        TileIcon {
            x: 30
            anchors.verticalCenter: parent.verticalCenter
            width: 36; height: 36
            name: groupRow.modelData.icon
            color: groupRow.ink
        }
        Text {
            x: 90
            anchors.verticalCenter: parent.verticalCenter
            text: groupRow.modelData.label
            color: groupRow.ink
            font.pixelSize: 36
        }
        Column {
            anchors.bottom: parent.bottom
            width: parent.width
            visible: !groupRow.selected && groupRow.ListView.view.currentIndex !== groupRow.index + 1
            Rectangle { width: parent.width; height: 1; color: "#8E979A" }
            Rectangle { width: parent.width; height: 1; color: "#C4CCCF" }
        }
        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            onEntered: if (Pointer.active) groupRow.ListView.view.currentIndex = groupRow.index
            onClicked: {
                groupRow.ListView.view.currentIndex = groupRow.index
                preferencesScreen.openGroup(groupRow.modelData.id)
            }
        }
    }

    // A background, small: the picture, or the dashboard's own grey
    component BackgroundPicture: Rectangle {
        property string file

        clip: true
        gradient: Gradient {                    // the same grey as Main.qml's
            GradientStop { position: 0.00; color: "#525357" }
            GradientStop { position: 0.20; color: "#65666a" }
            GradientStop { position: 0.40; color: "#808185" }
            GradientStop { position: 0.60; color: "#a0a0a2" }
            GradientStop { position: 0.78; color: "#b3b3b5" }
            GradientStop { position: 0.88; color: "#acadaf" }
            GradientStop { position: 1.00; color: "#8a8b8f" }
        }

        Image {
            anchors.fill: parent
            source: parent.file
            fillMode: Image.PreserveAspectCrop
            sourceSize.width: 480
            asynchronous: true
        }
    }

    // A setting: its name, and what it's set to on the right
    component SettingRow: Rectangle {
        id: row
        required property int index
        required property string modelData
        readonly property bool selected: ListView.isCurrentItem && ListView.view.activeFocus
        readonly property bool usable: preferencesScreen.usable(modelData)
        readonly property color ink: selected ? "white" : usable ? "#222222" : "#9AA3A6"

        width: ListView.view.width
        height: 70
        color: selected ? Preferences.tint("#008E00") : "transparent"

        Text {
            x: 45
            anchors.verticalCenter: parent.verticalCenter
            text: preferencesScreen.label(row.modelData)
            color: row.ink
            font.pixelSize: 36
        }

        Rectangle {                             // a little volume bar
            anchors.right: value.left
            anchors.rightMargin: 18
            anchors.verticalCenter: parent.verticalCenter
            width: 120; height: 14
            visible: row.modelData === "soundVolume"
            color: row.selected ? Preferences.tint("#1F5C12") : "#2B3033"
            opacity: row.usable ? 1 : 0.4
            Rectangle {
                width: parent.width * Preferences.soundVolume / 100
                height: parent.height
                color: row.selected ? "white" : Preferences.tint("#6BD12B")
            }
        }

        Text {
            id: value
            anchors.right: parent.right
            anchors.rightMargin: 45
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, 300)
            horizontalAlignment: Text.AlignRight
            text: preferencesScreen.value(row.modelData)
            color: row.ink
            font.pixelSize: 32
            elide: Text.ElideRight
        }

        Column {
            anchors.bottom: parent.bottom
            width: parent.width
            visible: !row.selected && row.ListView.view.currentIndex !== row.index + 1
            Rectangle { width: parent.width; height: 1; color: "#8E979A" }
            Rectangle { width: parent.width; height: 1; color: "#C4CCCF" }
        }

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            onEntered: if (Pointer.active) row.ListView.view.currentIndex = row.index
            onClicked: {
                row.ListView.view.currentIndex = row.index
                preferencesScreen.activate(row.modelData)
            }
        }
    }

    // One of your folders, then Add a Folder (and Restore Default)
    component FolderRow: Rectangle {
        id: folderRow
        required property int index
        required property var modelData
        readonly property bool selected: ListView.isCurrentItem && ListView.view.activeFocus
        readonly property color ink: selected ? "white" : "#222222"

        width: ListView.view.width
        height: 70
        color: selected ? Preferences.tint("#008E00") : "transparent"

        TileIcon {
            x: 30
            anchors.verticalCenter: parent.verticalCenter
            width: 36; height: 36
            name: folderRow.modelData.add ? "plus" : folderRow.modelData.restore ? "home" : "folder"
            color: folderRow.ink
        }
        Text {
            x: 90
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - 45
            text: folderRow.modelData.label
            color: folderRow.ink
            font.pixelSize: folderRow.modelData.folder ? 30 : 36
            elide: Text.ElideMiddle
        }
        Column {
            anchors.bottom: parent.bottom
            width: parent.width
            visible: !folderRow.selected && folderRow.ListView.view.currentIndex !== folderRow.index + 1
            Rectangle { width: parent.width; height: 1; color: "#8E979A" }
            Rectangle { width: parent.width; height: 1; color: "#C4CCCF" }
        }
        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            onEntered: if (Pointer.active) folderRow.ListView.view.currentIndex = folderRow.index
            onClicked: {
                folderRow.ListView.view.currentIndex = folderRow.index
                folderRow.ListView.view.activateCurrent()
            }
        }
    }

    // A choice: a tick next to the one in use now
    component ChoiceRow: Rectangle {
        id: choice
        required property int index
        required property var modelData
        readonly property bool selected: ListView.isCurrentItem && ListView.view.activeFocus
        readonly property color ink: selected ? "white" : "#222222"

        width: ListView.view.width
        height: 70
        color: selected ? Preferences.tint("#008E00") : "transparent"

        TileIcon {
            x: 30
            anchors.verticalCenter: parent.verticalCenter
            width: 36; height: 36
            name: "check"
            color: choice.ink
            visible: choice.modelData.current
        }
        Text {
            x: 90
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - detail.width - 70
            text: choice.modelData.label
            color: choice.ink
            font.pixelSize: 36
            elide: Text.ElideRight
        }
        Text {
            id: detail
            anchors.right: parent.right
            anchors.rightMargin: 45
            anchors.verticalCenter: parent.verticalCenter
            text: choice.modelData.detail
            color: choice.selected ? "white" : "#5A6064"
            font.pixelSize: 28
        }
        Rectangle {                             // Theme Colour: a square of the colour
            anchors.right: parent.right
            anchors.rightMargin: 45
            anchors.verticalCenter: parent.verticalCenter
            width: 44; height: 44
            visible: !!choice.modelData.swatch
            color: choice.modelData.swatch ? Preferences.tint("#009000", choice.modelData.swatch) : "transparent"
            border.width: 2
            border.color: "white"
        }

        Column {
            anchors.bottom: parent.bottom
            width: parent.width
            visible: !choice.selected && choice.ListView.view.currentIndex !== choice.index + 1
            Rectangle { width: parent.width; height: 1; color: "#8E979A" }
            Rectangle { width: parent.width; height: 1; color: "#C4CCCF" }
        }

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            onEntered: if (Pointer.active) choice.ListView.view.currentIndex = choice.index
            onClicked: {
                choice.ListView.view.currentIndex = choice.index
                preferencesScreen.choose(choice.modelData)
            }
        }
    }
}