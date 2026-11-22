import QtQuick 2.12

Rectangle {
    id: root
    width: 1024
    height: 600
    color: "#f0f4f8"
    property var reading: ({state: "waiting", good: 0, bad: 0})
    property bool requestPending: false
    property string statusText: {
        switch (reading.state) {
        case "ok": return "采集正常";
        case "sensor_error": return "传感器读取失败";
        case "offline": return "串口未连接";
        case "wrong_port": return "USB接口不匹配";
        case "stale": return "采样已超时";
        case "service_error": return "采集服务未连接";
        default: return "等待传感器数据";
        }
    }
    property color statusColor: reading.state === "ok" ? "#16a085" : "#e49a38"

    function refresh() {
        if (requestPending) return;
        requestPending = true;
        var xhr = new XMLHttpRequest();
        xhr.onreadystatechange = function() {
            if (xhr.readyState !== XMLHttpRequest.DONE) return;
            requestPending = false;
            if (xhr.status === 200) {
                try { reading = JSON.parse(xhr.responseText); }
                catch (error) { reading = {state: "service_error", good: 0, bad: 0}; }
            } else {
                reading = {state: "service_error", good: 0, bad: 0};
            }
        };
        xhr.open("GET", "http://127.0.0.1:8088/data");
        xhr.send();
    }
    Component.onCompleted: refresh()
    Timer { interval: 1000; running: true; repeat: true; onTriggered: root.refresh() }

    Rectangle {
        width: parent.width; height: 136; color: "#142c46"
        Text {
            x: 40; y: 25; text: "温湿度实时监测"
            color: "white"; font.family: "Microsoft YaHei"; font.pixelSize: 34; font.bold: true
        }
        Text {
            x: 42; y: 80; text: "DHT11  ·  ESP32 采集 → Linux Qt 显示"
            color: "#b7cadf"; font.family: "Microsoft YaHei"; font.pixelSize: 18
        }
        Rectangle {
            x: 710; y: 37; width: 228; height: 44; radius: 22; color: "#233e57"
            Rectangle { x: 17; y: 17; width: 10; height: 10; radius: 5; color: root.statusColor }
            Text {
                x: 39; anchors.verticalCenter: parent.verticalCenter
                text: root.statusText; color: "white"; font.family: "Microsoft YaHei"; font.pixelSize: 17
            }
        }
        Rectangle {
            x: 958; y: 38; width: 38; height: 42; radius: 9; color: "#233e57"
            Text { anchors.centerIn: parent; text: "×"; color: "#d9e5f0"; font.pixelSize: 28 }
            MouseArea { anchors.fill: parent; onClicked: Qt.quit() }
        }
    }

    Repeater {
        model: [
            {title: "环境温度", key: "temperature_c", unit: "°C", accent: "#e68b4a"},
            {title: "相对湿度", key: "humidity_pct", unit: "%RH", accent: "#3897c5"}
        ]
        delegate: Rectangle {
            x: 40 + index * 480; y: 166; width: 464; height: 240
            radius: 18; color: "white"; border.color: "#e1e8ef"
            Text {
                x: 26; y: 23; text: modelData.title; color: "#5d7184"
                font.family: "Microsoft YaHei"; font.pixelSize: 22
            }
            Text {
                id: valueText
                x: 24; y: 65
                text: root.reading.state === "ok" ? Number(root.reading[modelData.key]).toFixed(1) : "—"
                color: "#19344f"; font.pixelSize: 83; font.bold: true
            }
            Text {
                x: valueText.x + valueText.width + 12; y: 114
                text: modelData.unit; color: modelData.accent; font.pixelSize: 25
            }
            Rectangle { x: 26; y: 195; width: 412; height: 6; radius: 3; color: "#eaf0f5" }
            Rectangle {
                x: 26; y: 195; height: 6; radius: 3; color: modelData.accent
                width: root.reading.state === "ok" ? (index === 1 ? 412 * root.reading.humidity_pct / 100 : 76) : 0
            }
        }
    }

    Rectangle {
        x: 40; y: 432; width: 944; height: 126; radius: 16; color: "#e5edf4"
        Text {
            x: 24; y: 19; text: root.statusText; color: "#284760"
            font.family: "Microsoft YaHei"; font.pixelSize: 21; font.bold: true
        }
        Text {
            x: 24; y: 57; color: "#5d7184"; font.family: "Microsoft YaHei"; font.pixelSize: 16
            text: root.reading.state === "wrong_port"
                  ? "请换插 ESP32 的另一个 USB-C 口（USB转串口）"
                  : root.reading.seq !== undefined && root.reading.seq !== null
                  ? "采样序号 " + root.reading.seq + "  ·  最近上报 " + root.reading.sample_age_s + " 秒前"
                  : "等待 ESP32 发送新的采样结果"
        }
        Text {
            x: 24; y: 89; text: "每 2 秒采样  ·  失败或超时不显示旧值"
            color: "#6f8497"; font.family: "Microsoft YaHei"; font.pixelSize: 15
        }
        Text {
            anchors.right: parent.right; anchors.rightMargin: 24; y: 23
            text: "有效采样 " + root.reading.good + " 次\n读取失败 " + root.reading.bad + " 次"
            color: "#5d7184"; font.family: "Microsoft YaHei"; font.pixelSize: 17; lineHeight: 1.6
        }
    }
}
