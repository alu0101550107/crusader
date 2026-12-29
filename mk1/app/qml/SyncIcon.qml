import QtQuick
import Crusader

// Dibujado y no como texto: muchas fuentes de Android no tienen el simbolo, y
// en su lugar sale una caja con una cruz.
Canvas {
    id: icon

    // Aviso en vez de flechas.
    property bool warning: false
    property color color: warning ? "#ff5555" : Theme.accent

    implicitWidth: 18
    implicitHeight: implicitWidth

    onWarningChanged: requestPaint()
    onColorChanged: requestPaint()

    onPaint: {
        var ctx = getContext("2d");
        ctx.reset();
        // Todo en una cuadricula de 24x24.
        ctx.scale(width / 24, height / 24);
        ctx.strokeStyle = color;
        ctx.fillStyle = color;
        ctx.lineWidth = 2.4;
        ctx.lineCap = "round";
        ctx.lineJoin = "round";

        if (warning) {
            ctx.beginPath();
            ctx.moveTo(12, 3);
            ctx.lineTo(22, 21);
            ctx.lineTo(2, 21);
            ctx.closePath();
            ctx.stroke();
            ctx.beginPath();
            ctx.moveTo(12, 10);
            ctx.lineTo(12, 14.5);
            ctx.stroke();
            ctx.beginPath();
            ctx.arc(12, 18, 1.3, 0, 2 * Math.PI);
            ctx.fill();
            return;
        }

        // Dos arcos, cada uno acabado en flecha; el segundo, girado 180 grados.
        for (var i = 0; i < 2; ++i) {
            ctx.beginPath();
            ctx.arc(12, 12, 8.5, Math.PI * 1.08, Math.PI * 1.75);
            ctx.stroke();
            ctx.beginPath();
            ctx.moveTo(20.8, 2.6);
            ctx.lineTo(20.8, 9.2);
            ctx.lineTo(14.2, 9.2);
            ctx.closePath();
            ctx.fill();
            ctx.translate(24, 24);
            ctx.rotate(Math.PI);
        }
    }
}
