/* Scene of CGraphWidget (GraphWidget.cpp), needs Qt 6.10 or later */
import QtQuick
import QtQuick.Shapes
import QtGraphs
import Dream

Rectangle {
    id: root

    /* Set by CGraphWidget */
    property string title
    property string xTitle
    property string yLeftTitle
    property string yRightTitle
    property bool yRightVisible: false
    property color backgroundColor: "white"
    property color textColor: "black"
    property color canvasColor: "white"
    property color gridColor: "gray"
    property bool gridVisible: true
    property bool bandVisible: false
    property real bandStart: 0
    property real bandEnd: 0
    property color bandColor: "transparent"

    /* Used by CGraphWidget */
    readonly property rect plotArea: Qt.rect(view.x + view.plotArea.x,
        view.y + view.plotArea.y, view.plotArea.width, view.plotArea.height)
    readonly property alias xBottom: xAxis
    readonly property alias yLeft: yLeftAxis
    readonly property alias yRight: yRightAxis
    readonly property alias curve1: line1
    readonly property alias curve2: line2
    readonly property alias cloud1: scatter1
    readonly property alias cloud2: scatter2
    readonly property alias cloud3: scatter3
    readonly property alias marker1: m1
    readonly property alias marker2: m2
    readonly property alias marker3: m3
    readonly property alias marker4: m4
    readonly property alias marker5: m5
    readonly property alias waterfall: waterfallItem

    readonly property int fontSize: 8
    /* The lines are solid, lighten them on a bright background */
    readonly property color softGridColor:
        Qt.alpha(gridColor, canvasColor.hslLightness > 0.5 ? 0.5 : 1)

    color: backgroundColor

    component Marker: Shape {
        id: marker
        property bool active: false
        property bool vertical: true
        property real position: 0
        property color color: "red"
        readonly property ValueAxis axis: vertical ? xAxis : yLeftAxis
        readonly property real ratio: (position - axis.min) / (axis.max - axis.min)
        readonly property real pixel:
            Math.round(vertical ? ratio * width : (1 - ratio) * height) + 0.5

        anchors.fill: parent
        visible: active && ratio >= 0 && ratio <= 1
        ShapePath {
            strokeColor: marker.color
            strokeWidth: 1
            strokeStyle: ShapePath.DashLine
            dashPattern: [4, 4]
            fillColor: "transparent"
            startX: marker.vertical ? marker.pixel : 0
            startY: marker.vertical ? 0 : marker.pixel
            PathLine {
                x: marker.vertical ? marker.pixel : marker.width
                y: marker.vertical ? marker.height : marker.pixel
            }
        }
    }

    component Symbol: Item {
        id: sym
        property int kind: 0 /* CGraphWidget::ESymbol */
        property color color: "black"
        property int size: 4

        width: size
        height: size
        Rectangle {
            visible: sym.kind !== 2
            anchors.fill: parent
            radius: sym.kind === 0 ? sym.size / 2 : 0
            color: sym.color
            antialiasing: sym.kind === 0
        }
        Repeater {
            model: sym.kind === 2 ? [45, -45] : []
            Rectangle {
                required property int modelData
                anchors.centerIn: parent
                width: sym.size * 1.41
                height: 1
                rotation: modelData
                color: sym.color
                antialiasing: true
            }
        }
    }

    component Cloud: ScatterSeries {
        id: cloud
        property int symbol: 0
        property int symbolSize: 4

        visible: false
        pointDelegate: Symbol {
            kind: cloud.symbol
            size: cloud.symbolSize
            color: cloud.color
        }
    }

    component LegendEntry: Row {
        id: entry
        required property QtObject series
        property bool isCloud: false

        visible: series.visible && series.name !== ""
        spacing: 4
        Item {
            width: 10
            height: label.height
            Rectangle {
                visible: !entry.isCloud
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                height: 2
                color: entry.series.color
            }
            Symbol {
                visible: entry.isCloud
                anchors.centerIn: parent
                kind: entry.isCloud ? entry.series.symbol : 0
                size: entry.isCloud ? Math.max(6, entry.series.symbolSize) : 0
                color: entry.series.color
            }
        }
        Text {
            id: label
            text: entry.series.name
            color: root.textColor
            font.pointSize: root.fontSize
        }
    }

    component AxisTitle: Item {
        id: axisTitle
        property alias text: rotated.text
        property alias textRotation: rotated.rotation

        width: rotated.height
        Text {
            id: rotated
            anchors.centerIn: parent
            width: axisTitle.height
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            color: root.textColor
            font.pointSize: root.fontSize
        }
    }

    Text {
        id: titleText
        anchors { top: parent.top; left: parent.left; right: parent.right; margins: 6 }
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        text: root.title
        color: root.textColor
        font.pointSize: root.fontSize
        font.bold: true
    }

    /* Things behind the grid and the curves */
    Rectangle {
        x: root.plotArea.x
        y: root.plotArea.y
        width: root.plotArea.width
        height: root.plotArea.height
        color: waterfallItem.visible ? root.backgroundColor : root.canvasColor
        clip: true

        Rectangle {
            readonly property real scaling: parent.width / (xAxis.max - xAxis.min)
            visible: root.bandVisible
            x: (root.bandStart - xAxis.min) * scaling
            width: (root.bandEnd - root.bandStart) * scaling
            height: parent.height
            color: root.bandColor
        }
        WaterfallItem {
            id: waterfallItem
            anchors.fill: parent
            visible: false
        }
    }

    GraphsView {
        id: view
        anchors {
            top: titleText.bottom
            bottom: parent.bottom
            left: parent.left
            leftMargin: 8
        }
        width: (legend.visible ? legend.x : root.width) - x +
            (root.yRightVisible ? -4 : rightGap - 18)

        /* Qt Graphs reserves space for the right axis even if it is not visible,
           move it out of the window in this case */
        property real rightGap: 0
        function updateRightGap() { rightGap = width - plotArea.x - plotArea.width }
        onPlotAreaChanged: Qt.callLater(updateRightGap)
        marginTop: 6
        marginBottom: 8
        marginLeft: 0
        marginRight: 0
        clipPlotArea: true

        theme: GraphsTheme {
            backgroundVisible: false
            plotAreaBackgroundVisible: false
            labelTextColor: root.textColor
            axisXLabelFont.pointSize: root.fontSize
            axisYLabelFont.pointSize: root.fontSize
            grid.mainColor: root.softGridColor
            grid.subColor: root.softGridColor
            grid.mainWidth: 1
            grid.subWidth: 0.5
            axisX.mainColor: root.textColor
            axisX.subColor: root.textColor
            axisX.mainWidth: 1
            axisX.subWidth: 1
            axisX.labelTextColor: root.textColor
            axisY.mainColor: root.textColor
            axisY.subColor: root.textColor
            axisY.mainWidth: 1
            axisY.subWidth: 1
            axisY.labelTextColor: root.textColor
        }

        axisX: ValueAxis {
            id: xAxis
            gridVisible: root.gridVisible
            subGridVisible: false
            titleVisible: false
        }
        axisY: ValueAxis {
            id: yLeftAxis
            gridVisible: root.gridVisible
            subGridVisible: false
            titleVisible: false
        }

        Cloud { id: scatter1 }
        Cloud { id: scatter2 }
        Cloud { id: scatter3 }
        LineSeries {
            id: line2
            axisY: ValueAxis {
                id: yRightAxis
                visible: root.yRightVisible
                alignment: Qt.AlignRight
                gridVisible: false
                subGridVisible: false
                titleVisible: false
            }
            capStyle: Qt.RoundCap
            visible: false
        }
        LineSeries {
            id: line1
            capStyle: Qt.RoundCap
            visible: false
        }
    }

    Item {
        x: root.plotArea.x
        y: root.plotArea.y
        width: root.plotArea.width
        height: root.plotArea.height
        clip: true
        Marker { id: m1 }
        Marker { id: m2 }
        Marker { id: m3 }
        Marker { id: m4 }
        Marker { id: m5 }
    }

    /* The titles of Qt Graphs are not used because they overlap wide labels */
    AxisTitle {
        anchors { left: parent.left; leftMargin: 3 }
        y: root.plotArea.y
        height: root.plotArea.height
        visible: yLeftAxis.visible
        text: root.yLeftTitle
        textRotation: -90
    }
    AxisTitle {
        anchors { right: legend.left; rightMargin: 4 }
        y: root.plotArea.y
        height: root.plotArea.height
        visible: root.yRightVisible
        text: root.yRightTitle
        textRotation: 90
    }
    Text {
        x: root.plotArea.x
        width: root.plotArea.width
        anchors { bottom: parent.bottom; bottomMargin: 4 }
        horizontalAlignment: Text.AlignHCenter
        text: root.xTitle
        color: root.textColor
        font.pointSize: root.fontSize
    }

    Column {
        id: legend
        anchors { right: parent.right; rightMargin: 8; top: view.top; topMargin: 6 }
        spacing: 4
        visible: line1.visible && line1.name !== "" || line2.visible && line2.name !== ""
            || scatter1.visible && scatter1.name !== ""
        LegendEntry { series: line1 }
        LegendEntry { series: line2 }
        LegendEntry { series: scatter1; isCloud: true }
        LegendEntry { series: scatter2; isCloud: true }
        LegendEntry { series: scatter3; isCloud: true }
    }
}
