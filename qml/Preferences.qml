pragma Singleton
import QtQuick
import QtCore

// Settings > Preferences: the dashboard's own settings, saved in
// ReDash360.conf under [preferences] (the background and colour under [theme])
QtObject {
    id: preferences

    // The picture behind the dashboard, as a file URL; "" = the grey one
    readonly property string background: theme.background

    // Pictures to choose from go in ~/.local/share/ReDash360/backgrounds
    readonly property string backgroundsFolder: UserProfile.dataFolder + "/backgrounds"

    // What's behind the dashboard right now: while you're choosing, the
    // picture you're on, so you see it before you pick it
    readonly property string shownBackground: previewing ? preview : theme.background
    property bool previewing: false
    property string preview

    // The colour the dashboard's green turns into. Each one turns the green
    // round to its own hue (and its lightness and how strong it is, so they
    // all look as bright as the green). Every green on the dashboard goes
    // through tint(); a few stay green on purpose: things that say "OK" or
    // "connected", the A button, and Microsoft's games.
    readonly property var themeColours: [
        { id: "green", name: "Green", hue: 120, saturation: 1, lightness: 1 },
        { id: "blue", name: "Blue", hue: 210, saturation: 1, lightness: 1.15 },
        { id: "teal", name: "Teal", hue: 178, saturation: 1, lightness: 0.95 },
        { id: "purple", name: "Purple", hue: 275, saturation: 0.8, lightness: 1.2 },
        { id: "pink", name: "Pink", hue: 325, saturation: 0.85, lightness: 1.25 },
        { id: "red", name: "Red", hue: 358, saturation: 0.9, lightness: 1.2 },
        { id: "orange", name: "Orange", hue: 28, saturation: 1, lightness: 1.3 },
        { id: "slate", name: "Slate", hue: 200, saturation: 0.08, lightness: 1.3 },
    ]
    // While you're choosing, the one you're on, so you see it before you pick it
    property string previewColour
    readonly property var themeColour: {
        const id = previewColour || theme.colour
        return themeColours.find(c => c.id === id) || themeColours[0]
    }

    // One of the dashboard's greens ("#009000") in the theme colour, or in
    // the colour with this id
    function tint(green, colourId) {
        const colour = colourId === undefined ? themeColour
                     : themeColours.find(c => c.id === colourId) || themeColours[0]
        if (colour.id === "green")
            return green
        const c = Qt.lighter(green, 1)          // the same colour, read as a color
        return Qt.hsla((c.hslHue + (colour.hue - 120) / 360 + 1) % 1,
                       Math.min(1, c.hslSaturation * colour.saturation),
                       Math.min(1, c.hslLightness * colour.lightness),
                       c.a)
    }

    // The dashboard's sounds, and how loud they are (0-100)
    readonly property bool soundEffects: saved.soundEffects
    readonly property int soundVolume: saved.soundVolume

    // Where they come from: "" = your own, straight in the sounds folder, or
    // a pack's folder in there (SoundPacks). While you're choosing, the pack
    // you're on, so you hear it as you move to it
    readonly property string soundPack: saved.soundPack
    readonly property string shownSoundPack: previewingSounds ? previewSounds : saved.soundPack
    property bool previewingSounds: false
    property string previewSounds

    // A pop-up when you unlock an achievement (Notification.qml)
    readonly property bool achievementNotifications: saved.achievementNotifications

    // Minutes with nothing pressed before the dashboard dims; 0 = never (ScreenDim)
    readonly property int dimMinutes: saved.dimMinutes

    // The Performance power profile while a game is running, and back to the
    // one you had after (PerformanceMode)
    readonly property bool performanceWhilePlaying: saved.performanceWhilePlaying

    // "" = how your region writes the time, "12" = 3:45 PM, "24" = 15:45
    readonly property string clock: saved.clock

    // Music, Video and Picture Folders: where the dashboard and the Guide take
    // you for each kind ("music", "videos" or "pictures"). Saved as
    // {"music": ["/home/me/Music", "/run/media/me/HDD/Music"], ...}; a kind
    // that isn't in there uses its usual folder (~/Music, ~/Videos, ~/Pictures)
    readonly property var savedMediaFolders: {
        try {
            const folders = JSON.parse(saved.mediaFolders)
            return folders !== null && typeof folders === "object" ? folders : {}
        } catch (error) {
            return {}
        }
    }

    // Where the search tab looks on the web
    readonly property var searchEngines: [
        { id: "google", name: "Google", site: "google.com", url: "https://www.google.com/search?q=" },
        { id: "duckduckgo", name: "DuckDuckGo", site: "duckduckgo.com", url: "https://duckduckgo.com/?q=" },
        { id: "brave", name: "Brave Search", site: "search.brave.com", url: "https://search.brave.com/search?q=" },
        { id: "bing", name: "Bing", site: "bing.com", url: "https://www.bing.com/search?q=" },
        { id: "ecosia", name: "Ecosia", site: "ecosia.org", url: "https://www.ecosia.org/search?q=" },
    ]
    readonly property var searchEngine: searchEngines.find(e => e.id === saved.searchEngine) || searchEngines[0]

    // Where Home's News tile gets gaming news (the site's RSS feed), next to
    // the news about your Steam games
    readonly property var newsSites: [
        { id: "gamingonlinux", name: "GamingOnLinux", site: "", url: "https://www.gamingonlinux.com/article_rss.php" },
        { id: "pcgamer", name: "PC Gamer", site: "", url: "https://www.pcgamer.com/rss/" },
        { id: "rockpapershotgun", name: "Rock Paper Shotgun", site: "", url: "https://www.rockpapershotgun.com/feed" },
        { id: "eurogamer", name: "Eurogamer", site: "", url: "https://www.eurogamer.net/feed" },
        { id: "off", name: "Off", site: "Just your Steam games", url: "" },
    ]
    readonly property var newsSite: newsSites.find(s => s.id === saved.newsSite) || newsSites[0]

    function setBackground(file) {
        theme.background = file
    }

    function setThemeColour(id) {
        theme.colour = id
    }

    function setDimMinutes(minutes) {
        saved.dimMinutes = minutes
    }

    function setPerformanceWhilePlaying(on) {
        saved.performanceWhilePlaying = on
    }

    function setSoundEffects(on) {
        saved.soundEffects = on
    }

    function setSoundPack(id) {
        saved.soundPack = id
    }

    function setSoundVolume(percent) {
        saved.soundVolume = Math.max(0, Math.min(100, percent))
    }

    function setAchievementNotifications(on) {
        saved.achievementNotifications = on
    }

    function setClock(format) {
        saved.clock = format
    }

    function setSearchEngine(id) {
        saved.searchEngine = id
    }

    function setNewsSite(id) {
        saved.newsSite = id
    }

    // ---- Music, Video and Picture Folders --------------------------------------

    // A kind's usual folder, as a path
    function defaultMediaFolder(kind) {
        const location = kind === "music" ? StandardPaths.MusicLocation
                       : kind === "videos" ? StandardPaths.MoviesLocation
                       : StandardPaths.PicturesLocation
        return localPath(StandardPaths.writableLocation(location))
    }

    // Have you changed this kind's folders from the usual one?
    function mediaFoldersChanged(kind) {
        const folders = savedMediaFolders[kind]
        return Array.isArray(folders) && folders.length > 0
    }

    // A kind's folders: yours, or the usual one
    function mediaFolders(kind) {
        return mediaFoldersChanged(kind) ? savedMediaFolders[kind].slice() : [defaultMediaFolder(kind)]
    }

    function setMediaFolders(kind, folders) {
        const all = Object.assign({}, savedMediaFolders)
        if (folders.length === 0 || (folders.length === 1 && folders[0] === defaultMediaFolder(kind)))
            delete all[kind]                    // the usual one again
        else
            all[kind] = folders
        saved.mediaFolders = JSON.stringify(all)
    }

    function addMediaFolder(kind, path) {
        const folder = localPath(path).replace(/(.)\/+$/, "$1")      // no / on the end
        const folders = mediaFolders(kind)
        if (folder !== "" && !folders.includes(folder))
            setMediaFolders(kind, folders.concat([folder]))
    }

    // The last one you remove leaves the usual one
    function removeMediaFolder(kind, path) {
        setMediaFolders(kind, mediaFolders(kind).filter(folder => folder !== path))
    }

    function restoreMediaFolders(kind) {
        setMediaFolders(kind, [])
    }

    // A folder's name, for lists ("/run/media/me/HDD/Music" -> "Music")
    function folderName(path) {
        const parts = path.split("/").filter(part => part !== "")
        return parts.length > 0 ? parts[parts.length - 1] : path
    }

    // Names for a list of folders, to choose from: "Music", or "Music (HDD)"
    // where two have the same name
    function folderLabels(folders) {
        const names = folders.map(folder => folderName(folder))
        return folders.map((folder, i) => {
            if (names.filter(name => name === names[i]).length === 1)
                return names[i]
            const parts = folder.split("/").filter(part => part !== "")
            return parts.length > 1 ? names[i] + " (" + parts[parts.length - 2] + ")" : folder
        })
    }

    // Open a folder in your file manager
    function openFolder(path) {
        Qt.openUrlExternally(folderUrl(path))
    }

    // "file:///home/me/My%20Music" -> "/home/me/My Music" (and "file:///C:/Music" -> "C:/Music")
    function localPath(pathOrUrl) {
        const text = pathOrUrl.toString()
        if (!text.startsWith("file:"))
            return text
        return decodeURIComponent(text.replace(/^file:\/\//, "")).replace(/^\/([A-Za-z]:)/, "$1")
    }

    // ...and back: "/home/me/My Music" -> "file:///home/me/My%20Music"
    function folderUrl(path) {
        const parts = path.replace(/\\/g, "/").split("/")
        return "file://" + (path.startsWith("/") ? "" : "/")
               + parts.map(part => /^[A-Za-z]:$/.test(part) ? part : encodeURIComponent(part)).join("/")
    }

    // The web page with your search engine's results for text
    function webSearch(text) {
        return searchEngine.url + encodeURIComponent(text)
    }

    // The time the way the clock is set to show it (or as `format` would)
    function time(date, format) {
        const clock = format !== undefined ? format : preferences.clock
        const pattern = clock === "12" ? "h:mm AP"
                      : clock === "24" ? "HH:mm"
                      : Qt.locale().timeFormat(Locale.ShortFormat).replace(":ss", "")
        return date.toLocaleTimeString(Qt.locale(), pattern)
    }

    property Settings theme: Settings {
        category: "theme"
        property string background
        property string colour: "green"
    }

    property Settings saved: Settings {
        category: "preferences"
        property bool soundEffects: true
        property int soundVolume: 100
        property string soundPack
        property bool achievementNotifications: true
        property int dimMinutes: 10
        property bool performanceWhilePlaying: true
        property string clock
        property string searchEngine: "google"
        property string newsSite: "gamingonlinux"
        property string mediaFolders: "{}"
    }
}