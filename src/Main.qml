import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Fanview

ApplicationWindow {
    id: win
    width: 960
    height: 640
    // Half of a small screen, so that a tile never has to grow.
    minimumWidth: 560
    minimumHeight: 440
    visible: true
    title: "Fanview"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property var computer: backend.current
    readonly property bool working: computer.trouble === ""
    // The selected fan or temperature.
    readonly property var part: working && list.currentItem ? list.currentItem.modelData : null

    readonly property color muted: theme.colors.muted || theme.foreground
    readonly property color warning: theme.colors.red || theme.accent
    // Where a range starts and ends, in the graph and on the slider.
    readonly property color lowColor: theme.colors.yellow || theme.accent
    readonly property color highColor: warning

    function number(value) {
        return Number(value).toLocaleString(Qt.locale(), "f", 0)
    }

    // A number the user sets, with the decimals it has.
    function exact(value) {
        let digits = 0
        while (digits < 2 && Math.abs(value - Number(value.toFixed(digits))) > 0.001)
            ++digits
        return Number(value).toLocaleString(Qt.locale(), "f", digits)
    }

    // A value of a part's range, like 43%, 1,250 rpm or 80 °C.
    function inUnit(part, value) {
        switch (part.unit) {
        case "percent": return qsTr("%1%").arg(exact(value))
        case "rpm": return qsTr("%1 rpm").arg(exact(value))
        }
        return qsTr("%1 °C").arg(exact(value))
    }

    // The low end of a part's range. At 0 a graphics card runs its fans itself.
    function lowInUnit(part, value) {
        return part.lowest > 0 && value === 0 ? qsTr("Automatic") : inUnit(part, value)
    }

    function reading(part) {
        if (isNaN(part.value))
            return "–"
        return part.kind === "fan" ? qsTr("%1 rpm").arg(number(part.value)) : qsTr("%1 °C").arg(number(part.value))
    }

    // The config's names are short words for a machine; these are for people.
    function titleOf(name) {
        switch (name) {
        case "cpu": return qsTr("CPU")
        case "cpu-hotspot": return qsTr("CPU hotspot")
        case "gpu": return qsTr("GPU")
        case "vrm": return qsTr("Power stage (VRM)")
        case "ssd": return qsTr("SSD")
        case "chipset": return qsTr("Chipset")
        case "case": return qsTr("Case")
        case "heatsink": return qsTr("Heatsinks")
        case "surface": return qsTr("Surface")
        }
        const numbered = name.match(/^fan(\d+)$/)
        if (numbered)
            return qsTr("Fan %1").arg(numbered[1])
        return name.charAt(0).toUpperCase() + name.slice(1).replace(/[-_]/g, " ")
    }

    // What a part is doing, in a few words.
    function doing(part) {
        if (part.kind === "fan") {
            if (part.failed)
                return qsTr("Not turning")
            if (computer.fullSpeed)
                return qsTr("Full speed")
            if (part.ledBy !== "")
                return qsTr("Sped up by %1").arg(titleOf(part.ledBy))
            if (part.percent >= 1)
                return qsTr("Slowing down")
            return part.lowest > 0 && part.low === 0 ? qsTr("Automatic") : qsTr("Idle speed")
        }
        if (part.failed)
            return qsTr("No reading, so its fans are at full speed")
        if (part.percent >= 1)
            return qsTr("Fans sped up %1%").arg(number(part.percent))
        return qsTr("Fans speed up at %1 °C").arg(exact(part.low))
    }

    // The fans that follow a temperature, or the temperatures a fan follows.
    function linked(part) {
        if (part.kind === "fan")
            return part.follows.map(titleOf).join(", ")
        return computer.parts.filter(p => p.kind === "fan" && p.follows.includes(part.name))
                             .map(fullTitleOf).join(", ")
    }

    // A fan can share its name with a temperature, so away from the list it says what it is.
    function fullTitleOf(part) {
        const title = titleOf(part.name)
        return part.kind === "fan" && !/^fan\d+$/.test(part.name) ? qsTr("%1 fan").arg(title) : title
    }

    // The programs worth a name: what rounds to nothing is left out.
    readonly property var programs: computer.programs.filter(program => program.percent >= 0.5)

    function moveLow(steps) {
        if (part)
            computer.setRange(part, part.low + steps * part.step, part.high)
    }
    function moveHigh(steps) {
        if (part)
            computer.setRange(part, part.low, part.high + steps * part.step)
    }

    // The value so many steps on, so that an odd one from the config file gets
    // onto whole steps.
    function stepped(value, step, steps) {
        const at = value / step
        return (steps > 0 ? Math.floor(at + 0.001) : Math.ceil(at - 0.001)) * step + steps * step
    }
    // The rest of a temperature's curve.
    readonly property bool curved: part !== null && part.kind === "temperature"
    function moveBend(steps) {
        if (curved)
            computer.setShape(part, stepped(part.exponent, 0.1, steps), part.average, part.hysteresis)
    }
    function moveAverage(steps) {
        if (curved)
            computer.setShape(part, part.exponent, stepped(part.average, part.average + steps > 10 ? 5 : 1, steps), part.hysteresis)
    }
    function moveDrop(steps) {
        if (curved)
            computer.setShape(part, part.exponent, part.average, stepped(part.hysteresis, 0.5, steps))
    }

    readonly property bool keys: !help.opened
    Shortcut { sequence: "?"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "Up"; enabled: win.keys; onActivated: list.decrementCurrentIndex() }
    Shortcut { sequence: "Down"; enabled: win.keys; onActivated: list.incrementCurrentIndex() }
    Shortcut { sequence: "Left"; enabled: win.keys; onActivated: win.moveLow(-1) }
    Shortcut { sequence: "Right"; enabled: win.keys; onActivated: win.moveLow(1) }
    Shortcut { sequence: "Shift+Left"; enabled: win.keys; onActivated: win.moveHigh(-1) }
    Shortcut { sequence: "Shift+Right"; enabled: win.keys; onActivated: win.moveHigh(1) }
    Shortcut { sequence: "Ctrl+Left"; enabled: win.keys; onActivated: win.moveBend(-1) }
    Shortcut { sequence: "Ctrl+Right"; enabled: win.keys; onActivated: win.moveBend(1) }
    Shortcut { sequence: "A"; enabled: win.keys; onActivated: win.moveAverage(1) }
    Shortcut { sequence: "Shift+A"; enabled: win.keys; onActivated: win.moveAverage(-1) }
    Shortcut { sequence: "S"; enabled: win.keys; onActivated: win.moveDrop(1) }
    Shortcut { sequence: "Shift+S"; enabled: win.keys; onActivated: win.moveDrop(-1) }
    Shortcut { sequence: "R"; enabled: win.keys && win.part !== null; onActivated: win.computer.putBack(win.part) }
    Shortcut { sequence: "F"; enabled: win.keys && win.working; onActivated: win.computer.fullSpeed = !win.computer.fullSpeed }
    Instantiator {
        model: 9
        delegate: Shortcut {
            required property int index
            sequence: String(index + 1)
            enabled: win.keys
            onActivated: backend.pick(index)
        }
    }

    // One end of a range: its color, what it is, and its value.
    component End: RowLayout {
        id: end
        property color dot
        property string label
        property string value
        spacing: win.width < 720 ? 6 : 8

        Rectangle {
            Layout.preferredWidth: 8
            Layout.preferredHeight: 8
            radius: 4
            color: end.dot
        }
        // In a narrow window the words give way, never the number.
        Label {
            Layout.fillWidth: true
            Layout.maximumWidth: implicitWidth
            text: end.label
            color: win.muted
            elide: Text.ElideRight
        }
        Label { text: end.value; font.weight: Font.DemiBold }
    }

    // A point of the curve that can be dragged.
    component Grip: Rectangle {
        id: grip
        property var part
        property rect plot
        property real temp
        property real percent
        signal dragged(real temp, real percent)
        width: 14
        height: 14
        radius: 7
        border.color: theme.background
        border.width: 2
        scale: touch.pressed || touch.containsMouse ? 1.3 : 1
        x: plot.x + (temp - part.from) / (part.to - part.from) * plot.width - width / 2
        y: plot.y + (1 - percent / 100) * plot.height - height / 2

        MouseArea {
            id: touch
            // Where on the grip it was taken, so it doesn't jump to the pointer.
            property point hold
            anchors.fill: parent
            anchors.margins: -8
            hoverEnabled: true
            preventStealing: true
            cursorShape: Qt.PointingHandCursor
            onPressed: mouse => hold = Qt.point(mouse.x - width / 2, mouse.y - height / 2)
            onPositionChanged: mouse => {
                if (!pressed)
                    return
                const at = mapToItem(grip.parent, mouse.x - hold.x, mouse.y - hold.y)
                const plot = grip.plot
                grip.dragged(grip.part.from + (at.x - plot.x) / plot.width * (grip.part.to - grip.part.from),
                             100 - (at.y - plot.y) / plot.height * 100)
            }
        }
    }

    component Step: Button {
        implicitWidth: 30
        implicitHeight: 30
        padding: 0
        topInset: 0
        bottomInset: 0
        flat: true
        autoRepeat: true
        focusPolicy: Qt.NoFocus
        font.pixelSize: 18
        Material.roundedScale: theme.radius
    }

    // One more number of the curve, with a step down and a step up.
    component Tuner: GridLayout {
        id: tuner
        property bool stacked
        property string label
        property string value
        signal moved(int steps)
        columns: stacked ? 1 : 2
        columnSpacing: 8
        rowSpacing: 0

        Label {
            Layout.fillWidth: true
            text: tuner.label
            color: win.muted
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignLeft
        }
        RowLayout {
            Layout.leftMargin: tuner.stacked ? -10 : 0
            spacing: 2
            Step { objectName: "less"; text: "−"; onClicked: tuner.moved(-1) }
            Label {
                Layout.minimumWidth: 32
                text: tuner.value
                font.weight: Font.DemiBold
                horizontalAlignment: Text.AlignHCenter
            }
            Step { objectName: "more"; text: "+"; onClicked: tuner.moved(1) }
        }
    }

    // What keeps the processor busy, which is mostly what heats the computer up.
    component Programs: ColumnLayout {
        id: busy
        property int rows: 4
        spacing: 1

        RowLayout {
            Layout.fillWidth: true
            Layout.bottomMargin: 4
            spacing: 12
            Label {
                Layout.fillWidth: true
                text: qsTr("Using the CPU")
                color: theme.accent
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignLeft
            }
            Label {
                objectName: "cpu"
                Layout.rightMargin: 8
                text: qsTr("%1%").arg(win.number(win.computer.cpu))
                font.weight: Font.DemiBold
            }
        }
        Repeater {
            // Always the same rows, so that they stay while the programs change.
            model: busy.rows
            delegate: Item {
                id: program
                required property int index
                readonly property var use: win.programs[index] || null
                objectName: "program" + (index + 1)
                Layout.fillWidth: true
                implicitHeight: 21

                Rectangle {
                    anchors.left: parent.left
                    height: parent.height
                    visible: program.use !== null
                    width: program.use ? parent.width * Math.min(1, program.use.percent / 100) : 0
                    radius: Math.min(theme.radius, width / 2)
                    color: Qt.alpha(theme.accent, 0.25)
                    Behavior on width { NumberAnimation { duration: 400; easing.type: Easing.OutCubic } }
                }
                Row {
                    anchors.left: parent.left
                    anchors.leftMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    visible: program.use !== null
                    Label {
                        objectName: "name"
                        width: Math.min(Math.ceil(implicitWidth), program.width - share.width - count.width - 34)
                        text: program.use ? program.use.name : ""
                        elide: Text.ElideRight
                    }
                    Label {
                        id: count
                        anchors.verticalCenter: parent.verticalCenter
                        text: program.use && program.use.processes > 1 ? "×" + win.number(program.use.processes) : ""
                        color: win.muted
                        font.pixelSize: 12
                    }
                }
                Label {
                    id: share
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: program.use ? qsTr("%1%").arg(win.number(program.use.percent)) : ""
                }
                Label {
                    anchors.fill: parent
                    visible: program.index === 0 && program.use === null
                    text: qsTr("Nothing much right now")
                    color: win.muted
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignLeft
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }

    // The selected part: what it does now, its last minutes, and its range or
    // its curve. A new one is made for each part, so nothing of the last one
    // stays.
    component Detail: ColumnLayout {
        id: detail
        required property var modelData
        readonly property var part: modelData
        readonly property bool fan: part.kind === "fan"
        // Room for the last minutes beside the curve, and for three numbers in a row.
        readonly property bool wide: win.width >= 860
        readonly property bool flat: win.height < 560
        // An older daemon doesn't say what the processor does.
        readonly property bool measured: !isNaN(win.computer.cpu)
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            spacing: 28

            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                spacing: 0

                Label {
                    Layout.fillWidth: true
                    text: win.fullTitleOf(detail.part)
                    color: theme.accent
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Label {
                    objectName: "reading"
                    Layout.fillWidth: true
                    text: win.reading(detail.part)
                    font.pixelSize: detail.flat ? 30 : 44
                    font.weight: Font.Light
                    color: detail.part.failed ? win.warning : theme.foreground
                }
                Label {
                    Layout.fillWidth: true
                    text: win.doing(detail.part)
                    color: detail.part.failed ? win.warning : theme.foreground
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                }
                Label {
                    readonly property string names: win.linked(detail.part)
                    Layout.fillWidth: true
                    Layout.topMargin: 2
                    visible: names !== "" && !detail.flat
                    text: detail.fan ? qsTr("Follows %1").arg(names) : qsTr("Cooled by %1").arg(names)
                    color: win.muted
                    elide: Text.ElideRight
                }
            }
            Programs {
                objectName: "programs"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                visible: detail.wide && detail.measured
                rows: detail.flat ? 2 : 4
            }
        }
        // A narrow window has them below, as many as its height has room for.
        Programs {
            Layout.fillWidth: true
            Layout.topMargin: 14
            visible: !detail.wide && !detail.flat && detail.measured
            rows: win.height >= 700 ? 4 : 2
        }
        Label {
            Layout.fillWidth: true
            visible: !detail.wide && detail.flat && detail.measured && win.programs.length > 0
            text: qsTr("Using the CPU: %1").arg(win.programs.slice(0, 3).map(program =>
                program.name + " " + qsTr("%1%").arg(win.number(program.percent))).join(", "))
            color: win.muted
            elide: Text.ElideRight
        }

        RowLayout {
            // Time and temperature run to the right in every language.
            LayoutMirroring.enabled: false
            LayoutMirroring.childrenInherit: true
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 60
            Layout.topMargin: 12
            spacing: 28

            Curve {
                id: curve
                objectName: "curve"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                visible: !detail.fan
                part: detail.part
                color: theme.accent
                gridColor: Qt.alpha(win.muted, 0.3)
                textColor: win.muted
                dotColor: theme.foreground

                Grip {
                    objectName: "gripBend"
                    part: detail.part
                    plot: curve.plot
                    color: theme.accent
                    temp: (detail.part.low + detail.part.high) / 2
                    percent: 100 * Math.pow(0.5, detail.part.exponent)
                    onDragged: (temp, percent) => {
                        const bend = Math.log(Math.max(1, Math.min(99, percent)) / 100) / Math.log(0.5)
                        win.computer.setShape(detail.part, Math.round(bend * 10) / 10, detail.part.average, detail.part.hysteresis)
                    }
                }
                Grip {
                    objectName: "gripLow"
                    part: detail.part
                    plot: curve.plot
                    color: win.lowColor
                    temp: detail.part.low
                    percent: 0
                    onDragged: temp => win.computer.setRange(detail.part, Math.round(temp), detail.part.high)
                }
                Grip {
                    objectName: "gripHigh"
                    part: detail.part
                    plot: curve.plot
                    color: win.highColor
                    temp: detail.part.high
                    percent: 100
                    onDragged: temp => win.computer.setRange(detail.part, detail.part.low, Math.round(temp))
                }
            }

            ColumnLayout {
                Layout.preferredWidth: 1
                visible: detail.fan || detail.wide
                spacing: 4

                Graph {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    part: detail.part
                    color: theme.accent
                    gridColor: Qt.alpha(win.muted, 0.3)
                    textColor: win.muted
                    lowColor: win.lowColor
                    highColor: win.highColor
                }
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: qsTr("%Ln minutes ago", "", detail.part.minutes); color: win.muted; font.pixelSize: 12 }
                    Item { Layout.fillWidth: true }
                    Label { text: qsTr("Now"); color: win.muted; font.pixelSize: 12 }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: detail.flat ? 10 : 20
            spacing: win.width < 720 ? 4 : 8
            End {
                Layout.fillWidth: true
                Layout.maximumWidth: implicitWidth
                dot: win.lowColor
                label: detail.fan ? qsTr("Idle speed") : qsTr("Speed up at")
                value: win.lowInUnit(detail.part, detail.part.low)
            }
            Item { Layout.fillWidth: true }
            End {
                Layout.fillWidth: true
                Layout.maximumWidth: implicitWidth
                dot: win.highColor
                label: detail.fan ? qsTr("Top speed") : qsTr("Full speed at")
                value: win.inUnit(detail.part, detail.part.high)
            }
        }
        RangeSlider {
            id: slider
            objectName: "range"
            Layout.fillWidth: true
            visible: detail.fan
            focusPolicy: Qt.NoFocus
            from: detail.part.from
            to: detail.part.to

            // Whole steps, without Material's dots for each of them.
            function stepped(value) { return Math.round(value / detail.part.step) * detail.part.step }
            // Both at once: set one by one, the first can't pass the second's
            // old value.
            function follow() { setValues(detail.part.low, detail.part.high) }
            Component.onCompleted: follow()
            Connections {
                target: detail.part
                function onNumbersChanged() { if (!slider.first.pressed && !slider.second.pressed) slider.follow() }
            }
            // The nearest speed it can have, when the low ones are left out.
            function possible(value) {
                return value < detail.part.lowest / 2 ? detail.part.from : Math.max(value, detail.part.lowest)
            }
            first.onMoved: win.computer.setRange(detail.part, possible(stepped(first.value)), detail.part.high)
            second.onMoved: win.computer.setRange(detail.part, detail.part.low, stepped(second.value))
            first.onPressedChanged: if (!first.pressed) follow()
            second.onPressedChanged: if (!second.pressed) follow()
        }
        GridLayout {
            Layout.fillWidth: true
            Layout.topMargin: detail.wide ? 14 : 4
            visible: !detail.fan
            columns: detail.wide ? 3 : 1
            uniformCellWidths: true
            columnSpacing: 16
            rowSpacing: 0

            Tuner {
                objectName: "bend"
                Layout.fillWidth: true
                stacked: detail.wide
                label: qsTr("Bend")
                value: win.exact(detail.part.exponent)
                onMoved: steps => win.moveBend(steps)
            }
            Tuner {
                objectName: "average"
                Layout.fillWidth: true
                stacked: detail.wide
                label: qsTr("Average over")
                value: qsTr("%1 s").arg(win.exact(detail.part.average))
                onMoved: steps => win.moveAverage(steps)
            }
            Tuner {
                objectName: "drop"
                Layout.fillWidth: true
                stacked: detail.wide
                label: qsTr("Slow down after")
                value: qsTr("a %1 °C drop").arg(win.exact(detail.part.hysteresis))
                onMoved: steps => win.moveDrop(steps)
            }
        }
        Button {
            id: back
            objectName: "putBack"
            Layout.alignment: Qt.AlignLeft
            Layout.fillWidth: true
            Layout.maximumWidth: implicitWidth
            Layout.leftMargin: -leftPadding
            flat: true
            focusPolicy: Qt.NoFocus
            // Keeps its place, so that the graph doesn't jump.
            opacity: detail.part.moved ? 1 : 0
            enabled: detail.part.moved
            text: detail.fan ? qsTr("Put back to %1 – %2").arg(win.lowInUnit(detail.part, detail.part.defaultLow))
                                                          .arg(win.inUnit(detail.part, detail.part.defaultHigh))
                             : qsTr("Put the curve back")
            Material.roundedScale: theme.radius
            onClicked: win.computer.putBack(detail.part)
            contentItem: Label {
                text: back.text
                color: theme.accent
                horizontalAlignment: Text.AlignLeft
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
        }
    }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 28
            spacing: 16

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Label {
                    text: "Fanview"
                    font.pixelSize: 26
                    font.weight: Font.DemiBold
                }

                // The computers, once there is more than this one.
                Row {
                    Layout.leftMargin: 12
                    spacing: 4
                    visible: backend.computers.length > 1

                    Repeater {
                        model: backend.computers
                        delegate: Rectangle {
                            id: chip
                            required property int index
                            required property var modelData
                            readonly property bool shown: modelData === win.computer
                            objectName: "computer" + (index + 1)
                            width: chipLabel.implicitWidth + 24
                            height: 32
                            radius: theme.radius
                            color: shown ? theme.colors.selection : "transparent"
                            border.color: chipHover.hovered && !shown ? theme.colors.selection : "transparent"

                            Label {
                                id: chipLabel
                                anchors.centerIn: parent
                                text: chip.modelData.name
                                color: chip.shown ? theme.foreground : win.muted
                            }
                            HoverHandler { id: chipHover }
                            TapHandler { onTapped: backend.pick(chip.index) }
                        }
                    }
                }

                Item { Layout.fillWidth: true }
                Label {
                    text: qsTr("? keys")
                    color: win.muted
                    TapHandler { onTapped: help.open() }
                }
            }

            Rectangle {
                objectName: "message"
                Layout.fillWidth: true
                visible: win.computer.message !== ""
                implicitHeight: messageLabel.implicitHeight + 24
                radius: theme.radius
                color: "transparent"
                border.color: win.warning

                Label {
                    id: messageLabel
                    anchors.fill: parent
                    anchors.margins: 12
                    text: win.computer.message
                    color: win.warning
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignLeft
                    verticalAlignment: Text.AlignVCenter
                }
            }

            // Why there is nothing to show.
            Label {
                objectName: "trouble"
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: !win.working
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                wrapMode: Text.Wrap
                color: win.muted
                text: {
                    const name = win.computer.name
                    switch (win.computer.trouble) {
                    case "connecting": return qsTr("Connecting to %1…").arg(name)
                    case "stopped": return qsTr("t2fanrd isn't running on %1, or its control socket is off.").arg(name)
                    case "denied": return qsTr("This user may not control the fans of %1.").arg(name)
                    case "lost": return qsTr("No answer from %1. Trying again…").arg(name)
                    }
                    return ""
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: win.working
                spacing: win.width < 720 ? 16 : 28

                ColumnLayout {
                    Layout.preferredWidth: Math.max(188, Math.min(280, win.width * 0.34))
                    Layout.maximumWidth: Layout.preferredWidth
                    Layout.fillHeight: true
                    spacing: 8

                    ListView {
                        id: list
                        objectName: "parts"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        highlightMoveDuration: 0
                        model: win.computer.parts
                        section.property: "kind"
                        section.delegate: Label {
                            required property string section
                            width: ListView.view.width
                            topPadding: section === "fan" ? 0 : 16
                            bottomPadding: 6
                            leftPadding: 12
                            rightPadding: 12
                            text: section === "fan" ? qsTr("Fans") : qsTr("Temperatures")
                            horizontalAlignment: Text.AlignLeft
                            color: theme.accent
                            font.weight: Font.DemiBold
                        }

                        delegate: Item {
                            id: row
                            required property int index
                            required property var modelData
                            width: ListView.view.width
                            height: 50

                            Rectangle {
                                anchors.fill: parent
                                radius: theme.radius
                                color: row.ListView.isCurrentItem ? theme.colors.selection : "transparent"
                                border.color: hover.hovered && !row.ListView.isCurrentItem ? theme.colors.selection : "transparent"
                            }
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                spacing: 12

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 1
                                    Label {
                                        Layout.fillWidth: true
                                        text: win.titleOf(row.modelData.name)
                                        elide: Text.ElideRight
                                        horizontalAlignment: Text.AlignLeft
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: win.doing(row.modelData)
                                        color: row.modelData.failed ? win.warning : win.muted
                                        font.pixelSize: 12
                                        elide: Text.ElideRight
                                        horizontalAlignment: Text.AlignLeft
                                    }
                                }
                                Label {
                                    text: win.reading(row.modelData)
                                    color: row.modelData.failed ? win.warning : theme.foreground
                                }
                            }
                            HoverHandler { id: hover }
                            TapHandler { onTapped: list.currentIndex = row.index }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Full speed")
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignLeft
                        }
                        Switch {
                            objectName: "fullSpeed"
                            focusPolicy: Qt.NoFocus
                            checked: win.computer.fullSpeed
                            onToggled: win.computer.fullSpeed = checked
                        }
                    }
                }

                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    Repeater {
                        model: win.part ? [win.part] : []
                        delegate: Detail { anchors.fill: parent }
                    }
                }
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            // A popup is not an Item and doesn't inherit the window's
            // mirroring, so its content opts in.
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "↑ ↓", action: qsTr("Pick a fan or a temperature") },
                    { keys: "← →", action: qsTr("Move the idle speed, or where the fans speed up") },
                    { keys: "Shift ← →", action: qsTr("Move the top speed, or where it is reached") },
                    { keys: "Ctrl ← →", action: qsTr("Bend a temperature's curve") },
                    { keys: "A, Shift A", action: qsTr("Average over more or less time") },
                    { keys: "S, Shift S", action: qsTr("Slow down after a bigger or smaller drop") },
                    { keys: "R", action: qsTr("Put the range or the curve back") },
                    { keys: "F", action: qsTr("Turn full speed on or off") },
                    { keys: "1 – 9", action: qsTr("Show another computer") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 88
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action }
                }
            }
            Label {
                objectName: "config"
                Layout.topMargin: 8
                Layout.maximumWidth: win.width - 100
                visible: win.computer.config !== ""
                text: qsTr("Changes are saved in %1").arg(win.computer.config.replace(/^\/home\/[^/]+\//, "~/"))
                color: win.muted
                elide: Text.ElideMiddle
            }
        }
    }
}
